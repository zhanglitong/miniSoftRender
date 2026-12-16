#pragma     once

#include    <cstdint>

/// SIMD 与位运算的可移植封装:MSVC 走 CRT intrinsic,GCC/Clang 走 __builtin,
/// 业务代码只使用本文件提供的宏与函数,不再各自书写 _MSC_VER 分支。
/// intrinsic 本身(如 _mm256_add_ps/__m256)三家编译器写法一致,差异只在
/// 头文件、目标特性开关与少数 MSVC 专有位运算函数,统一在这里收口。

#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
    #include    <immintrin.h>
#endif

#if defined(_MSC_VER)
    #include    <intrin.h>

    /// MSVC 不对 intrinsic 做目标特性校验,/arch 开关由编译选项决定
    #define     FE_TARGET_SSE41
    #define     FE_TARGET_AVX2
#else
    /// GCC/Clang 要求函数级声明目标特性,否则 AVX2/SSE4.1 intrinsic 无法内联
    #define     FE_TARGET_SSE41     __attribute__((target("sse4.1")))
    #define     FE_TARGET_AVX2      __attribute__((target("avx2")))
#endif

namespace   FE
{
    /// <summary>
    /// 计算 32 位整数的尾随零位数(MSVC 走 _BitScanForward,GCC/Clang 走 __builtin_ctz)
    /// </summary>
    /// <param name="value">待检测的整数</param>
    /// <returns>尾随零位数,输入为 0 时返回 32</returns>
    inline  uint32_t    Ctz32(uint32_t value)
    {
#if defined(_MSC_VER)
        unsigned long   index   =   0;
        return  _BitScanForward(&index,value) ? uint32_t(index) : 32u;
#else
        /// __builtin_ctz(0) 为未定义行为,这里显式返回 32
        return  value != 0 ? uint32_t(__builtin_ctz(value)) : 32u;
#endif
    }
    /// <summary>
    /// 计算 32 位整数的前导零位数(MSVC 走 _BitScanReverse,GCC/Clang 走 __builtin_clz)
    /// </summary>
    /// <param name="value">待检测的整数</param>
    /// <returns>前导零位数,输入为 0 时返回 32</returns>
    inline  uint32_t    Clz32(uint32_t value)
    {
#if defined(_MSC_VER)
        unsigned long   index   =   0;
        return  _BitScanReverse(&index,value) ? uint32_t(31u - index) : 32u;
#else
        /// __builtin_clz(0) 为未定义行为,这里显式返回 32
        return  value != 0 ? uint32_t(__builtin_clz(value)) : 32u;
#endif
    }
}
