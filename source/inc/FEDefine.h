#pragma     once

#ifdef  _MSC_VER
    // C4251: DLL 接口需要导出 STL/GLM 等模板类型的成员
    // 这些模板是 header-only，按 TU 实例化，无法跨 DLL 边界导出。
    // 只要 DLL 和消费者使用相同的编译器/STL 版本，运行时是安全的。
    #pragma  warning(disable:4251)
#endif

#include    <vector>
#include    <stdio.h>
#include    <memory>
#include    <array>
#include    <map>
#include    <set>
#include    <unordered_map>
#include    <unordered_set>
#include    <string>
#include    <variant>
#include    <type_traits>
#include    <algorithm>
#include    <numeric>
#include    <atomic>
#include    <mutex>

#include    <assert.h>
#include    "FEPlatform.h"
#include    "FEFloat16.hpp"
#include    "FEFloat32.hpp"
#include    "FEReference.hpp"
#include    "FERef.hpp"
#include    "FEConst.h"
#include    "FEUnused.hpp"

#if FE_PLATFORM == FE_PLATFORM_WIN32
    #define     API_EXPORT __declspec(dllexport)
    #define     API_IMPORT __declspec(dllimport)
#else
    #define     API_EXPORT
    #define     API_IMPORT
#endif

#ifndef FE_API
    #ifdef  FE_EXPORTS
        #define FE_API  API_EXPORT
    #else
        #define FE_API  API_IMPORT
    #endif
#endif

template<typename T>
using   SharedPtr   =  FE::FERef<T>;

namespace   FE
{
    using   uint8   =   std::uint8_t;
    using   int8    =   std::int8_t;
    using   byte    =   unsigned char;

    using   uint16  =   std::uint16_t;
    using   int16   =   std::int16_t;

    using   uint32  =   std::uint32_t;
    using   uint    =   std::uint32_t;
    using   int32   =   std::int32_t;

    using   uint64  =   std::uint64_t;
    using   int64   =   std::int64_t;



    using   float64 =   double;
    using   real    =   double;
    using   String  =   std::string;
    using   Strings =   std::vector<String>;
    using   PCSTR   =   const char*;
    using   PCVOID  =   const void*;
    using   PVOID   =   void*;
    /// <summary>
    /// 原子布尔:跨线程脏标记/开关统一用它,不要在业务头文件里直接写 std::atomic<bool>
    /// </summary>
    using   AtomicBool  =   std::atomic<bool>;
    using   AtomicUint32    =   std::atomic<uint32_t>;
    using   AtomicInt64     =   std::atomic<int64>;
    using   Mutex           =   std::mutex;
    using   LockGuard       =   std::lock_guard<Mutex>;

    template<typename T, typename... Set>
    constexpr bool is_any_type = (std::is_same_v<T, Set> || ...);

    constexpr int8      MinInt8     =   (std::numeric_limits<int8>::min)();
    constexpr int16     MinInt16    =   (std::numeric_limits<int16>::min)();
    constexpr int32     MinInt32    =   (std::numeric_limits<int32>::min)();

    constexpr int8      MaxInt8     =   (std::numeric_limits<int8>::max)();
    constexpr int16     MaxInt16    =   (std::numeric_limits<int16>::max)();
    constexpr int32     MaxInt32    =   (std::numeric_limits<int32>::max)();

    constexpr uint8     MinUint8    =   (std::numeric_limits<uint8>::min)();
    constexpr uint16    MinUint16   =   (std::numeric_limits<uint16>::min)();
    constexpr uint32    MinUint32   =   (std::numeric_limits<uint32>::min)();

    constexpr uint8     MaxUint8    =   (std::numeric_limits<uint8>::max)();
    constexpr uint16    MaxUint16   =   (std::numeric_limits<uint16>::max)();
    constexpr uint32    MaxUint32   =   (std::numeric_limits<uint32>::max)();

    /// <summary>
    /// 视口取反开关:定义后渲染视口 Y 轴翻转(适配不同图形 API 的坐标系差异)
    /// </summary>
    #define     INVERT_VIEWPORT
}
