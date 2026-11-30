#include "unit_test.hpp"

#include <cstdio>

/// <summary>
/// 数学胶水层单元测试(common.h,glm 替换核心)。
/// </summary>
void run_math_tests();

/// <summary>
/// 私有容器单元测试(TArray / TArrayView)。
/// </summary>
void run_container_tests();

/// <summary>
/// 并行算法单元测试(parallel.h)。
/// </summary>
void run_parallel_tests();

/// <summary>
/// 算法模块单元测试(hashtable/sparse/quickhull/svd 等)。
/// </summary>
void run_algo_tests();

/// <summary>
/// 公开接口不变量单元测试(manifold/manifold.h)。
/// </summary>
void run_public_tests();

/// <summary>
/// 依次执行全部单元测试并打印汇总。
/// </summary>
/// <returns>存在失败时返回 1,否则返回 0。</returns>
int main()
{
    run_math_tests();
    run_container_tests();
    run_parallel_tests();
    run_algo_tests();
    run_public_tests();

    const int pass  = unit::PassCount();
    const int fail  = unit::FailCount();
    const int xfail = unit::XFailCount();
    std::printf("[SUMMARY] pass=%d fail=%d xfail=%d\n", pass, fail, xfail);
    return fail > 0 ? 1 : 0;
}
