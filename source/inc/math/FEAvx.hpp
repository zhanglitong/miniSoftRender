#pragma     once
#include    "../FEMath.hpp"

/// AVX/FMA 后端可用性:仅 x86 提供实现。
/// 本文件不做事先探测——由调用方在进入循环前调用一次 avxSupported()/avxFmaSupported() 决定走哪条路径,
/// 确认可用后再调用 avxMultiply()/avxFmaMultiply(),否则在只支持 SSE2 的 CPU 上会触发非法指令
/// (GCC/Clang 用 pragma 局部开启 AVX/FMA 目标特性;MSVC 不校验 intrinsic 的目标特性,
/// 因此开启 FMA 无需全局 /arch:AVX2,也不会让整个模块要求 AVX2 CPU)
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
    #define     FEAVX_AVAILABLE     1
    #include    <immintrin.h>
    #if defined(_MSC_VER)
        #include    <intrin.h>
    #endif
#endif

namespace   FE
{
#if defined(FEAVX_AVAILABLE)
    /// SIMD 能力位:bit0 = AVX,bit1 = FMA
    constexpr   unsigned    kSimdAvx    =   1u << 0;
    constexpr   unsigned    kSimdFma    =   1u << 1;

    /// <summary>
    /// 运行期探测:返回 CPU 的向量能力位(bit0 = AVX,bit1 = FMA);
    /// AVX 与 FMA 都要求操作系统已开启 YMM 上下文保存(XGETBV),否则返回 0;
    /// 结果静态缓存,调用方应在循环外调用一次并保存结果
    /// </summary>
    /// <returns>能力位掩码,0 表示两者都不可用</returns>
    inline  unsigned    simdCaps()
    {
        static  const   unsigned    k_caps  =   []
        {
#if defined(_MSC_VER)
            int     info[4] =   { 0, 0, 0, 0 };
            __cpuid(info,1);
            const   bool    osxsave =   (info[2] & (1 << 27)) != 0;
            const   bool    avx     =   (info[2] & (1 << 28)) != 0;
            /// xcr0 最低两位分别对应 SSE 与 AVX 状态,必须同时置位才可执行 AVX 指令
            if (!osxsave || !avx || (_xgetbv(0) & 0x6) != 0x6)
                return  0u;
            unsigned        caps    =   kSimdAvx;
            /// FMA 基于 VEX 编码,AVX 可用后再看 CPUID.01H:ECX 的 bit12
            if ((info[2] & (1 << 12)) != 0)
                caps    |=  kSimdFma;
            return  caps;
#else
            __builtin_cpu_init();
            unsigned        caps    =   0u;
            if (__builtin_cpu_supports("avx") != 0)
                caps    |=  kSimdAvx;
            if (__builtin_cpu_supports("fma") != 0)
                caps    |=  kSimdFma;
            return  caps;
#endif
        }();
        return  k_caps;
    }
    /// <summary>
    /// CPU 是否支持 AVX 且操作系统已保存 YMM 上下文
    /// </summary>
    /// <returns>true 表示可安全调用本文件的 avxMultiply()</returns>
    inline  bool    avxSupported()
    {
        return  (simdCaps() & kSimdAvx) != 0u;
    }
    /// <summary>
    /// CPU 是否同时支持 AVX 与 FMA(FMA 依赖 AVX,两者需同时成立)
    /// </summary>
    /// <returns>true 表示可安全调用本文件的 avxFmaMultiply()</returns>
    inline  bool    avxFmaSupported()
    {
        return  (simdCaps() & (kSimdAvx | kSimdFma)) == (kSimdAvx | kSimdFma);
    }

    /// AVX 矩阵内核:整体以 AVX 目标特性编译,调用前必须已确认 avxSupported() 为 true
#if defined(__clang__)
    #pragma clang attribute push (__attribute__((target("avx"))), apply_to = function)
#elif defined(__GNUC__)
    #pragma GCC push_options
    #pragma GCC target("avx")
#endif
    /// <summary>
    /// AVX 矩阵乘法 out = a * b(调用前须确认 avxSupported() 为 true);
    /// 列主序,每列按 k=0..3 的顺序累加,与标量实现的结果逐位一致
    /// </summary>
    /// <param name="a">左矩阵</param>
    /// <param name="b">右矩阵</param>
    /// <returns>乘积矩阵</returns>
    inline  mat4r   avxMultiply(const mat4r& a,const mat4r& b)
    {
        const   double* pa  =   &a[0].x;
        const   double* pb  =   &b[0].x;
        mat4r           out;
        double*         po  =   &out[0].x;
        /// 左矩阵的 4 列各占一个 YMM 寄存器,整个循环不再重复加载
        const   __m256d a0  =   _mm256_loadu_pd(pa);
        const   __m256d a1  =   _mm256_loadu_pd(pa + 4);
        const   __m256d a2  =   _mm256_loadu_pd(pa + 8);
        const   __m256d a3  =   _mm256_loadu_pd(pa + 12);
        for (int j = 0;j < 4;++j)
        {
            const   double* pj  =   pb + j * 4;
            __m256d         r   =   _mm256_mul_pd(_mm256_broadcast_sd(pj),a0);
            r   =   _mm256_add_pd(r,_mm256_mul_pd(_mm256_broadcast_sd(pj + 1),a1));
            r   =   _mm256_add_pd(r,_mm256_mul_pd(_mm256_broadcast_sd(pj + 2),a2));
            r   =   _mm256_add_pd(r,_mm256_mul_pd(_mm256_broadcast_sd(pj + 3),a3));
            _mm256_storeu_pd(po + j * 4,r);
        }
        return  out;
    }
    /// <summary>
    /// AVX 矩阵链乘 out = a * b * c(调用前须确认 avxSupported() 为 true);
    /// 中间结果 a * b 保留在寄存器中直接参与第二轮乘法,避免写回内存再读
    /// </summary>
    /// <param name="a">第一个矩阵</param>
    /// <param name="b">第二个矩阵</param>
    /// <param name="c">第三个矩阵</param>
    /// <returns>(a * b) * c 的结果</returns>
    inline  mat4r   avxMultiply(const mat4r& a,const mat4r& b,const mat4r& c)
    {
        const   double* pa  =   &a[0].x;
        const   double* pb  =   &b[0].x;
        const   double* pc  =   &c[0].x;
        const   __m256d a0  =   _mm256_loadu_pd(pa);
        const   __m256d a1  =   _mm256_loadu_pd(pa + 4);
        const   __m256d a2  =   _mm256_loadu_pd(pa + 8);
        const   __m256d a3  =   _mm256_loadu_pd(pa + 12);
        __m256d         t[4];
        for (int j = 0;j < 4;++j)
        {
            const   double* pj  =   pb + j * 4;
            __m256d         r   =   _mm256_mul_pd(_mm256_broadcast_sd(pj),a0);
            r   =   _mm256_add_pd(r,_mm256_mul_pd(_mm256_broadcast_sd(pj + 1),a1));
            r   =   _mm256_add_pd(r,_mm256_mul_pd(_mm256_broadcast_sd(pj + 2),a2));
            r   =   _mm256_add_pd(r,_mm256_mul_pd(_mm256_broadcast_sd(pj + 3),a3));
            t[j]    =   r;
        }
        mat4r           out;
        double*         po  =   &out[0].x;
        for (int j = 0;j < 4;++j)
        {
            const   double* pj  =   pc + j * 4;
            __m256d         r   =   _mm256_mul_pd(_mm256_broadcast_sd(pj),t[0]);
            r   =   _mm256_add_pd(r,_mm256_mul_pd(_mm256_broadcast_sd(pj + 1),t[1]));
            r   =   _mm256_add_pd(r,_mm256_mul_pd(_mm256_broadcast_sd(pj + 2),t[2]));
            r   =   _mm256_add_pd(r,_mm256_mul_pd(_mm256_broadcast_sd(pj + 3),t[3]));
            _mm256_storeu_pd(po + j * 4,r);
        }
        return  out;
    }
    /// <summary>
    /// AVX 矩阵链乘并直写 float 输出:out = a * b * c(调用前须确认 avxSupported() 为 true);
    /// 每列累加结果用 _mm256_cvtpd_ps 一次转成 4 个 float 直接写出,
    /// 省去中间 mat4r 临时对象与逐元素 double→float 转换
    /// </summary>
    /// <param name="a">第一个矩阵</param>
    /// <param name="b">第二个矩阵</param>
    /// <param name="c">第三个矩阵</param>
    /// <param name="out">(a * b) * c 的结果写入此处(float 列主序,容量至少 1 个 mat4)</param>
    inline  void    avxMultiplyTo(const mat4r& a,const mat4r& b,const mat4r& c,mat4* out)
    {
        const   double* pa  =   &a[0].x;
        const   double* pb  =   &b[0].x;
        const   double* pc  =   &c[0].x;
        const   __m256d a0  =   _mm256_loadu_pd(pa);
        const   __m256d a1  =   _mm256_loadu_pd(pa + 4);
        const   __m256d a2  =   _mm256_loadu_pd(pa + 8);
        const   __m256d a3  =   _mm256_loadu_pd(pa + 12);
        __m256d         t[4];
        for (int j = 0;j < 4;++j)
        {
            const   double* pj  =   pb + j * 4;
            __m256d         r   =   _mm256_mul_pd(_mm256_broadcast_sd(pj),a0);
            r   =   _mm256_add_pd(r,_mm256_mul_pd(_mm256_broadcast_sd(pj + 1),a1));
            r   =   _mm256_add_pd(r,_mm256_mul_pd(_mm256_broadcast_sd(pj + 2),a2));
            r   =   _mm256_add_pd(r,_mm256_mul_pd(_mm256_broadcast_sd(pj + 3),a3));
            t[j]    =   r;
        }
        float*          po  =   &out[0][0].x;
        for (int j = 0;j < 4;++j)
        {
            const   double* pj  =   pc + j * 4;
            __m256d         r   =   _mm256_mul_pd(_mm256_broadcast_sd(pj),t[0]);
            r   =   _mm256_add_pd(r,_mm256_mul_pd(_mm256_broadcast_sd(pj + 1),t[1]));
            r   =   _mm256_add_pd(r,_mm256_mul_pd(_mm256_broadcast_sd(pj + 2),t[2]));
            r   =   _mm256_add_pd(r,_mm256_mul_pd(_mm256_broadcast_sd(pj + 3),t[3]));
            _mm_storeu_ps(po + j * 4,_mm256_cvtpd_ps(r));
        }
    }
#if defined(__clang__)
    #pragma clang attribute pop
#elif defined(__GNUC__)
    #pragma GCC pop_options
#endif

    /// FMA 矩阵内核:整体以 avx,fma 目标特性编译,调用前必须已确认 avxFmaSupported() 为 true;
    /// 无需全局 /arch:AVX2——MSVC 不校验 intrinsic 的目标特性,GCC/Clang 由下面的 pragma 局部开启
#if defined(__clang__)
    #pragma clang attribute push (__attribute__((target("avx,fma"))), apply_to = function)
#elif defined(__GNUC__)
    #pragma GCC push_options
    #pragma GCC target("avx,fma")
#endif
    /// <summary>
    /// FMA 矩阵乘法 out = a * b(调用前须确认 avxFmaSupported() 为 true);
    /// 列主序,首列只做乘法,其余三列用乘加合并(_mm256_fmadd_pd)完成;
    /// 乘加合并把两步舍入合并为一次,结果与 avxMultiply() 不保证逐位一致(约 1 ulp)
    /// </summary>
    /// <param name="a">左矩阵</param>
    /// <param name="b">右矩阵</param>
    /// <returns>乘积矩阵</returns>
    inline  mat4r   avxFmaMultiply(const mat4r& a,const mat4r& b)
    {
        const   double* pa  =   &a[0].x;
        const   double* pb  =   &b[0].x;
        mat4r           out;
        double*         po  =   &out[0].x;
        /// 左矩阵的 4 列各占一个 YMM 寄存器,整个循环不再重复加载
        const   __m256d a0  =   _mm256_loadu_pd(pa);
        const   __m256d a1  =   _mm256_loadu_pd(pa + 4);
        const   __m256d a2  =   _mm256_loadu_pd(pa + 8);
        const   __m256d a3  =   _mm256_loadu_pd(pa + 12);
        for (int j = 0;j < 4;++j)
        {
            const   double* pj  =   pb + j * 4;
            __m256d         r   =   _mm256_mul_pd(_mm256_broadcast_sd(pj),a0);
            r   =   _mm256_fmadd_pd(_mm256_broadcast_sd(pj + 1),a1,r);
            r   =   _mm256_fmadd_pd(_mm256_broadcast_sd(pj + 2),a2,r);
            r   =   _mm256_fmadd_pd(_mm256_broadcast_sd(pj + 3),a3,r);
            _mm256_storeu_pd(po + j * 4,r);
        }
        return  out;
    }
    /// <summary>
    /// FMA 矩阵链乘 out = a * b * c(调用前须确认 avxFmaSupported() 为 true);
    /// 中间结果 a * b 保留在寄存器中直接参与第二轮乘法,避免写回内存再读
    /// </summary>
    /// <param name="a">第一个矩阵</param>
    /// <param name="b">第二个矩阵</param>
    /// <param name="c">第三个矩阵</param>
    /// <returns>(a * b) * c 的结果</returns>
    inline  mat4r   avxFmaMultiply(const mat4r& a,const mat4r& b,const mat4r& c)
    {
        const   double* pa  =   &a[0].x;
        const   double* pb  =   &b[0].x;
        const   double* pc  =   &c[0].x;
        const   __m256d a0  =   _mm256_loadu_pd(pa);
        const   __m256d a1  =   _mm256_loadu_pd(pa + 4);
        const   __m256d a2  =   _mm256_loadu_pd(pa + 8);
        const   __m256d a3  =   _mm256_loadu_pd(pa + 12);
        __m256d         t[4];
        for (int j = 0;j < 4;++j)
        {
            const   double* pj  =   pb + j * 4;
            __m256d         r   =   _mm256_mul_pd(_mm256_broadcast_sd(pj),a0);
            r   =   _mm256_fmadd_pd(_mm256_broadcast_sd(pj + 1),a1,r);
            r   =   _mm256_fmadd_pd(_mm256_broadcast_sd(pj + 2),a2,r);
            r   =   _mm256_fmadd_pd(_mm256_broadcast_sd(pj + 3),a3,r);
            t[j]    =   r;
        }
        mat4r           out;
        double*         po  =   &out[0].x;
        for (int j = 0;j < 4;++j)
        {
            const   double* pj  =   pc + j * 4;
            __m256d         r   =   _mm256_mul_pd(_mm256_broadcast_sd(pj),t[0]);
            r   =   _mm256_fmadd_pd(_mm256_broadcast_sd(pj + 1),t[1],r);
            r   =   _mm256_fmadd_pd(_mm256_broadcast_sd(pj + 2),t[2],r);
            r   =   _mm256_fmadd_pd(_mm256_broadcast_sd(pj + 3),t[3],r);
            _mm256_storeu_pd(po + j * 4,r);
        }
        return  out;
    }
    /// <summary>
    /// FMA 矩阵链乘并直写 float 输出:out = a * b * c(调用前须确认 avxFmaSupported() 为 true);
    /// 每列累加结果用 _mm256_cvtpd_ps 一次转成 4 个 float 直接写出,
    /// 省去中间 mat4r 临时对象与逐元素 double→float 转换
    /// </summary>
    /// <param name="a">第一个矩阵</param>
    /// <param name="b">第二个矩阵</param>
    /// <param name="c">第三个矩阵</param>
    /// <param name="out">(a * b) * c 的结果写入此处(float 列主序,容量至少 1 个 mat4)</param>
    inline  void    avxFmaMultiplyTo(const mat4r& a,const mat4r& b,const mat4r& c,mat4* out)
    {
        const   double* pa  =   &a[0].x;
        const   double* pb  =   &b[0].x;
        const   double* pc  =   &c[0].x;
        const   __m256d a0  =   _mm256_loadu_pd(pa);
        const   __m256d a1  =   _mm256_loadu_pd(pa + 4);
        const   __m256d a2  =   _mm256_loadu_pd(pa + 8);
        const   __m256d a3  =   _mm256_loadu_pd(pa + 12);
        __m256d         t[4];
        for (int j = 0;j < 4;++j)
        {
            const   double* pj  =   pb + j * 4;
            __m256d         r   =   _mm256_mul_pd(_mm256_broadcast_sd(pj),a0);
            r   =   _mm256_fmadd_pd(_mm256_broadcast_sd(pj + 1),a1,r);
            r   =   _mm256_fmadd_pd(_mm256_broadcast_sd(pj + 2),a2,r);
            r   =   _mm256_fmadd_pd(_mm256_broadcast_sd(pj + 3),a3,r);
            t[j]    =   r;
        }
        float*          po  =   &out[0][0].x;
        for (int j = 0;j < 4;++j)
        {
            const   double* pj  =   pc + j * 4;
            __m256d         r   =   _mm256_mul_pd(_mm256_broadcast_sd(pj),t[0]);
            r   =   _mm256_fmadd_pd(_mm256_broadcast_sd(pj + 1),t[1],r);
            r   =   _mm256_fmadd_pd(_mm256_broadcast_sd(pj + 2),t[2],r);
            r   =   _mm256_fmadd_pd(_mm256_broadcast_sd(pj + 3),t[3],r);
            _mm_storeu_ps(po + j * 4,_mm256_cvtpd_ps(r));
        }
    }
#if defined(__clang__)
    #pragma clang attribute pop
#elif defined(__GNUC__)
    #pragma GCC pop_options
#endif
#else
    /// <summary>
    /// 非 x86 平台:没有 AVX 后端,恒返回 false,调用方始终走标量路径
    /// </summary>
    /// <returns>false</returns>
    inline  bool    avxSupported()
    {
        return  false;
    }
    /// <summary>
    /// 非 x86 平台:没有 FMA 后端,恒返回 false,调用方始终走标量路径
    /// </summary>
    /// <returns>false</returns>
    inline  bool    avxFmaSupported()
    {
        return  false;
    }
    /// <summary>
    /// 矩阵乘法(标量回退,非 x86 平台不会进入)
    /// </summary>
    /// <param name="a">左矩阵</param>
    /// <param name="b">右矩阵</param>
    /// <returns>乘积矩阵</returns>
    inline  mat4r   avxMultiply(const mat4r& a,const mat4r& b)
    {
        return  a * b;
    }
    /// <summary>
    /// 矩阵链乘(标量回退,非 x86 平台不会进入)
    /// </summary>
    /// <param name="a">第一个矩阵</param>
    /// <param name="b">第二个矩阵</param>
    /// <param name="c">第三个矩阵</param>
    /// <returns>(a * b) * c 的结果</returns>
    inline  mat4r   avxMultiply(const mat4r& a,const mat4r& b,const mat4r& c)
    {
        return  a * b * c;
    }
    /// <summary>
    /// FMA 矩阵乘法(标量回退,非 x86 平台不会进入)
    /// </summary>
    /// <param name="a">左矩阵</param>
    /// <param name="b">右矩阵</param>
    /// <returns>乘积矩阵</returns>
    inline  mat4r   avxFmaMultiply(const mat4r& a,const mat4r& b)
    {
        return  a * b;
    }
    /// <summary>
    /// FMA 矩阵链乘(标量回退,非 x86 平台不会进入)
    /// </summary>
    /// <param name="a">第一个矩阵</param>
    /// <param name="b">第二个矩阵</param>
    /// <param name="c">第三个矩阵</param>
    /// <returns>(a * b) * c 的结果</returns>
    inline  mat4r   avxFmaMultiply(const mat4r& a,const mat4r& b,const mat4r& c)
    {
        return  a * b * c;
    }
    /// <summary>
    /// 矩阵链乘并直写 float 输出(标量回退,非 x86 平台不会进入)
    /// </summary>
    /// <param name="a">第一个矩阵</param>
    /// <param name="b">第二个矩阵</param>
    /// <param name="c">第三个矩阵</param>
    /// <param name="out">(a * b) * c 的结果写入此处</param>
    inline  void    avxMultiplyTo(const mat4r& a,const mat4r& b,const mat4r& c,mat4* out)
    {
        *out    =   mat4(a * b * c);
    }
    /// <summary>
    /// FMA 矩阵链乘并直写 float 输出(标量回退,非 x86 平台不会进入)
    /// </summary>
    /// <param name="a">第一个矩阵</param>
    /// <param name="b">第二个矩阵</param>
    /// <param name="c">第三个矩阵</param>
    /// <param name="out">(a * b) * c 的结果写入此处</param>
    inline  void    avxFmaMultiplyTo(const mat4r& a,const mat4r& b,const mat4r& c,mat4* out)
    {
        *out    =   mat4(a * b * c);
    }
#endif
}
