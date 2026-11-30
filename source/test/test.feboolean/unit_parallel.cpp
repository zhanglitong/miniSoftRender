#include "parallel.h"

#include "manifold/vec.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <numeric>
#include <vector>

#include "unit_test.hpp"

namespace
{
    constexpr std::size_t kSeqSize = 1000;
    constexpr std::size_t kParSize = 20000;

    /// <summary>
    /// 固定种子的线性同余伪随机数发生器(禁止 rand/time)。
    /// </summary>
    class Lcg
    {
    public:
        /// <summary>
        /// 以给定种子初始化发生器。
        /// </summary>
        /// <param name="seed">初始种子。</param>
        explicit Lcg(std::uint64_t seed)
            : _state(seed)
        {
        }

        /// <summary>
        /// 生成下一个 32 位无符号随机数。
        /// </summary>
        /// <returns>随机数。</returns>
        std::uint32_t Next()
        {
            _state = _state * 6364136223846793005ull + 1442695040888963407ull;
            return static_cast<std::uint32_t>(_state >> 33);
        }

        /// <summary>
        /// 生成 [lo, hi] 闭区间内的随机整数。
        /// </summary>
        /// <param name="lo">下界。</param>
        /// <param name="hi">上界。</param>
        /// <returns>随机整数。</returns>
        int NextInt(int lo, int hi)
        {
            const std::uint32_t span = static_cast<std::uint32_t>(hi - lo + 1);
            return lo + static_cast<int>(Next() % span);
        }

    private:
        std::uint64_t _state;
    };

    /// <summary>
    /// 用固定种子生成整数数组。
    /// </summary>
    /// <param name="size">元素个数。</param>
    /// <param name="seed">随机种子。</param>
    /// <param name="lo">最小值。</param>
    /// <param name="hi">最大值。</param>
    /// <returns>生成的数组。</returns>
    manifold::TArray<int> MakeData(std::size_t size, std::uint64_t seed, int lo, int hi)
    {
        Lcg                   lcg(seed);
        manifold::TArray<int> data(size);
        for (std::size_t i = 0; i < size; ++i)
            data[i] = lcg.NextInt(lo, hi);
        return data;
    }

    /// <summary>
    /// 校验 autoPolicy 的阈值行为。
    /// </summary>
    void TestAutoPolicy()
    {
        CHECK(manifold::autoPolicy(std::size_t(0)) == manifold::ExecutionPolicy::Seq,
              "autoPolicy(0) 为 Seq");
        CHECK(manifold::autoPolicy(manifold::kSeqThreshold) == manifold::ExecutionPolicy::Seq,
              "autoPolicy(阈值) 为 Seq");
        CHECK(manifold::autoPolicy(manifold::kSeqThreshold + 1) == manifold::ExecutionPolicy::Par,
              "autoPolicy(阈值+1) 为 Par");
        CHECK(manifold::autoPolicy(std::size_t(10), std::size_t(10)) == manifold::ExecutionPolicy::Seq,
              "autoPolicy(size,threshold) 边界为 Seq");
        CHECK(manifold::autoPolicy(std::size_t(11), std::size_t(10)) == manifold::ExecutionPolicy::Par,
              "autoPolicy(size,threshold) 越界为 Par");

        manifold::TArray<int> data(kSeqSize, 0);
        CHECK(manifold::autoPolicy(data.begin(), data.end()) == manifold::ExecutionPolicy::Seq,
              "autoPolicy(迭代器) 小规模为 Seq");
        CHECK(manifold::autoPolicy(data.begin(), data.end(), std::size_t(10)) == manifold::ExecutionPolicy::Par,
              "autoPolicy(迭代器) 小阈值为 Par");
    }

    /// <summary>
    /// 校验 CountingItr 的算术与比较。
    /// </summary>
    void TestCountingItr()
    {
        manifold::CountingItr<std::size_t> counter = manifold::countAt(5);
        CHECK(*counter == 5, "CountingItr 解引用");
        CHECK(counter[3] == 8, "CountingItr operator[]");

        ++counter;
        CHECK(*counter == 6, "CountingItr 前置自增");
        const manifold::CountingItr<std::size_t> before = counter++;
        CHECK(*before == 6 && *counter == 7, "CountingItr 后置自增");

        --counter;
        CHECK(*counter == 6, "CountingItr 前置自减");
        const manifold::CountingItr<std::size_t> after = counter--;
        CHECK(*after == 6 && *counter == 5, "CountingItr 后置自减");

        const manifold::CountingItr<std::size_t> plus  = counter + 4;
        const manifold::CountingItr<std::size_t> minus = plus - 3;
        CHECK(*plus == 9, "CountingItr 加偏移");
        CHECK(*minus == 6, "CountingItr 减偏移");
        CHECK(plus - counter == 4, "CountingItr 迭代器差值");
        CHECK(counter < plus, "CountingItr 小于比较");
        CHECK(counter != plus, "CountingItr 不等比较");
        CHECK(!(counter == plus), "CountingItr 相等比较");
    }

    /// <summary>
    /// 校验 TransformItr 的算术与解引用。
    /// </summary>
    void TestTransformItr()
    {
        manifold::TArray<int> base(5);
        for (int i = 0; i < 5; ++i)
            base[i] = i + 1;

        manifold::TransformItr transform(base.begin(), [](int value)
                                        { return value * 2; });
        CHECK(*transform == 2, "TransformItr 解引用应用变换");
        CHECK(transform[2] == 6, "TransformItr operator[]");

        const manifold::TransformItr advanced = transform + 3;
        CHECK(*advanced == 8, "TransformItr 加偏移");
        CHECK(advanced - transform == 3, "TransformItr 迭代器差值");

        ++transform;
        CHECK(*transform == 4, "TransformItr 前置自增");
        transform += 2;
        CHECK(*transform == 8, "TransformItr 加赋值");
        transform -= 3;
        CHECK(*transform == 2, "TransformItr 减赋值");
    }

    /// <summary>
    /// 校验 for_each / for_each_n 的遍历结果。
    /// </summary>
    void TestForEach()
    {
        manifold::TArray<int> data = MakeData(kSeqSize, 11, -50, 50);
        manifold::TArray<int> expect(data.size(), 0);
        for (std::size_t i = 0; i < data.size(); ++i)
            expect[i] = data[i] + 1;

        manifold::TArray<int> filled = data;
        manifold::for_each(manifold::ExecutionPolicy::Seq, filled.begin(), filled.end(),
                           [](int& value)
                           { value += 1; });
        CHECK(std::equal(filled.begin(), filled.end(), expect.begin()), "for_each 逐元素处理正确");

        manifold::TArray<int> indexed(data.size(), 0);
        manifold::for_each(manifold::ExecutionPolicy::Seq, manifold::countAt(std::size_t(0)),
                           manifold::countAt(data.size()), [&indexed, &data](std::size_t i)
                           { indexed[i] = data[i] + 1; });
        CHECK(std::equal(indexed.begin(), indexed.end(), expect.begin()),
              "for_each + CountingItr 按下标处理正确");

        manifold::TArray<int> counted(data.size(), 0);
        manifold::for_each_n(manifold::ExecutionPolicy::Par, manifold::countAt(std::size_t(0)), data.size(),
                             [&counted](std::size_t i)
                             { counted[i] = static_cast<int>(i); });
        bool ok = true;
        for (std::size_t i = 0; i < counted.size(); ++i)
            ok = ok && counted[i] == static_cast<int>(i);
        CHECK(ok, "for_each_n + CountingItr 写入索引正确");
    }

    /// <summary>
    /// 校验 reduce 与 std::accumulate 一致(Seq / Par 各一次)。
    /// </summary>
    void TestReduce()
    {
        manifold::TArray<int> data = MakeData(kParSize, 23, -100, 100);
        const long long       expect =
            std::accumulate(data.begin(), data.end(), 0LL, [](long long acc, int value)
                            { return acc + value; });

        const long long seq = manifold::reduce(manifold::ExecutionPolicy::Seq, data.begin(), data.end(),
                                              0LL, std::plus<long long>());
        const long long par = manifold::reduce(manifold::ExecutionPolicy::Par, data.begin(), data.end(),
                                               0LL, std::plus<long long>());
        CHECK(seq == expect, "reduce(Seq) 与 std::accumulate 一致");
        CHECK(par == expect, "reduce(Par) 与 std::accumulate 一致");

        const long long autoResult = manifold::reduce(data.begin(), data.end(), 0LL,
                                                      std::plus<long long>());
        CHECK(autoResult == expect, "reduce(自动策略) 与 std::accumulate 一致");
    }

    /// <summary>
    /// 校验 inclusive_scan / exclusive_scan 的前缀和。
    /// </summary>
    void TestScan()
    {
        manifold::TArray<int> data = MakeData(kSeqSize, 37, 0, 20);

        manifold::TArray<int> inclusive(data.size(), 0);
        manifold::inclusive_scan(manifold::ExecutionPolicy::Seq, data.begin(), data.end(),
                                 inclusive.begin());
        manifold::TArray<int> expectedInclusive(data.size(), 0);
        std::inclusive_scan(data.begin(), data.end(), expectedInclusive.begin());
        CHECK(std::equal(inclusive.begin(), inclusive.end(), expectedInclusive.begin()),
              "inclusive_scan(Seq) 与 std::inclusive_scan 一致");

        manifold::TArray<int> inclusivePar(data.size(), 0);
        manifold::inclusive_scan(manifold::ExecutionPolicy::Par, data.begin(), data.end(),
                                 inclusivePar.begin());
        CHECK(std::equal(inclusivePar.begin(), inclusivePar.end(), expectedInclusive.begin()),
              "inclusive_scan(Par) 与 std::inclusive_scan 一致");

        manifold::TArray<int> exclusive(data.size(), 0);
        manifold::exclusive_scan(manifold::ExecutionPolicy::Seq, data.begin(), data.end(),
                                 exclusive.begin(), 0, std::plus<int>(), 0);
        int running = 0;
        bool ok     = true;
        for (std::size_t i = 0; i < data.size(); ++i)
        {
            ok = ok && exclusive[i] == running;
            running += data[i];
        }
        CHECK(ok, "exclusive_scan 与手算前缀和一致");
    }

    /// <summary>
    /// 校验 transform 与 std::transform 一致。
    /// </summary>
    void TestTransform()
    {
        manifold::TArray<int> data = MakeData(kParSize, 41, -30, 30);
        manifold::TArray<int> out(data.size(), 0);
        manifold::transform(manifold::ExecutionPolicy::Par, data.begin(), data.end(), out.begin(),
                            [](int value)
                            { return value * 3 - 1; });

        manifold::TArray<int> expect(data.size(), 0);
        std::transform(data.begin(), data.end(), expect.begin(), [](int value)
                       { return value * 3 - 1; });
        CHECK(std::equal(out.begin(), out.end(), expect.begin()), "transform(Par) 结果正确");
    }

    /// <summary>
    /// 校验 copy / copy_n / fill 的范围语义。
    /// </summary>
    void TestCopyAndFill()
    {
        manifold::TArray<int> data = MakeData(kSeqSize, 53, -10, 10);

        manifold::TArray<int> copied(data.size(), 0);
        manifold::copy(manifold::ExecutionPolicy::Seq, data.begin(), data.end(), copied.begin());
        CHECK(std::equal(copied.begin(), copied.end(), data.begin()), "copy 结果正确");

        manifold::TArray<int> partial(data.size(), -1);
        manifold::copy_n(manifold::ExecutionPolicy::Seq, data.begin(), std::size_t(10), partial.begin());
        CHECK(std::equal(partial.begin(), partial.begin() + 10, data.begin()), "copy_n 前缀正确");
        CHECK(partial[10] == -1, "copy_n 不越界写入");

        manifold::TArray<int> filled(data.size(), 0);
        manifold::fill(manifold::ExecutionPolicy::Par, filled.begin(), filled.end(), 7);
        CHECK(std::all_of(filled.begin(), filled.end(), [](int value)
                          { return value == 7; }),
              "fill(Par) 全部写入正确");
    }

    /// <summary>
    /// 校验 count_if / all_of / copy_if。
    /// </summary>
    void TestPredicates()
    {
        manifold::TArray<int> data = MakeData(kSeqSize, 67, -20, 20);

        const std::size_t expectCount = static_cast<std::size_t>(
            std::count_if(data.begin(), data.end(), [](int value)
                          { return value % 2 == 0; }));
        CHECK(manifold::count_if(manifold::ExecutionPolicy::Seq, data.begin(), data.end(),
                                 [](int value)
                                 { return value % 2 == 0; }) == expectCount,
              "count_if 与 std::count_if 一致");

        CHECK(manifold::all_of(manifold::ExecutionPolicy::Seq, data.begin(), data.end(),
                               [](int value)
                               { return value > -21; }) ==
                  std::all_of(data.begin(), data.end(), [](int value)
                              { return value > -21; }),
              "all_of 与 std::all_of 一致");

        std::vector<int> expectCopy;
        std::copy_if(data.begin(), data.end(), std::back_inserter(expectCopy), [](int value)
                     { return value > 5; });

        manifold::TArray<int> out(data.size(), 0);
        const int* outEnd =
            manifold::copy_if(manifold::ExecutionPolicy::Seq, data.begin(), data.end(), out.begin(),
                              [](int value)
                              { return value > 5; });
        CHECK(static_cast<std::size_t>(outEnd - out.begin()) == expectCopy.size(),
              "copy_if 返回写入末尾正确");
        CHECK(std::equal(expectCopy.begin(), expectCopy.end(), out.begin()), "copy_if 结果稳定");
    }

    /// <summary>
    /// 校验 remove_if / remove / unique 的稳定删除语义。
    /// </summary>
    void TestRemoveAndUnique()
    {
        manifold::TArray<int> data = MakeData(kSeqSize, 71, 0, 30);
        const auto            isOdd = [](int value)
        { return value % 2 != 0; };

        std::vector<int> expectRemoveIf(data.begin(), data.end());
        expectRemoveIf.erase(std::remove_if(expectRemoveIf.begin(), expectRemoveIf.end(), isOdd),
                             expectRemoveIf.end());

        manifold::TArray<int> removed = data;
        const int* newEnd = manifold::remove_if(manifold::ExecutionPolicy::Seq, removed.begin(),
                                               removed.end(), isOdd);
        CHECK(static_cast<std::size_t>(newEnd - removed.begin()) == expectRemoveIf.size(),
              "remove_if 返回长度正确");
        CHECK(std::equal(expectRemoveIf.begin(), expectRemoveIf.end(), removed.begin()),
              "remove_if 保持稳定顺序");

        manifold::TArray<int> removedValue = data;
        std::vector<int>      expectRemove(data.begin(), data.end());
        expectRemove.erase(std::remove(expectRemove.begin(), expectRemove.end(), 7), expectRemove.end());
        const int* valueEnd = manifold::remove(manifold::ExecutionPolicy::Seq, removedValue.begin(),
                                              removedValue.end(), 7);
        CHECK(static_cast<std::size_t>(valueEnd - removedValue.begin()) == expectRemove.size(),
              "remove 返回长度正确");
        CHECK(std::equal(expectRemove.begin(), expectRemove.end(), removedValue.begin()),
              "remove 保持稳定顺序");

        manifold::TArray<int> dup(9);
        const int             dupValues[9] = {1, 1, 2, 3, 3, 3, 4, 4, 5};
        for (int i = 0; i < 9; ++i)
            dup[i] = dupValues[i];
        const int* uniqueEnd = manifold::unique(manifold::ExecutionPolicy::Seq, dup.begin(), dup.end());
        CHECK(uniqueEnd - dup.begin() == 5, "unique 返回去重后长度");
        CHECK(dup[0] == 1 && dup[1] == 2 && dup[2] == 3 && dup[3] == 4 && dup[4] == 5,
              "unique 保留每组首个元素");
    }

    /// <summary>
    /// 校验 stable_sort 的升序与自定义比较。
    /// </summary>
    void TestStableSort()
    {
        manifold::TArray<int> data = MakeData(kSeqSize, 83, -1000, 1000);
        manifold::stable_sort(manifold::ExecutionPolicy::Seq, data.begin(), data.end());
        CHECK(std::is_sorted(data.begin(), data.end()), "stable_sort 默认升序");

        manifold::TArray<int> descending = MakeData(kSeqSize, 89, -1000, 1000);
        manifold::stable_sort(descending.begin(), descending.end(), std::greater<int>());
        CHECK(std::is_sorted(descending.begin(), descending.end(), std::greater<int>()),
              "stable_sort 自定义降序");

        struct Pair
        {
            int key;
            int value;
        };
        manifold::TArray<Pair> pairs(6);
        const int              keys[6]   = {2, 1, 2, 1, 2, 1};
        const int              values[6] = {0, 1, 2, 3, 4, 5};
        for (int i = 0; i < 6; ++i)
        {
            pairs[i].key   = keys[i];
            pairs[i].value = values[i];
        }
        manifold::stable_sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b)
                              { return a.key < b.key; });
        CHECK(pairs[0].value == 1 && pairs[1].value == 3 && pairs[2].value == 5 &&
                  pairs[3].value == 0 && pairs[4].value == 2 && pairs[5].value == 4,
              "stable_sort 保持相同 key 的相对顺序");
    }

    /// <summary>
    /// 校验 scatter / gather 的映射语义。
    /// </summary>
    void TestScatterGather()
    {
        const std::size_t n = 256;

        Lcg                   lcg(97);
        manifold::TArray<int> source(n, 0);
        for (std::size_t i = 0; i < n; ++i)
            source[i] = static_cast<int>(i * 3 + 1);

        manifold::TArray<int> map(n, 0);
        for (std::size_t i = 0; i < n; ++i)
            map[i] = static_cast<int>(i);
        for (std::size_t i = n; i-- > 1;)
        {
            const std::size_t j = static_cast<std::size_t>(lcg.Next() % static_cast<std::uint32_t>(i + 1));
            std::swap(map[i], map[j]);
        }

        manifold::TArray<int> scattered(n, -1);
        manifold::scatter(manifold::ExecutionPolicy::Seq, source.begin(), source.end(), map.begin(),
                          scattered.begin());
        bool ok = true;
        for (std::size_t i = 0; i < n; ++i)
            ok = ok && scattered[static_cast<std::size_t>(map[i])] == source[i];
        CHECK(ok, "scatter 按 map 写入正确");

        manifold::TArray<int> gathered(n, -1);
        manifold::gather(manifold::ExecutionPolicy::Seq, map.begin(), map.end(), source.begin(),
                         gathered.begin());
        ok = true;
        for (std::size_t i = 0; i < n; ++i)
            ok = ok && gathered[i] == source[static_cast<std::size_t>(map[i])];
        CHECK(ok, "gather 按 map 读取正确");
    }

    /// <summary>
    /// 校验 sequence 写入 0..n-1。
    /// </summary>
    void TestSequence()
    {
        manifold::TArray<int> data(kSeqSize, -1);
        manifold::sequence(manifold::ExecutionPolicy::Seq, data.begin(), data.end());
        bool ok = true;
        for (std::size_t i = 0; i < data.size(); ++i)
            ok = ok && data[i] == static_cast<int>(i);
        CHECK(ok, "sequence 写入递增索引");

        manifold::TArray<int> dataAuto(kSeqSize, -1);
        manifold::sequence(dataAuto.begin(), dataAuto.end());
        CHECK(dataAuto[123] == 123, "sequence(自动策略) 正确");
    }
} // namespace

/// <summary>
/// 执行并行算法(parallel.h)全部单元测试。
/// </summary>
void run_parallel_tests()
{
    TestAutoPolicy();
    TestCountingItr();
    TestTransformItr();
    TestForEach();
    TestReduce();
    TestScan();
    TestTransform();
    TestCopyAndFill();
    TestPredicates();
    TestRemoveAndUnique();
    TestStableSort();
    TestScatterGather();
    TestSequence();
}
