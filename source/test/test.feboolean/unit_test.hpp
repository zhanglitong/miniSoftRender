#pragma once

#include <cmath>
#include <cstdio>
#include <cstddef>

/// <summary>
/// FEBoolean 内部单元测试的公共设施:全局计数与断言宏。
/// 所有断言统一打印 "[PASS]/[FAIL] 用例名"。
/// </summary>
namespace unit
{
    /// <summary>
    /// 全局通过计数(定义在头文件中,全部单元测试共享同一实例)。
    /// </summary>
    /// <returns>通过计数引用。</returns>
    inline int& PassCount()
    {
        static int value = 0;
        return value;
    }

    /// <summary>
    /// 全局失败计数(定义在头文件中,全部单元测试共享同一实例)。
    /// </summary>
    /// <returns>失败计数引用。</returns>
    inline int& FailCount()
    {
        static int value = 0;
        return value;
    }

    /// <summary>
    /// 记录一次断言结果,并按统一格式输出。
    /// </summary>
    /// <param name="ok">断言是否成立。</param>
    /// <param name="label">用例名。</param>
    /// <param name="detail">失败时的补充说明,可为 nullptr。</param>
    inline void Report(bool ok, const char* label, const char* detail = nullptr)
    {
        if (ok)
        {
            ++PassCount();
            std::printf("[PASS] %s\n", label);
            return;
        }

        ++FailCount();
        if (detail != nullptr)
            std::printf("[FAIL] %s (%s)\n", label, detail);
        else
            std::printf("[FAIL] %s\n", label);
    }

    /// <summary>
    /// 输出一条跳过信息(不计入 pass/fail)。
    /// </summary>
    /// <param name="label">被跳过的用例名。</param>
    /// <param name="reason">跳过原因。</param>
    inline void Skip(const char* label, const char* reason)
    {
        std::printf("[SKIP] %s (%s)\n", label, reason);
    }

    /// <summary>
    /// 全局已知缺陷(XFAIL)计数(定义在头文件中,全部单元测试共享同一实例)。
    /// </summary>
    /// <returns>已知缺陷计数引用。</returns>
    inline int& XFailCount()
    {
        static int value = 0;
        return value;
    }

    /// <summary>
    /// 记录一次“已知缺陷”断言:期望行为暂未满足时打印 [XFAIL] 且不计失败;
    /// 若缺陷被修复(断言意外成立)则打印 [FAIL],提醒移除 XFAIL 标记。
    /// </summary>
    /// <param name="ok">按期望行为书写的断言是否成立。</param>
    /// <param name="label">用例名。</param>
    /// <param name="issue">已知缺陷说明。</param>
    inline void KnownIssue(bool ok, const char* label, const char* issue)
    {
        if (!ok)
        {
            ++XFailCount();
            std::printf("[XFAIL] %s (已知缺陷: %s)\n", label, issue);
            return;
        }

        ++FailCount();
        std::printf("[FAIL] %s (已知缺陷已修复,请移除 XFAIL 标记)\n", label);
    }

    /// <summary>
    /// 判断两个浮点数在给定容差内是否相等。
    /// 采用相对/绝对混合容差:diff &lt;= tol * max(1, |a|, |b|)。
    /// </summary>
    /// <param name="a">实际值。</param>
    /// <param name="b">期望值。</param>
    /// <param name="tol">容差。</param>
    /// <returns>是否在容差内。</returns>
    inline bool Near(double a, double b, double tol)
    {
        const double diff = std::fabs(a - b);
        const double mag  = std::fmax(1.0, std::fmax(std::fabs(a), std::fabs(b)));
        return diff <= tol * mag;
    }

    /// <summary>
    /// 浮点近似比较断言,失败时打印实际值、期望值与差值。
    /// </summary>
    /// <param name="a">实际值。</param>
    /// <param name="b">期望值。</param>
    /// <param name="tol">容差。</param>
    /// <param name="label">用例名。</param>
    inline void CheckNear(double a, double b, double tol, const char* label)
    {
        if (Near(a, b, tol))
        {
            ++PassCount();
            std::printf("[PASS] %s\n", label);
            return;
        }

        char detail[256];
        std::snprintf(detail, sizeof(detail), "actual=%.17g expected=%.17g diff=%.3g tol=%.3g", a, b,
                      std::fabs(a - b), tol);
        Report(false, label, detail);
    }
} // namespace unit

#define CHECK(cond, label)                                  \
    do                                                     \
    {                                                      \
        const bool ok_ = static_cast<bool>(cond);          \
        unit::Report(ok_, label, ok_ ? nullptr : #cond);   \
    } while (0)

#define CHECK_NEAR(a, b, tol, label) unit::CheckNear((a), (b), (tol), label)

#define CHECK_XFAIL(cond, label, issue) unit::KnownIssue(static_cast<bool>(cond), label, issue)

#define CHECK_THROW(expr, ex_type, label)                                     \
    do                                                                        \
    {                                                                         \
        bool thrown_ = false;                                                 \
        try                                                                   \
        {                                                                     \
            (void)(expr);                                                     \
        }                                                                     \
        catch (const ex_type&)                                                \
        {                                                                     \
            thrown_ = true;                                                   \
        }                                                                     \
        catch (...)                                                           \
        {                                                                     \
        }                                                                     \
        unit::Report(thrown_, label, thrown_ ? nullptr : "未抛出期望异常");   \
    } while (0)
