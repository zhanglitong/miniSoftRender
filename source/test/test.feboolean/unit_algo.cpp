#include "FEParallel.h"

#include "FEHashTable.h"
#include "FEQuickHull.h"
#include "FESparseIndices.h"
#include "FESVDSet.h"

#include "FECommon.h"
#include "FETArray.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

#include "unit_test.hpp"

namespace
{
    /// <summary>
    /// 校验 FEHashTable 的插入、查找、重复键与容量上限行为。
    /// </summary>
    void TestHashTableBasics()
    {
        FE::FEHashTable<int> table(1024);
        FE::FEHashTableD<int> dict = table.D();

        CHECK(table.size() == 1024, "FEHashTable 容量向上取整为 2 的幂");
        CHECK(table.entries() == 0, "FEHashTable 初始条目为 0");

        const int count = 400;
        for (int i = 0; i < count; ++i)
            dict.insert(static_cast<unsigned long long>(i + 1), i * 3);
        CHECK(table.entries() == count, "FEHashTable 插入条目数正确");

        bool ok = true;
        for (int i = 0; i < count; ++i)
            ok = ok && dict[static_cast<unsigned long long>(i + 1)] == i * 3;
        CHECK(ok, "FEHashTable 逐键查找结果正确");

        dict.insert(1, 999);
        CHECK(dict[1] == 0, "FEHashTable 重复插入保留首个值");
        CHECK(table.entries() == count, "FEHashTable 重复插入不增加条目");

        int liveSlots = 0;
        bool slotMatches = true;
        for (int slot = 0; slot < table.size(); ++slot)
        {
            if (dict.keyAt(slot) == FE::FEHashTable<int>::open())
                continue;
            ++liveSlots;
            const int key = static_cast<int>(dict.keyAt(slot));
            slotMatches   = slotMatches && dict.at(slot) == (key - 1) * 3;
        }
        CHECK(liveSlots == count, "FEHashTable keyAt/at 遍历槽位一致");
        CHECK(slotMatches, "FEHashTable 槽位值与键对应");
    }

    /// <summary>
    /// 校验 FEHashTable 的拷贝语义以及接近半满后仍可查询。
    /// </summary>
    void TestHashTableCopyAndFull()
    {
        FE::FEHashTable<int> table(1024);
        {
            FE::FEHashTableD<int> dict = table.D();
            for (int i = 0; i < 300; ++i)
                dict.insert(static_cast<unsigned long long>(i + 1), i);
        }

        FE::FEHashTable<int> copied(table);
        CHECK(copied.entries() == 300, "FEHashTable 拷贝构造复制条目数");
        FE::FEHashTableD<int> copiedDict = copied.D();
        CHECK(copiedDict[100] == 99, "FEHashTable 拷贝构造后仍可查询");

        FE::FEHashTable<int> assigned(16);
        assigned = table;
        CHECK(assigned.entries() == 300, "FEHashTable 拷贝赋值复制条目数");
        CHECK(assigned.D()[250] == 249, "FEHashTable 拷贝赋值后仍可查询");

        FE::FEHashTable<int> limited(1024);
        {
            FE::FEHashTableD<int> dict = limited.D();
            for (int i = 0; i < 600; ++i)
                dict.insert(static_cast<unsigned long long>(i + 1), i);
        }
        CHECK(limited.full(), "FEHashTable 半满后 full() 为真");
        CHECK(limited.entries() == 513, "FEHashTable 达到半满上限后停止插入");

        bool ok = true;
        FE::FEHashTableD<int> limitedDict = limited.D();
        for (int i = 0; i < 513; ++i)
            ok = ok && limitedDict[static_cast<unsigned long long>(i + 1)] == i;
        CHECK(ok, "FEHashTable 达到上限后已有键仍可查询");
    }

    /// <summary>
    /// 校验 FESparseIndices 的存取、编码与排序去重。
    /// </summary>
    void TestSparseIndices()
    {
        FE::FESparseIndices indices(3);
        indices.set(0, 5, 6);
        indices.set(1, -2, 7);
        indices.set(2, 1, -3);
        CHECK(indices.size() == 3, "FESparseIndices(size) 尺寸正确");
        CHECK(indices.get(0, false) == 5 && indices.get(0, true) == 6, "FESparseIndices get(p/q) 正确");
        CHECK(indices.getPQ(1) == FE::FESparseIndices::EncodePQ(-2, 7),
              "FESparseIndices getPQ 与 EncodePQ 一致");
        CHECK(indices.asVec64().size() == 3, "FESparseIndices asVec64 尺寸正确");
        CHECK(indices.asVec32().size() == 6, "FESparseIndices asVec32 尺寸正确");

        FE::FESparseIndices built;
        built.add(7, 1);
        built.add(2, 9);
        built.add(4, 5);
        CHECK(built.size() == 3, "FESparseIndices add 之后尺寸正确");
        CHECK(built.get(0, false) == 7 && built.get(0, true) == 1, "FESparseIndices add 写入正确");

        built.sort();
        CHECK(built.getPQ(0) == FE::FESparseIndices::EncodePQ(2, 9), "FESparseIndices sort 最小项");
        CHECK(built.getPQ(2) == FE::FESparseIndices::EncodePQ(7, 1), "FESparseIndices sort 最大项");

        FE::FESparseIndices duplicated;
        duplicated.add(1, 2);
        duplicated.add(1, 2);
        duplicated.add(0, 5);
        duplicated.uniques();
        CHECK(duplicated.size() == 2, "FESparseIndices uniques 去重数量正确");
        CHECK(duplicated.getPQ(0) == FE::FESparseIndices::EncodePQ(0, 5),
              "FESparseIndices uniques 首项正确");
        CHECK(duplicated.getPQ(1) == FE::FESparseIndices::EncodePQ(1, 2),
              "FESparseIndices uniques 次项正确");

        FE::FETArray<int> qValues = duplicated.copy(true);
        FE::FETArray<int> pValues = duplicated.copy(false);
        CHECK(qValues.size() == 2 && qValues[0] == 5 && qValues[1] == 2, "FESparseIndices copy(q) 正确");
        CHECK(pValues.size() == 2 && pValues[0] == 0 && pValues[1] == 1, "FESparseIndices copy(p) 正确");
    }

    /// <summary>
    /// 校验 FESparseIndices 的 fromIndices / removeZeros / KeepFinite。
    /// </summary>
    void TestSparseIndicesFiltering()
    {
        FE::FESparseIndices first;
        first.add(0, 1);
        FE::FESparseIndices second;
        second.add(2, 3);
        second.add(4, 5);
        const std::vector<FE::FESparseIndices> parts = {first, second};

        FE::FESparseIndices merged;
        merged.fromIndices(parts);
        CHECK(merged.size() == 3, "FESparseIndices fromIndices 拼接尺寸正确");
        CHECK(merged.getPQ(0) == FE::FESparseIndices::EncodePQ(0, 1), "fromIndices 第一段正确");
        CHECK(merged.getPQ(2) == FE::FESparseIndices::EncodePQ(4, 5), "fromIndices 第二段正确");

        FE::FESparseIndices removable(3);
        removable.set(0, 0, 0);
        removable.set(1, 1, 1);
        removable.set(2, 2, 2);
        FE::FETArray<int> values(3, 0);
        values[0] = 0;
        values[1] = 5;
        values[2] = 7;

        const std::size_t kept = removable.removeZeros(values);
        CHECK(kept == 2, "FESparseIndices removeZeros 返回保留数");
        CHECK(removable.size() == 2 && values.size() == 2, "removeZeros 同步收缩索引与值");
        CHECK(values[0] == 5 && values[1] == 7, "removeZeros 保留非零值顺序");
        CHECK(removable.get(0, false) == 1 && removable.get(1, false) == 2,
              "removeZeros 保留对应索引");

        const double nan = std::numeric_limits<double>::quiet_NaN();
        FE::FESparseIndices finite(2);
        finite.set(0, 0, 0);
        finite.set(1, 1, 1);
        FE::FETArray<FE::vec3> positions(2);
        positions[0] = FE::vec3(1.0, 2.0, 3.0);
        positions[1] = FE::vec3(nan, 0.0, 0.0);
        FE::FETArray<int> extra(2, 0);
        extra[0] = 11;
        extra[1] = 22;

        const std::size_t finiteKept = finite.KeepFinite(positions, extra);
        CHECK(finiteKept == 1, "FESparseIndices KeepFinite 返回保留数");
        CHECK(positions.size() == 1 && extra.size() == 1 && finite.size() == 1,
              "KeepFinite 同步收缩三个数组");
        CHECK(extra[0] == 11 && positions[0].x == 1.0, "KeepFinite 保留有限项");
    }

    /// <summary>
    /// 由 quickhull 生成的面片(每三个半翼为一三角形)计算凸包体积。
    /// </summary>
    /// <param name="halfedges">凸包半翼数组。</param>
    /// <param name="verts">凸包顶点数组。</param>
    /// <returns>凸包体积绝对值。</returns>
    double HullVolume(const FE::FETArray<FE::Halfedge>& halfedges,
                      const FE::FETArray<FE::vec3>&     verts)
    {
        double volume = 0.0;
        for (std::size_t i = 0; i + 2 < halfedges.size(); i += 3)
        {
            const FE::vec3 a = verts[halfedges[i]._startVert];
            const FE::vec3 b = verts[halfedges[i + 1]._startVert];
            const FE::vec3 c = verts[halfedges[i + 2]._startVert];
            volume += glm::dot(a, glm::cross(b, c)) / 6.0;
        }
        return std::fabs(volume);
    }

    /// <summary>
    /// 校验凸包所有平面都位于给定点云的外侧(允许容差)。
    /// </summary>
    /// <param name="halfedges">凸包半翼数组。</param>
    /// <param name="verts">凸包顶点数组。</param>
    /// <param name="points">待检查点云。</param>
    /// <param name="tol">平面距离容差。</param>
    /// <returns>所有点是否都在凸包内或边界上。</returns>
    bool HullContainsAll(const FE::FETArray<FE::Halfedge>& halfedges,
                         const FE::FETArray<FE::vec3>&     verts,
                         const std::vector<FE::vec3>&          points, double tol)
    {
        bool ok = true;
        for (std::size_t i = 0; i + 2 < halfedges.size(); i += 3)
        {
            const FE::vec3 a = verts[halfedges[i]._startVert];
            const FE::vec3 b = verts[halfedges[i + 1]._startVert];
            const FE::vec3 c = verts[halfedges[i + 2]._startVert];
            const FE::vec3 normal = glm::normalize(glm::cross(b - a, c - a));
            const double         offset = glm::dot(normal, a);
            for (const FE::vec3& p : points)
                ok = ok && glm::dot(normal, p) <= offset + tol;
        }
        return ok;
    }

    /// <summary>
    /// 校验立方体角点与球面采样点的 quickhull 结果。
    /// </summary>
    void TestQuickHull()
    {
        std::vector<FE::vec3> cubePoints;
        for (int sx = 0; sx < 2; ++sx)
        {
            for (int sy = 0; sy < 2; ++sy)
            {
                for (int sz = 0; sz < 2; ++sz)
                    cubePoints.push_back(FE::vec3(sx ? 0.5 : -0.5, sy ? 0.5 : -0.5, sz ? 0.5 : -0.5));
            }
        }

        FE::FETArray<FE::vec3> cubeInput(cubePoints.size());
        for (std::size_t i = 0; i < cubePoints.size(); ++i)
            cubeInput[i] = cubePoints[i];

        FE::FEQuickHull hullBuilder(cubeInput);
        const auto          cubeHull = hullBuilder.buildMesh();
        CHECK(cubeHull.second.size() == 8, "quickhull 立方体顶点数为 8");
        CHECK(cubeHull.first.size() == 36, "quickhull 立方体三角形数为 12");
        CHECK_NEAR(HullVolume(cubeHull.first, cubeHull.second), 1.0, 1e-12,
                   "quickhull 立方体体积为 1");
        CHECK(HullContainsAll(cubeHull.first, cubeHull.second, cubePoints, 1e-9),
              "quickhull 立方体所有输入点在凸包内侧");

        const int    count  = 64;
        const double golden = FE::kPi * (3.0 - std::sqrt(5.0));
        std::vector<FE::vec3> spherePoints;
        FE::FETArray<FE::vec3> sphereInput(count);
        for (int i = 0; i < count; ++i)
        {
            const double z   = 1.0 - 2.0 * (i + 0.5) / count;
            const double rad = std::sqrt(std::max(0.0, 1.0 - z * z));
            const double phi = i * golden;
            sphereInput[i]   = FE::vec3(rad * std::cos(phi), rad * std::sin(phi), z);
            spherePoints.push_back(sphereInput[i]);
        }

        FE::FEQuickHull sphereBuilder(sphereInput);
        const auto          sphereHull = sphereBuilder.buildMesh();
        CHECK(!sphereHull.second.empty() && !sphereHull.first.empty(),
              "quickhull 球面采样非空");
        CHECK(HullContainsAll(sphereHull.first, sphereHull.second, spherePoints, 1e-5),
              "quickhull 球面采样点全部满足 dot(n,p) <= d + tol");
        CHECK(HullVolume(sphereHull.first, sphereHull.second) > 3.0,
              "quickhull 球面凸包体积在合理范围");
    }

    /// <summary>
    /// 校验 3x3 SVD 的 U*S*V^T 重建。
    /// </summary>
    void TestSvdReconstruction()
    {
        const FE::mat3d identity(1.0);
        const FE::mat3d diagonal(FE::vec3(2.0, 0.0, 0.0), FE::vec3(0.0, 3.0, 0.0),
                                      FE::vec3(0.0, 0.0, 5.0));
        const FE::mat3d general(FE::vec3(1.0, 2.0, 3.0), FE::vec3(4.0, 5.0, 6.0),
                                     FE::vec3(7.0, 8.0, 10.0));

        const FE::mat3d matrices[3] = {identity, diagonal, general};
        const char*          labels[3]   = {"identity", "diagonal", "general"};
        for (int m = 0; m < 3; ++m)
        {
            const FE::FESVDSet svd = FE::SVD(matrices[m]);
            const FE::mat3d   rebuilt = svd.U * svd.S * glm::transpose(svd.V);
            bool                   ok      = true;
            for (int c = 0; c < 3; ++c)
            {
                for (int r = 0; r < 3; ++r)
                    ok = ok && unit::Near(rebuilt[c][r], matrices[m][c][r], 1e-8);
            }
            CHECK(ok, m == 0 ? "SVD 重建 identity 矩阵"
                             : (m == 1 ? "SVD 重建 diagonal 矩阵" : "SVD 重建 general 矩阵"));

            bool diagonalS = true;
            for (int c = 0; c < 3; ++c)
            {
                for (int r = 0; r < 3; ++r)
                {
                    if (c != r)
                        diagonalS = diagonalS && unit::Near(svd.S[c][r], 0.0, 1e-8);
                }
            }
            CHECK(diagonalS, "SVD 奇异值矩阵为对角阵");
            CHECK_NEAR(FE::SpectralNorm(matrices[m]), svd.S[0][0], 1e-12,
                       "SpectralNorm 等于最大奇异值");
        }

        CHECK_NEAR(FE::SpectralNorm(general), 17.4125, 1e-3, "SpectralNorm general 数值合理");
    }
} // namespace

/// <summary>
/// 执行算法模块(hashtable/sparse/quickhull/svd)全部单元测试。
/// </summary>
void run_algo_tests()
{
    TestHashTableBasics();
    TestHashTableCopyAndFull();
    TestSparseIndices();
    TestSparseIndicesFiltering();
    TestQuickHull();
    TestSvdReconstruction();

    unit::Skip("sor.h Solve", "当前移植版 sor.h 不包含 Solve/稀疏矩阵接口");
}
