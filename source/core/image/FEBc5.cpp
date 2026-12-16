// ============================================================================
// FEBc5 - BC5(ATI2)块压缩:标量后端 + SSE2 后端 + 运行时调度
//
// 模块职责
//   把紧凑 RGBA8 像素的 R/G 两个通道编码为 BC5 块数据(每 4x4 texel 一块,块内
//   先 R 平面后 G 平面),不依赖任何第三方库。本文件包含标量后端、SSE2 后端以及
//   FEBc5 的全部非 AVX2 成员函数;AVX2 后端放在本文件的 AVX2 段
//   (该段用 pragma GCC target 局部开启指令集),本文件只做前置声明与运行期探测后的分派,
//   因此整个库不要求 CPU 支持 AVX2。
//
// 三套后端(输出逐字节一致,接口签名完全一致)
//   - Scalar:通用 C++,算法基准实现,任何平台可用,单块串行
//   - SSE2  :4 块一组批量抽取通道 + 极值归约 + 3bit 索引选择 + 位打包,两个平面各一遍
//   - AVX2  :同一算法的 256 位实现,8 块一组(仅 FEBC5_AVX2_AVAILABLE,需探测)
//
// 输出布局(每块 16 字节)
//   [0..7]  R 平面:[0] 最大端点 | [1] 最小端点 | [2..7] 16 个 3bit 索引(LSB 在前)
//   [8..15] G 平面:同上布局
//   源通道固定取 RGBA8 的 R/G 通道,与 GPU 解码 BC5 的语义一致。
//
// 本模块与 FEBc1 / FEBc2 / FEBc3 / FEBc4 完全独立:端点搜索、索引反解与各后端
// 实现都在各自文件内,互不包含、互不调用(BC4 的代码在本文件内另存一份,块内
// 前缀统一为 bc5)。
// ============================================================================

#include    "FEBc5.h"

#include    <cstring>
#include    <cmath>
#include    <vector>
#include    <algorithm>

#if defined(FEBC5_SSE2_AVAILABLE)
    #include    <emmintrin.h>
#endif

#if defined(FEBC5_AVX2_AVAILABLE)
    #include    <immintrin.h>
#endif

namespace   FE
{
#if defined(FEBC5_AVX2_AVAILABLE)
    /// <summary>
    /// AVX2 后端的运行期探测(实现在本文件的 AVX2 段,结果内部缓存)
    /// </summary>
    /// <returns>true:可进入 AVX2 入口;false:回退 SSE2 或标量实现</returns>
    bool    bc5Avx2Supported();

    /// <summary>
    /// AVX2 版整图编码(实现在本文件的 AVX2 段)
    /// 调用前必须确认 bc5Avx2Supported() 为 true
    /// </summary>
    /// <param name="inBuf">源图 RGBA8 紧凑像素(行距 width*4)</param>
    /// <param name="outBuf">目标块数据缓冲(每块 16 字节)</param>
    /// <param name="width">源图宽度(像素,4 的倍数)</param>
    /// <param name="height">源图高度(像素,4 的倍数)</param>
    void    compressImageBC5AVX2(const uint8* inBuf,uint8* outBuf,uint32 width,uint32 height);
#endif

    namespace
    {
        /// <summary>
        /// 取出整幅块对齐图像中的 4x4 块(64 字节 RGBA8,raster 行序)
        /// </summary>
        /// <param name="rgba">块对齐 RGBA8 紧凑图像(行距 width*4)</param>
        /// <param name="width">图像宽度(4 的倍数)</param>
        /// <param name="bx">块列索引</param>
        /// <param name="by">块行索引</param>
        /// <param name="block">输出 64 字节块</param>
        void    bc5GatherBlock(const uint8* rgba,uint32 width,uint32 bx,uint32 by,uint8* block)
        {
            const   uint8*  src =   rgba + size_t(by * 4) * width * 4 + size_t(bx) * 16;
            for (int y = 0; y < 4; ++y)
                std::memcpy(block + y * 16,src + size_t(y) * width * 4,16);
        }

        /// <summary>
        /// 单通道块编码:8bit 极值端点 + 16 个 3bit 索引,索引按线性插值反解
        /// (BC5 的源通道步长为 4,R 平面起始偏移 0、G 平面起始偏移 1)
        /// </summary>
        /// <param name="dest">输出 8 字节</param>
        /// <param name="src">首像素的通道起始地址</param>
        /// <param name="stride">像素间字节步长(BC5 为 4)</param>
        void    bc5CompressAlphaBlock(uint8* dest,const uint8* src,int stride)
        {
            int     mn  =   src[0];
            int     mx  =   src[0];
            for (int i = 1; i < 16; ++i)
            {
                const   int     v   =   src[i * stride];
                if (v < mn)         mn  =   v;
                else if (v > mx)    mx  =   v;
            }

            dest[0] =   uint8(mx);
            dest[1] =   uint8(mn);
            uint8*      d   =   dest + 2;

            const   int     dist    =   mx - mn;
            const   int     dist4   =   dist * 4;
            const   int     dist2   =   dist * 2;
            /// 端点间距过小时改用偏移 bias,避免所有索引退化为 0
            int     bias    =   (dist < 8) ? (dist - 1) : (dist / 2 + 2);
            bias    -=  mn * 7;

            int     bits    =   0;
            int     mask    =   0;
            for (int i = 0; i < 16; ++i)
            {
                int     a   =   src[i * stride] * 7 + bias;
                int     ind;
                int     t;
                t   =   (a >= dist4) ? -1 : 0;
                ind =   t & 4;
                a   -=  dist4 & t;
                t   =   (a >= dist2) ? -1 : 0;
                ind +=  t & 2;
                a   -=  dist2 & t;
                ind +=  (a >= dist) ? 1 : 0;

                /// 线性索引 → DXT 索引(0/1 为端点),与硬件解码顺序一致
                ind =   -ind & 7;
                ind ^=  (2 > ind) ? 1 : 0;

                mask    |=  ind << bits;
                bits    +=  3;
                if (bits >= 8)
                {
                    *d++    =   uint8(mask);
                    mask    >>= 8;
                    bits    -=  8;
                }
            }
        }

#if defined(FEBC5_SSE2_AVAILABLE)
        /// <summary>
        /// 16 字节向量内取最小字节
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
        /// 由端点间距构造 3bit 索引选择所需的常量(与标量版同序)
        /// </summary>
        struct  Bc5AlphaConstSSE2
        {
            __m128i     bias;
            __m128i     dist4;
            __m128i     dist2;
            __m128i     dist;
            __m128i     v7;
            __m128i     zero;
            __m128i     one;
        };

        /// <summary>
        /// 构造索引选择常量
        /// </summary>
        /// <param name="mn">通道最小值</param>
        /// <param name="mx">通道最大值</param>
        /// <returns>常量集合</returns>
        inline  Bc5AlphaConstSSE2   bc5MakeAlphaConstSSE2(int mn,int mx)
        {
            const   int     dist    =   mx - mn;
            int     bias    =   (dist < 8) ? (dist - 1) : (dist / 2 + 2);
            bias    -=  mn * 7;

            Bc5AlphaConstSSE2   k;
            k.bias  =   _mm_set1_epi16(int16(bias));
            k.dist4 =   _mm_set1_epi16(int16(dist * 4));
            k.dist2 =   _mm_set1_epi16(int16(dist * 2));
            k.dist  =   _mm_set1_epi16(int16(dist));
            k.v7    =   _mm_set1_epi16(7);
            k.zero  =   _mm_setzero_si128();
            k.one   =   _mm_set1_epi16(1);
            return  k;
        }

        /// <summary>
        /// 16 个通道值 → 16 个 DXT 3bit 索引(int16)
        /// </summary>
        /// <param name="v">16 个通道值(int16)</param>
        /// <param name="k">索引常量</param>
        /// <returns>16 个 0~7 的索引(int16)</returns>
        inline  __m128i bc5AlphaIndicesSSE2(__m128i v,const Bc5AlphaConstSSE2& k)
        {
            const   __m128i v4  =   _mm_set1_epi16(4);
            const   __m128i v2  =   _mm_set1_epi16(2);

            __m128i a   =   _mm_add_epi16(_mm_mullo_epi16(v,k.v7),k.bias);
            __m128i t   =   _mm_cmpgt_epi16(a,_mm_sub_epi16(k.dist4,k.one));
            __m128i ind =   _mm_and_si128(t,v4);
            a   =   _mm_sub_epi16(a,_mm_and_si128(t,k.dist4));
            t   =   _mm_cmpgt_epi16(a,_mm_sub_epi16(k.dist2,k.one));
            ind =   _mm_add_epi16(ind,_mm_and_si128(t,v2));
            a   =   _mm_sub_epi16(a,_mm_and_si128(t,k.dist2));
            t   =   _mm_cmpgt_epi16(a,_mm_sub_epi16(k.dist,k.one));
            ind =   _mm_sub_epi16(ind,t);
            ind =   _mm_and_si128(_mm_sub_epi16(k.zero,ind),k.v7);
            const   __m128i lt2 =   _mm_cmpgt_epi16(v2,ind);
            return  _mm_xor_si128(ind,_mm_and_si128(lt2,k.one));
        }

        /// <summary>
        /// 把 16 个 3bit 索引打包成 6 字节(LSB 在前,与标量串行打包逐字节一致)
        /// </summary>
        /// <param name="d">输出 6 字节</param>
        /// <param name="lo">索引 0~7(int16)</param>
        /// <param name="hi">索引 8~15(int16)</param>
        inline  void    bc5PackTripleIndicesSSE2(uint8* d,const __m128i lo,const __m128i hi)
        {
            /// 每 4 个索引合成一个 12bit 组:g = i0 + 8*i1 + 64*i2 + 512*i3
            const   __m128i w18     =   _mm_set1_epi32(0x00080001);
            const   __m128i a       =   _mm_madd_epi16(lo,w18);
            const   __m128i g01     =   _mm_add_epi32(a,_mm_slli_epi32(_mm_srli_si128(a,4),6));
            const   __m128i b       =   _mm_madd_epi16(hi,w18);
            const   __m128i g23     =   _mm_add_epi32(b,_mm_slli_epi32(_mm_srli_si128(b,4),6));

            alignas(16) int     t[4];
            alignas(16) int     u[4];
            _mm_store_si128(reinterpret_cast<__m128i*>(t),g01);
            _mm_store_si128(reinterpret_cast<__m128i*>(u),g23);

            const   uint32  w0  =   uint32(t[0]) | (uint32(t[2]) << 12) | (uint32(u[0] & 0xFF) << 24);
            const   uint32  w1  =   uint32(u[0] >> 8) | (uint32(u[2]) << 4);
            d[0]    =   uint8(w0);
            d[1]    =   uint8(w0 >> 8);
            d[2]    =   uint8(w0 >> 16);
            d[3]    =   uint8(w0 >> 24);
            d[4]    =   uint8(w1);
            d[5]    =   uint8(w1 >> 8);
        }

        /// <summary>
        /// SSE2 版单通道块编码:极值归约、3bit 索引选择与位打包全部向量化
        /// </summary>
        /// <param name="dest">输出 8 字节(单个平面)</param>
        /// <param name="src">首像素通道地址</param>
        /// <param name="stride">像素步长</param>
        void    bc5CompressAlphaBlockSSE2(uint8* dest,const uint8* src,int stride)
        {
            alignas(16) uint8   v[16];
            for (int i = 0; i < 16; ++i)
                v[i]    =   src[i * stride];

            const   __m128i vals    =   _mm_load_si128(reinterpret_cast<const __m128i*>(v));
            const   int     mn      =   bc5HminU8(vals);
            const   int     mx      =   bc5HmaxU8(vals);

            dest[0] =   uint8(mx);
            dest[1] =   uint8(mn);

            const   Bc5AlphaConstSSE2   k   =   bc5MakeAlphaConstSSE2(mn,mx);
            const   __m128i zero            =   _mm_setzero_si128();
            const   __m128i lo              =   bc5AlphaIndicesSSE2(_mm_unpacklo_epi8(vals,zero),k);
            const   __m128i hi              =   bc5AlphaIndicesSSE2(_mm_unpackhi_epi8(vals,zero),k);
            bc5PackTripleIndicesSSE2(dest + 2,lo,hi);
        }

        /// <summary>
        /// SSE2 版 4 块单平面编码:一次对 4 个相邻块做索引选择与位打包
        /// </summary>
        /// <param name="dest">首块输出地址(指向该平面的 8 字节区)</param>
        /// <param name="dstStride">块间输出字节步长(BC5 为 16)</param>
        /// <param name="vals">4 块 × 16 个通道值(紧凑,16 字节对齐)</param>
        void    bc5CompressAlphaQuadSSE2(uint8* dest,size_t dstStride,const uint8* vals)
        {
            const   __m128i zero    =   _mm_setzero_si128();
            for (int b = 0; b < 4; ++b)
            {
                const   __m128i v       =   _mm_load_si128(reinterpret_cast<const __m128i*>(vals + b * 16));
                const   int     mn      =   bc5HminU8(v);
                const   int     mx      =   bc5HmaxU8(v);

                uint8*  d       =   dest + dstStride * size_t(b);
                d[0]    =   uint8(mx);
                d[1]    =   uint8(mn);

                const   Bc5AlphaConstSSE2   k   =   bc5MakeAlphaConstSSE2(mn,mx);
                const   __m128i lo              =   bc5AlphaIndicesSSE2(_mm_unpacklo_epi8(v,zero),k);
                const   __m128i hi              =   bc5AlphaIndicesSSE2(_mm_unpackhi_epi8(v,zero),k);
                bc5PackTripleIndicesSSE2(d + 2,lo,hi);
            }
        }

        /// <summary>
        /// 批量抽取 4 个相邻块的同一通道值(向量化解交错)
        /// </summary>
        /// <param name="out">输出 4×16 字节(16 字节对齐)</param>
        /// <param name="src">首块首行首像素地址</param>
        /// <param name="imgStride">图像行字节数(width*4)</param>
        template<int SHIFT>
        inline  void    bc5GatherQuadChannelSSE2(uint8* out,const uint8* src,uint32 imgStride)
        {
            const   __m128i mask    =   _mm_set1_epi32(0xFF);
            for (int b = 0; b < 4; ++b)
            {
                const   uint8*  p   =   src + size_t(b) * 16;
                __m128i r0  =   _mm_and_si128(_mm_srli_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p)),SHIFT),mask);
                __m128i r1  =   _mm_and_si128(_mm_srli_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p + imgStride)),SHIFT),mask);
                __m128i r2  =   _mm_and_si128(_mm_srli_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p + size_t(imgStride) * 2)),SHIFT),mask);
                __m128i r3  =   _mm_and_si128(_mm_srli_epi32(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p + size_t(imgStride) * 3)),SHIFT),mask);
                const   __m128i v   =   _mm_packus_epi16(_mm_packs_epi32(r0,r1),_mm_packs_epi32(r2,r3));
                _mm_store_si128(reinterpret_cast<__m128i*>(out + b * 16),v);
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
        void    bc5GatherBlockSSE2(const uint8* rgba,uint32 width,uint32 bx,uint32 by,uint8* block)
        {
            const   uint8*  src =   rgba + size_t(by * 4) * width * 4 + size_t(bx) * 16;
            for (int y = 0; y < 4; ++y)
                _mm_store_si128(reinterpret_cast<__m128i*>(block + y * 16),
                                _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + size_t(y) * width * 4)));
        }
#endif

        /// <summary>
        /// 标量版整图编码(输入已块对齐,每个块依次编码 R 平面与 G 平面)
        /// </summary>
        /// <param name="rgba">块对齐 RGBA8 紧凑图像(行距 width*4)</param>
        /// <param name="width">图像宽度(4 的倍数)</param>
        /// <param name="height">图像高度(4 的倍数)</param>
        /// <param name="out">目标块数据缓冲(每块 16 字节)</param>
        void    bc5EncodePlaneScalar(const uint8* rgba,uint32 width,uint32 height,uint8* out)
        {
            const   uint32  bw      =   width / 4;
            const   uint32  bh      =   height / 4;

            uint8   block[64];
            for (uint32 by = 0; by < bh; ++by)
            {
                for (uint32 bx = 0; bx < bw; ++bx)
                {
                    bc5GatherBlock(rgba,width,bx,by,block);
                    uint8*  dst =   out + (size_t(by) * bw + bx) * FEBc5::BLOCK_BYTES;
                    bc5CompressAlphaBlock(dst + 0,block + 0,4);
                    bc5CompressAlphaBlock(dst + 8,block + 1,4);
                }
            }
        }

#if defined(FEBC5_SSE2_AVAILABLE)
        /// <summary>
        /// SSE2 版整图编码(输入已块对齐):4 块一组批量处理,行内尾块回退单块,
        /// 每个块先处理 R 平面(写 out+0)再处理 G 平面(写 out+8)
        /// </summary>
        /// <param name="rgba">块对齐 RGBA8 紧凑图像(行距 width*4)</param>
        /// <param name="width">图像宽度(4 的倍数)</param>
        /// <param name="height">图像高度(4 的倍数)</param>
        /// <param name="out">目标块数据缓冲(每块 16 字节)</param>
        void    bc5EncodePlaneSSE2(const uint8* rgba,uint32 width,uint32 height,uint8* out)
        {
            const   uint32  bw      =   width / 4;
            const   uint32  bh      =   height / 4;

            alignas(16) uint8   block[64];
            alignas(16) uint8   quad[64];
            const   uint32      rowBytes    =   width * 4;
            for (uint32 by = 0; by < bh; ++by)
            {
                const   uint8*  row =   rgba + size_t(by * 4) * rowBytes;
                uint32          bx  =   0;
                for (; bx + 4 <= bw; bx += 4)
                {
                    uint8*          dst =   out + (size_t(by) * bw + bx) * FEBc5::BLOCK_BYTES;
                    const   uint8*  src =   row + size_t(bx) * 16;
                    bc5GatherQuadChannelSSE2<0>(quad,src,rowBytes);
                    bc5CompressAlphaQuadSSE2(dst,FEBc5::BLOCK_BYTES,quad);
                    bc5GatherQuadChannelSSE2<8>(quad,src,rowBytes);
                    bc5CompressAlphaQuadSSE2(dst + 8,FEBc5::BLOCK_BYTES,quad);
                }
                for (; bx < bw; ++bx)
                {
                    uint8*  dst =   out + (size_t(by) * bw + bx) * FEBc5::BLOCK_BYTES;
                    bc5GatherBlockSSE2(rgba,width,bx,by,block);
                    bc5CompressAlphaBlockSSE2(dst + 0,block + 0,4);
                    bc5CompressAlphaBlockSSE2(dst + 8,block + 1,4);
                }
            }
        }
#endif

        /// <summary>
        /// 把请求的后端解析为当前平台/CPU 真实可用的后端
        /// </summary>
        /// <param name="backend">请求的后端(可为 AUTO 或不可用后端)</param>
        /// <returns>实际执行的后端(不会返回 BACKEND_AUTO)</returns>
        FEBc5::EBackend     resolveBackend(FEBc5::EBackend backend)
        {
            if (backend == FEBc5::BACKEND_SCALAR || backend == FEBc5::BACKEND_SSE2 || backend == FEBc5::BACKEND_AVX2)
            {
                if (FEBc5::isBackendAvailable(backend))
                    return  backend;
            }
            return  FEBc5::bestBackend();
        }

        /// <summary>
        /// 用已解析出的后端编码块对齐(宽高均为 4 的倍数)的 RGBA8 图
        /// </summary>
        /// <param name="backend">已解析出的实际后端(不会为 BACKEND_AUTO)</param>
        /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
        /// <param name="width">源图宽度(像素,4 的倍数)</param>
        /// <param name="height">源图高度(像素,4 的倍数)</param>
        /// <param name="out">目标块缓冲(每块 16 字节)</param>
        void    encodeAligned(FEBc5::EBackend backend,const uint8* rgba,uint32 width,uint32 height,uint8* out)
        {
            switch (backend)
            {
            case    FEBc5::BACKEND_SSE2:
#if defined(FEBC5_SSE2_AVAILABLE)
                bc5EncodePlaneSSE2(rgba,width,height,out);
#else
                bc5EncodePlaneScalar(rgba,width,height,out);
#endif
                break;
            case    FEBc5::BACKEND_AVX2:
#if defined(FEBC5_AVX2_AVAILABLE)
                compressImageBC5AVX2(rgba,out,width,height);
#else
                bc5EncodePlaneScalar(rgba,width,height,out);
#endif
                break;
            default:
                bc5EncodePlaneScalar(rgba,width,height,out);
                break;
            }
        }
    }

    /// <summary>
    /// 该格式是否由本模块处理
    /// </summary>
    /// <param name="fmt">目标块压缩格式</param>
    /// <returns>true:BC5 的 UNORM;false:其它格式(含 BC5_SNORM)</returns>
    bool    FEBc5::isValidFormat(FEFormat fmt)
    {
        return  fmt == FMT_BC5_UNORM;
    }

    /// <summary>
    /// 该格式单块字节数
    /// </summary>
    /// <param name="fmt">块压缩格式</param>
    /// <returns>16;非本模块格式返回 0</returns>
    uint32  FEBc5::blockByteOf(FEFormat fmt)
    {
        return  isValidFormat(fmt) ? BLOCK_BYTES : 0;
    }

    /// <summary>
    /// 该后端在当前平台/CPU 上是否可用
    /// </summary>
    /// <param name="backend">后端(传 BACKEND_AUTO 恒为 true)</param>
    /// <returns>true:可调用对应实现;false:需回退到其它后端</returns>
    bool    FEBc5::isBackendAvailable(EBackend backend)
    {
        switch (backend)
        {
        case    BACKEND_AUTO:
        case    BACKEND_SCALAR:
            return  true;
        case    BACKEND_SSE2:
#if defined(FEBC5_SSE2_AVAILABLE)
            return  true;
#else
            return  false;
#endif
        case    BACKEND_AVX2:
#if defined(FEBC5_AVX2_AVAILABLE)
            /// AVX2 必须做运行期探测(含 OS 对 YMM 上下文的保存能力)
            return  bc5Avx2Supported();
#else
            return  false;
#endif
        default:
            return  false;
        }
    }

    /// <summary>
    /// 当前平台/CPU 上性能最优的可用后端
    /// </summary>
    /// <returns>AVX2(CPU 支持时)→ SSE2 → 标量</returns>
    FEBc5::EBackend    FEBc5::bestBackend()
    {
        if (isBackendAvailable(BACKEND_AVX2))
            return  BACKEND_AVX2;
        if (isBackendAvailable(BACKEND_SSE2))
            return  BACKEND_SSE2;
        return  BACKEND_SCALAR;
    }

    /// <summary>
    /// 后端名称(用于日志/测试输出)
    /// </summary>
    /// <param name="backend">后端</param>
    /// <returns>静态字符串</returns>
    const char* FEBc5::backendName(EBackend backend)
    {
        switch (backend)
        {
        case    BACKEND_AUTO:   return  "Auto";
        case    BACKEND_SCALAR: return  "Scalar";
        case    BACKEND_SSE2:   return  "SSE2";
        case    BACKEND_AVX2:   return  "AVX2";
        default:                return  "Unknown";
        }
    }

    /// <summary>
    /// 整图编码(统一入口,指定后端)
    /// 宽高不是 4 的倍数时先按边缘复制补齐到块对齐,再递归编码
    /// </summary>
    /// <param name="backend">后端;不可用或传 BACKEND_AUTO 时回退到最优可用实现</param>
    /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
    /// <param name="width">源图宽度(像素,&gt;0)</param>
    /// <param name="height">源图高度(像素,&gt;0)</param>
    /// <param name="out">目标块缓冲,大小为 ceil(w/4)*ceil(h/4)*16</param>
    /// <param name="quality">质量参数(BC5 不使用,保留统一签名)</param>
    void    FEBc5::encodeImage(EBackend backend,const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        /// 入参校验:空指针或零尺寸直接返回,不写目标缓冲
        if (rgba == nullptr || out == nullptr || width == 0 || height == 0)
            return;

        /// 后端先解析一次,补齐后的递归调用沿用它,避免重复探测
        const   EBackend    active  =   resolveBackend(backend);

        /// 宽高非 4 的倍数:按边缘复制补齐成 pw x ph 的紧凑 RGBA8,再递归编码
        if ((width & 3) != 0 || (height & 3) != 0)
        {
            const   uint32      pw  =   ((width + 3) / 4) * 4;
            const   uint32      ph  =   ((height + 3) / 4) * 4;

            std::vector<uint8>  padded(size_t(pw) * ph * 4);
            for (uint32 y = 0; y < ph; ++y)
            {
                /// 纵向越界复制最后一行,横向越界复制最后一个有效像素
                const   uint32  sy      =   (std::min)(y, height - 1);
                const   uint8*  srow    =   rgba + size_t(sy) * width * 4;
                uint8*          drow    =   padded.data() + size_t(y) * pw * 4;
                std::memcpy(drow,srow,size_t(width) * 4);
                for (uint32 x = width; x < pw; ++x)
                    std::memcpy(drow + size_t(x) * 4,drow + size_t(width - 1) * 4,4);
            }

            encodeImage(active,padded.data(),pw,ph,out,quality);
            return;
        }

        /// 已块对齐:按后端分派到标量 / SSE2 / AVX2 平面编码
        encodeAligned(active,rgba,width,height,out);
    }

    /// <summary>
    /// 单块编码(统一入口,指定后端),等价于 4x4 整图
    /// </summary>
    /// <param name="backend">后端;不可用或传 BACKEND_AUTO 时回退到最优可用实现</param>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(16 字节:R 平面 8 字节 + G 平面 8 字节)</param>
    /// <param name="quality">质量参数(BC5 不使用,保留统一签名)</param>
    void    FEBc5::encodeBlock(EBackend backend,const uint8* block,uint8* out,int quality)
    {
        /// 入参校验:空指针直接返回,不写目标缓冲
        if (block == nullptr || out == nullptr)
            return;

        encodeImage(backend,block,4,4,out,quality);
    }

    /// <summary>
    /// 整图编码(自动调度到最优可用后端)
    /// </summary>
    /// <param name="rgba">源图 RGBA8 紧凑像素(行距 width*4)</param>
    /// <param name="width">源图宽度(像素,&gt;0)</param>
    /// <param name="height">源图高度(像素,&gt;0)</param>
    /// <param name="out">目标块缓冲</param>
    /// <param name="quality">质量参数(BC5 不使用,保留统一签名)</param>
    void    FEBc5::encodeImage(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_AUTO,rgba,width,height,out,quality);
    }

    /// <summary>
    /// 单块编码(自动调度到最优可用后端)
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(16 字节)</param>
    /// <param name="quality">质量参数(BC5 不使用,保留统一签名)</param>
    void    FEBc5::encodeBlock(const uint8* block,uint8* out,int quality)
    {
        encodeBlock(BACKEND_AUTO,block,out,quality);
    }

    /// <summary>
    /// 通用 C++ 版整图编码(绕过自动调度)
    /// </summary>
    /// <param name="rgba">源图 RGBA8 紧凑像素</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    /// <param name="out">目标块缓冲</param>
    /// <param name="quality">质量参数(BC5 不使用,保留统一签名)</param>
    void    FEBc5::encodeImageScalar(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_SCALAR,rgba,width,height,out,quality);
    }

    /// <summary>
    /// 通用 C++ 版单块编码
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(16 字节)</param>
    /// <param name="quality">质量参数(BC5 不使用,保留统一签名)</param>
    void    FEBc5::encodeBlockScalar(const uint8* block,uint8* out,int quality)
    {
        encodeBlock(BACKEND_SCALAR,block,out,quality);
    }

#if defined(FEBC5_SSE2_AVAILABLE)
    /// <summary>
    /// SSE2 版整图编码(绕过自动调度)
    /// </summary>
    /// <param name="rgba">源图 RGBA8 紧凑像素</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    /// <param name="out">目标块缓冲</param>
    /// <param name="quality">质量参数(BC5 不使用,保留统一签名)</param>
    void    FEBc5::encodeImageSSE2(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_SSE2,rgba,width,height,out,quality);
    }

    /// <summary>
    /// SSE2 版单块编码
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(16 字节)</param>
    /// <param name="quality">质量参数(BC5 不使用,保留统一签名)</param>
    void    FEBc5::encodeBlockSSE2(const uint8* block,uint8* out,int quality)
    {
        encodeBlock(BACKEND_SSE2,block,out,quality);
    }
#endif

#if defined(FEBC5_AVX2_AVAILABLE)
    /// <summary>
    /// AVX2 版整图编码(绕过自动调度)
    /// </summary>
    /// <param name="rgba">源图 RGBA8 紧凑像素</param>
    /// <param name="width">源图宽度(像素)</param>
    /// <param name="height">源图高度(像素)</param>
    /// <param name="out">目标块缓冲</param>
    /// <param name="quality">质量参数(BC5 不使用,保留统一签名)</param>
    void    FEBc5::encodeImageAVX2(const uint8* rgba,uint32 width,uint32 height,uint8* out,int quality)
    {
        encodeImage(BACKEND_AVX2,rgba,width,height,out,quality);
    }

    /// <summary>
    /// AVX2 版单块编码
    /// </summary>
    /// <param name="block">4x4 RGBA8 块(64 字节,raster 行序)</param>
    /// <param name="out">目标块缓冲(16 字节)</param>
    /// <param name="quality">质量参数(BC5 不使用,保留统一签名)</param>
    void    FEBc5::encodeBlockAVX2(const uint8* block,uint8* out,int quality)
    {
        encodeBlock(BACKEND_AVX2,block,out,quality);
    }
#endif

#if defined(FEBC5_AVX2_AVAILABLE)
    // AVX2 实现已并入本文件:GCC/Clang 需函数级目标特性,用 pragma 包住整段;MSVC 不校验 intrinsic 的目标特性
    #if defined(__clang__)
        #pragma clang attribute push (__attribute__((target("avx2"))), apply_to = function)
    #elif defined(__GNUC__)
        #pragma GCC push_options
        #pragma GCC target("avx2")
    #endif

    namespace
    {
        /// <summary>
        /// 16 字节向量内取最小字节(SSE2 归约,AVX2 侧复用即可)
        /// </summary>
        /// <param name="v">16 个 uint8</param>
        /// <returns>最小值</returns>
        inline  int     bc5HminU8_avx2(const __m128i v)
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
        inline  int     bc5HmaxU8_avx2(const __m128i v)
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
            const   int     mn      =   bc5HminU8_avx2(vals);
            const   int     mx      =   bc5HmaxU8_avx2(vals);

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
                const   int     mn      =   bc5HminU8_avx2(v);
                const   int     mx      =   bc5HmaxU8_avx2(v);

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

    #if defined(__clang__)
        #pragma clang attribute pop
    #elif defined(__GNUC__)
        #pragma GCC pop_options
    #endif
#endif
}
