// ============================================================================
// FEBc5AVX2 - BC5(ATI2)块压缩的 AVX2 后端(独立编译单元)
//
// 模块职责
//   本文件实现 FEBc5 的 AVX2 后端。构建时本文件单独加 /arch:AVX2(或 -mavx2)
//   编译,其余源文件保持基础指令集,因此整个库不要求 CPU 支持 AVX2;调用方必须
//   先经 FEBc5::isBackendAvailable(BACKEND_AVX2)(内部调用本文件的
//   FE::bc5Avx2Supported())探测,再进入 AVX2 入口,否则可能触发非法指令。
//
// 本文件对外只暴露两个符号:
//   - bool bc5Avx2Supported()                    运行期 CPUID/XGETBV 探测
//   - void compressImageBC5AVX2(...)             块对齐整图的 AVX2 编码
//   其余辅助函数全部位于匿名命名空间,仅供本编译单元使用。
//
// 输出布局(每块 16 字节,与标量/SSE2 后端逐字节一致)
//   [0..7]  R 平面:[0] 最大端点 | [1] 最小端点 | [2..7] 16 个 3bit 索引(LSB 在前)
//   [8..15] G 平面:同上布局
//
// 算法与 FEBc5.cpp 的 128 位实现同源:极值归约、bias/dist 索引反解、位打包顺序
// 完全沿用,只把向量宽度换成 256 位以便一次处理 8 个块(每块 16 个 int16 通道)。
// 整图循环保持“按 8 块一组批量 + 行内余数回退单块”的结构,每个块先写 R 平面
// (out+0)再写 G 平面(out+8)。本文件不 include 任何其它 FEBc* 头文件。
// ============================================================================

#include    "FEBc5.h"

#if defined(FEBC5_AVX2_AVAILABLE)

#include    <immintrin.h>
#include    <cstring>

namespace   FE
{
    namespace
    {
        /// <summary>
        /// 16 字节向量内取最小字节(SSE2 归约,AVX2 侧复用即可)
        /// </summary>
        /// <param name="v">16 个 uint8</param>
        /// <returns>最小值</returns>
        inline  int     bc5HminU8(const __m128i v)
        {
            __m128i t   =   _mm_min_epu8(v,_mm_srli_si128(v,8));
            t   =   _mm_min_epu8(t,_mm_srli_si128(t,4));
            t   =   _mm_min_epu8(t,_mm_srli_si128(t,2));
            t   =   _mm_min_epu8(t,_mm_srli_si128(t,1));
            return  _mm_cvtsi128_si32(t) & 0xFF;
        }

        /// <summary>
        /// 16 字节向量内取最大字节
        /// </summary>
        /// <param name="v">16 个 uint8</param>
        /// <returns>最大值</returns>
        inline  int     bc5HmaxU8(const __m128i v)
        {
            __m128i t   =   _mm_max_epu8(v,_mm_srli_si128(v,8));
            t   =   _mm_max_epu8(t,_mm_srli_si128(t,4));
            t   =   _mm_max_epu8(t,_mm_srli_si128(t,2));
            t   =   _mm_max_epu8(t,_mm_srli_si128(t,1));
            return  _mm_cvtsi128_si32(t) & 0xFF;
        }

        /// <summary>
        /// 3bit 索引选择常量(与标量版同序)
        /// </summary>
        struct  Bc5AlphaConstAVX2
        {
            __m256i     bias;
            __m256i     dist4;
            __m256i     dist2;
            __m256i     dist;
            __m256i     v7;
            __m256i     zero;
            __m256i     one;
        };

        /// <summary>
        /// 由端点极值构造索引选择常量
        /// </summary>
        /// <param name="mn">通道最小值</param>
        /// <param name="mx">通道最大值</param>
        /// <returns>常量集合</returns>
        inline  Bc5AlphaConstAVX2  bc5MakeAlphaConstAVX2(int mn,int mx)
        {
            const   int     dist    =   mx - mn;
            int     bias    =   (dist < 8) ? (dist - 1) : (dist / 2 + 2);
            bias    -=  mn * 7;

            Bc5AlphaConstAVX2   k;
            k.bias  =   _mm256_set1_epi16(int16(bias));
            k.dist4 =   _mm256_set1_epi16(int16(dist * 4));
            k.dist2 =   _mm256_set1_epi16(int16(dist * 2));
            k.dist  =   _mm256_set1_epi16(int16(dist));
            k.v7    =   _mm256_set1_epi16(7);
            k.zero  =   _mm256_setzero_si256();
            k.one   =   _mm256_set1_epi16(1);
            return  k;
        }

        /// <summary>
        /// 16 个通道值 → 16 个 DXT 3bit 索引(int16)
        /// </summary>
        /// <param name="v">16 个通道值(int16)</param>
        /// <param name="k">索引常量</param>
        /// <returns>16 个 0~7 的索引(int16)</returns>
        inline  __m256i bc5AlphaIndicesAVX2(__m256i v,const Bc5AlphaConstAVX2& k)
        {
            const   __m256i v4  =   _mm256_set1_epi16(4);
            const   __m256i v2  =   _mm256_set1_epi16(2);

            __m256i a   =   _mm256_add_epi16(_mm256_mullo_epi16(v,k.v7),k.bias);
            __m256i t   =   _mm256_cmpgt_epi16(a,_mm256_sub_epi16(k.dist4,k.one));
            __m256i ind =   _mm256_and_si256(t,v4);
            a   =   _mm256_sub_epi16(a,_mm256_and_si256(t,k.dist4));
            t   =   _mm256_cmpgt_epi16(a,_mm256_sub_epi16(k.dist2,k.one));
            ind =   _mm256_add_epi16(ind,_mm256_and_si256(t,v2));
            a   =   _mm256_sub_epi16(a,_mm256_and_si256(t,k.dist2));
            t   =   _mm256_cmpgt_epi16(a,_mm256_sub_epi16(k.dist,k.one));
            ind =   _mm256_sub_epi16(ind,t);
            ind =   _mm256_and_si256(_mm256_sub_epi16(k.zero,ind),k.v7);
            const   __m256i lt2 =   _mm256_cmpgt_epi16(v2,ind);
            return  _mm256_xor_si256(ind,_mm256_and_si256(lt2,k.one));
        }

        /// <summary>
        /// 把 16 个 3bit 索引打包成 6 字节(LSB 在前,与标量串行打包逐字节一致)
        /// </summary>
        /// <param name="d">输出 6 字节</param>
        /// <param name="idx">16 个索引(int16)</param>
        inline  void    bc5PackTripleIndicesAVX2(uint8* d,const __m256i idx)
        {
            /// 每 4 个索引合成一个 12bit 组:g = i0 + 8*i1 + 64*i2 + 512*i3
            const   __m256i w18 =   _mm256_set1_epi32(0x00080001);
            const   __m256i a   =   _mm256_madd_epi16(idx,w18);
            const   __m256i g   =   _mm256_add_epi32(a,_mm256_slli_epi32(_mm256_srli_si256(a,4),6));

            alignas(32) int     t[8];
            _mm256_store_si256(reinterpret_cast<__m256i*>(t),g);

            const   uint32  w0  =   uint32(t[0]) | (uint32(t[2]) << 12) | (uint32(t[4] & 0xFF) << 24);
            const   uint32  w1  =   uint32(t[4] >> 8) | (uint32(t[6]) << 4);
            d[0]    =   uint8(w0);
            d[1]    =   uint8(w0 >> 8);
            d[2]    =   uint8(w0 >> 16);
            d[3]    =   uint8(w0 >> 24);
            d[4]    =   uint8(w1);
            d[5]    =   uint8(w1 >> 8);
        }

        /// <summary>
        /// AVX2 版单通道块编码:16 个通道值一次放进 256bit 的 16 个 int16 通道
        /// </summary>
        /// <param name="dest">输出 8 字节(单个平面)</param>
        /// <param name="src">首像素通道地址</param>
        /// <param name="stride">像素步长</param>
        void    bc5CompressAlphaBlockAVX2(uint8* dest,const uint8* src,int stride)
        {
            alignas(16) uint8   v[16];
            for (int i = 0; i < 16; ++i)
                v[i]    =   src[i * stride];

            const   __m128i vals    =   _mm_load_si128(reinterpret_cast<const __m128i*>(v));
            const   int     mn      =   bc5HminU8(vals);
            const   int     mx      =   bc5HmaxU8(vals);

            dest[0] =   uint8(mx);
            dest[1] =   uint8(mn);

            const   Bc5AlphaConstAVX2  k   =   bc5MakeAlphaConstAVX2(mn,mx);
            bc5PackTripleIndicesAVX2(dest + 2,bc5AlphaIndicesAVX2(_mm256_cvtepu8_epi16(vals),k));
        }

        /// <summary>
        /// AVX2 版 8 块单平面编码:一次对 8 个相邻块做索引选择与位打包
        /// </summary>
        /// <param name="dest">首块输出地址(指向该平面的 8 字节区)</param>
        /// <param name="dstStride">块间输出字节步长(BC5 为 16)</param>
        /// <param name="vals">8 块 × 16 个通道值(紧凑,16 字节对齐)</param>
        void    bc5CompressAlphaOctAVX2(uint8* dest,size_t dstStride,const uint8* vals)
        {
            for (int b = 0; b < 8; ++b)
            {
                const   __m128i v       =   _mm_load_si128(reinterpret_cast<const __m128i*>(vals + b * 16));
                const   int     mn      =   bc5HminU8(v);
                const   int     mx      =   bc5HmaxU8(v);

                uint8*  d       =   dest + dstStride * size_t(b);
                d[0]    =   uint8(mx);
                d[1]    =   uint8(mn);

                const   Bc5AlphaConstAVX2  k   =   bc5MakeAlphaConstAVX2(mn,mx);
                bc5PackTripleIndicesAVX2(d + 2,bc5AlphaIndicesAVX2(_mm256_cvtepu8_epi16(v),k));
            }
        }

        /// <summary>
        /// 批量抽取 8 个相邻块的同一通道值(向量化解交错,每次覆盖 2 个块)
        /// </summary>
        /// <param name="out">输出 8×16 字节(16 字节对齐)</param>
        /// <param name="src">首块首行首像素地址</param>
        /// <param name="imgStride">图像行字节数(width*4)</param>
        template<int SHIFT>
        inline  void    bc5GatherOctChannelAVX2(uint8* out,const uint8* src,uint32 imgStride)
        {
            const   __m256i mask    =   _mm256_set1_epi32(0xFF);
            for (int pr = 0; pr < 4; ++pr)
            {
                const   uint8*  p   =   src + size_t(pr) * 32;
                __m256i r0  =   _mm256_and_si256(_mm256_srli_epi32(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(p)),SHIFT),mask);
                __m256i r1  =   _mm256_and_si256(_mm256_srli_epi32(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + imgStride)),SHIFT),mask);
                __m256i r2  =   _mm256_and_si256(_mm256_srli_epi32(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + size_t(imgStride) * 2)),SHIFT),mask);
                __m256i r3  =   _mm256_and_si256(_mm256_srli_epi32(_mm256_loadu_si256(reinterpret_cast<const __m256i*>(p + size_t(imgStride) * 3)),SHIFT),mask);
                const   __m256i v   =   _mm256_packus_epi16(_mm256_packs_epi32(r0,r1),_mm256_packs_epi32(r2,r3));
                _mm_store_si128(reinterpret_cast<__m128i*>(out + size_t(pr * 2 + 0) * 16),_mm256_castsi256_si128(v));
                _mm_store_si128(reinterpret_cast<__m128i*>(out + size_t(pr * 2 + 1) * 16),_mm256_extracti128_si256(v,1));
            }
        }

        /// <summary>
        /// 取出整幅块对齐图像中的 4x4 块(4 行 16 字节)
        /// </summary>
        /// <param name="rgba">块对齐 RGBA8 紧凑图像</param>
        /// <param name="width">图像宽度(4 的倍数)</param>
        /// <param name="bx">块列索引</param>
        /// <param name="by">块行索引</param>
        /// <param name="block">输出 64 字节块</param>
        void    bc5GatherBlockAVX2(const uint8* rgba,uint32 width,uint32 bx,uint32 by,uint8* block)
        {
            const   uint8*  src =   rgba + size_t(by * 4) * width * 4 + size_t(bx) * 16;
            /// 每两行 32 字节成对搬运,减少一半访存指令
            _mm256_store_si256(reinterpret_cast<__m256i*>(block + 0),
                               _mm256_loadu2_m128i(reinterpret_cast<const __m128i*>(src + size_t(1) * width * 4),
                                                   reinterpret_cast<const __m128i*>(src + size_t(0) * width * 4)));
            _mm256_store_si256(reinterpret_cast<__m256i*>(block + 32),
                               _mm256_loadu2_m128i(reinterpret_cast<const __m128i*>(src + size_t(3) * width * 4),
                                                   reinterpret_cast<const __m128i*>(src + size_t(2) * width * 4)));
        }
    }

    /// <summary>
    /// 运行时探测 CPU/OS 是否支持 AVX2(结果缓存,后续调用直接返回)
    /// </summary>
    /// <returns>true:可进入 AVX2 入口;false:回退 SSE2 或标量实现</returns>
    bool    bc5Avx2Supported()
    {
        static  const   bool    supported   =   []
        {
#if defined(_MSC_VER)
            int     regs[4] =   { 0, 0, 0, 0 };
            __cpuid(regs,0);
            if  (regs[0] < 7)
                return  false;
            __cpuid(regs,1);
            /// 第 1 叶:OSXSAVE(bit 27) 与 AVX(bit 28) 必须同时具备
            if  ((regs[2] & (1 << 27)) == 0 || (regs[2] & (1 << 28)) == 0)
                return  false;
            /// XCR0 的 XMM(bit 1) 与 YMM(bit 2) 必须已由 OS 打开
            if  ((_xgetbv(0) & 0x6) != 0x6)
                return  false;
            __cpuidex(regs,7,0);
            /// 第 7 叶 EBX 的 bit 5 即 AVX2
            return  (regs[1] & (1 << 5)) != 0;
#else
            uint32  eax =   0;
            uint32  ebx =   0;
            uint32  ecx =   0;
            uint32  edx =   0;

            __asm__ __volatile__("cpuid"
                                 :   "=a"(eax),"=b"(ebx),"=c"(ecx),"=d"(edx)
                                 :   "a"(0u));
            if  (eax < 7)
                return  false;
            __asm__ __volatile__("cpuid"
                                 :   "=a"(eax),"=b"(ebx),"=c"(ecx),"=d"(edx)
                                 :   "a"(1u));
            if  ((ecx & (1u << 27)) == 0 || (ecx & (1u << 28)) == 0)
                return  false;

            uint32  xcrLo   =   0;
            uint32  xcrHi   =   0;
            __asm__ __volatile__("xgetbv"
                                 :   "=a"(xcrLo),"=d"(xcrHi)
                                 :   "c"(0u));
            FE::UNUSED(xcrHi);
            if  ((xcrLo & 0x6u) != 0x6u)
                return  false;

            __asm__ __volatile__("cpuid"
                                 :   "=a"(eax),"=b"(ebx),"=c"(ecx),"=d"(edx)
                                 :   "a"(7u),"c"(0u));
            return  (ebx & (1u << 5)) != 0;
#endif
        }();
        return  supported;
    }

    /// <summary>
    /// AVX2 版整图编码:块对齐(宽高均为 4 的倍数)的 RGBA8 图 → BC5 块数据
    /// 每 8 块一组做批量抽取与位打包(先 R 平面写 out+0,再 G 平面写 out+8),
    /// 行内不足 8 块的尾块回退单块编码
    /// </summary>
    /// <param name="inBuf">源图 RGBA8 紧凑像素(行距 width*4)</param>
    /// <param name="outBuf">目标块数据缓冲(每块 16 字节)</param>
    /// <param name="width">源图宽度(像素,4 的倍数)</param>
    /// <param name="height">源图高度(像素,4 的倍数)</param>
    void    compressImageBC5AVX2(const uint8* inBuf,uint8* outBuf,uint32 width,uint32 height)
    {
        const   uint32  bw      =   width / 4;
        const   uint32  bh      =   height / 4;

        alignas(32) uint8   block[64];
        alignas(32) uint8   oct[128];
        const   uint32      rowBytes    =   width * 4;
        for (uint32 by = 0; by < bh; ++by)
        {
            const   uint8*  row =   inBuf + size_t(by * 4) * rowBytes;
            uint32          bx  =   0;
            for (; bx + 8 <= bw; bx += 8)
            {
                uint8*          dst =   outBuf + (size_t(by) * bw + bx) * FEBc5::BLOCK_BYTES;
                const   uint8*  src =   row + size_t(bx) * 16;
                bc5GatherOctChannelAVX2<0>(oct,src,rowBytes);
                bc5CompressAlphaOctAVX2(dst,FEBc5::BLOCK_BYTES,oct);
                bc5GatherOctChannelAVX2<8>(oct,src,rowBytes);
                bc5CompressAlphaOctAVX2(dst + 8,FEBc5::BLOCK_BYTES,oct);
            }
            for (; bx < bw; ++bx)
            {
                uint8*  dst =   outBuf + (size_t(by) * bw + bx) * FEBc5::BLOCK_BYTES;
                bc5GatherBlockAVX2(inBuf,width,bx,by,block);
                bc5CompressAlphaBlockAVX2(dst + 0,block + 0,4);
                bc5CompressAlphaBlockAVX2(dst + 8,block + 1,4);
            }
        }
    }
}

#endif  /// FEBC5_AVX2_AVAILABLE
