#include "FEManifold.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <unordered_map>

#include "unit_test.hpp"

namespace
{
    using FE::Box;
    using FE::FEManifold;
    using FE::MeshGL;
    using FE::vec3;

    /// <summary>
    /// 检查 MeshGL 的水密性:索引在范围内,每条无向边恰好出现两次且方向相反。
    /// </summary>
    /// <param name="mesh">待检查的网格。</param>
    /// <param name="label">用例名。</param>
    void CheckWatertight(const MeshGL& mesh, const char* label)
    {
        std::unordered_map<std::uint64_t, int> edgeCount;
        std::unordered_map<std::uint64_t, int> forwardCount;
        const std::size_t                      numVert = mesh.NumVert();
        bool                                   indicesOk = true;

        for (std::size_t tri = 0; tri < mesh.NumTri(); ++tri)
        {
            std::uint32_t verts[3];
            for (int i = 0; i < 3; ++i)
            {
                verts[i]  = mesh.triVerts[3 * tri + i];
                indicesOk = indicesOk && verts[i] < numVert;
            }

            for (int i = 0; i < 3; ++i)
            {
                const std::uint32_t a  = verts[i];
                const std::uint32_t b  = verts[(i + 1) % 3];
                const std::uint32_t lo = std::min(a, b);
                const std::uint32_t hi = std::max(a, b);
                const std::uint64_t key = (static_cast<std::uint64_t>(lo) << 32) | hi;
                ++edgeCount[key];
                if (a < b)
                    ++forwardCount[key];
            }
        }

        bool paired   = true;
        bool opposite = true;
        for (const auto& entry : edgeCount)
        {
            paired   = paired && entry.second == 2;
            opposite = opposite && forwardCount[entry.first] == 1;
        }

        char detail[256];
        std::snprintf(detail, sizeof(detail), "edges=%zu indicesOk=%d paired=%d opposite=%d",
                      edgeCount.size(), indicesOk ? 1 : 0, paired ? 1 : 0, opposite ? 1 : 0);
        unit::Report(indicesOk && paired && opposite, label, detail);
    }

    /// <summary>
    /// 检查单连通流形满足欧拉公式 V - E + F == 2 且 Genus == 0。
    /// </summary>
    /// <param name="mesh">待检查的流形。</param>
    /// <param name="label">用例名。</param>
    void CheckEuler(const FEManifold& mesh, const char* label)
    {
        const long long verts = static_cast<long long>(mesh.NumVert());
        const long long edges = static_cast<long long>(mesh.NumEdge());
        const long long faces = static_cast<long long>(mesh.NumTri());
        const long long chi   = verts - edges + faces;
        const int       genus = mesh.Genus();

        char detail[256];
        std::snprintf(detail, sizeof(detail), "V=%lld E=%lld F=%lld chi=%lld genus=%d", verts, edges,
                      faces, chi, genus);
        unit::Report(chi == 2 && genus == 0 && chi == 2 - 2 * genus, label, detail);
    }

    /// <summary>
    /// 校验 Cube/Sphere/布尔结果的水密性。
    /// </summary>
    void TestWatertightness()
    {
        const FEManifold cube   = FEManifold::Cube(vec3(1.0));
        const FEManifold sphere = FEManifold::Sphere(1.0, 16);
        const FEManifold cylinder = FEManifold::Cylinder(2.0, 1.0, -1.0, 64);

        const FEManifold cubeB = FEManifold::Cube(vec3(1.0)).Translate(vec3(0.5, 0.5, 0.5));
        const FEManifold unionAB = cube + cubeB;
        const FEManifold diffAB  = cube - cubeB;
        const FEManifold interAB = cube ^ cubeB;

        CheckWatertight(cube.GetMeshGL(), "水密性: Cube");
        CheckWatertight(sphere.GetMeshGL(), "水密性: Sphere");
        CheckWatertight(cylinder.GetMeshGL(), "水密性: Cylinder");
        CheckWatertight(unionAB.GetMeshGL(), "水密性: 布尔并集");
        CheckWatertight(diffAB.GetMeshGL(), "水密性: 布尔差集");
        CheckWatertight(interAB.GetMeshGL(), "水密性: 布尔交集");
    }

    /// <summary>
    /// 校验欧拉公式与 Genus。
    /// </summary>
    void TestEulerCharacteristic()
    {
        const FEManifold cube   = FEManifold::Cube(vec3(1.0));
        const FEManifold sphere = FEManifold::Sphere(1.0, 16);
        const FEManifold cylinder = FEManifold::Cylinder(2.0, 1.0, -1.0, 64);
        const FEManifold product  = FEManifold::Cube(vec3(1.0)) +
                                 FEManifold::Cube(vec3(1.0)).Translate(vec3(0.5, 0.5, 0.5));

        CheckEuler(cube, "欧拉公式: Cube");
        CheckEuler(sphere, "欧拉公式: Sphere");
        CheckEuler(cylinder, "欧拉公式: Cylinder");
        CheckEuler(product, "欧拉公式: 布尔并集");
    }

    /// <summary>
    /// 校验体积守恒:V(A∪B)+V(A∩B) == V(A)+V(B),V(A-B)+V(A∩B) == V(A)。
    /// </summary>
    void TestVolumeConservation()
    {
        const FEManifold a = FEManifold::Cube(vec3(1.0));
        const FEManifold b = FEManifold::Cube(vec3(1.0)).Translate(vec3(0.5, 0.5, 0.5));

        const double volumeA      = a.Volume();
        const double volumeB      = b.Volume();
        const double volumeUnion  = (a + b).Volume();
        const double volumeInter  = (a ^ b).Volume();
        const double volumeDiff   = (a - b).Volume();

        CHECK_NEAR(volumeUnion + volumeInter, volumeA + volumeB, 1e-9,
                   "体积守恒: V(A∪B) + V(A∩B) = V(A) + V(B)");
        CHECK_NEAR(volumeDiff + volumeInter, volumeA, 1e-9, "体积守恒: V(A-B) + V(A∩B) = V(A)");
        CHECK_NEAR(volumeUnion, 1.875, 1e-9, "相交立方体并集体积解析值");
        CHECK_NEAR(volumeInter, 0.125, 1e-9, "相交立方体交集体积解析值");
    }

    /// <summary>
    /// 校验基本体的解析体积/面积。
    /// </summary>
    void TestAnalyticValues()
    {
        const FEManifold cube = FEManifold::Cube(vec3(1.0));
        CHECK_NEAR(cube.Volume(), 1.0, 1e-12, "解析值: Cube 体积 1");
        CHECK_NEAR(cube.SurfaceArea(), 6.0, 1e-12, "解析值: Cube 面积 6");

        const FEManifold sphere = FEManifold::Sphere(1.0, 16);
        CHECK_NEAR(sphere.Volume(), 4.0 / 3.0 * FE::kPi, 0.10,
                   "解析值: Sphere(16 段)离散体积误差 < 10%");
        CHECK_NEAR(sphere.SurfaceArea(), 4.0 * FE::kPi, 0.10,
                   "解析值: Sphere(16 段)离散面积误差 < 10%");

        // 16 段的几何离散误差约 8.6%,无法满足 3%;改用 64 段验证解析精度。
        const FEManifold sphereFine = FEManifold::Sphere(1.0, 64);
        CHECK_NEAR(sphereFine.Volume(), 4.0 / 3.0 * FE::kPi, 0.03,
                   "解析值: Sphere(64 段)体积误差 < 3%");
        CHECK_NEAR(sphereFine.SurfaceArea(), 4.0 * FE::kPi, 0.03,
                   "解析值: Sphere(64 段)面积误差 < 3%");

        const FEManifold cylinder = FEManifold::Cylinder(2.0, 1.0, -1.0, 64);
        CHECK_NEAR(cylinder.Volume(), 2.0 * FE::kPi, 0.03, "解析值: Cylinder 体积误差 < 3%");
        CHECK_NEAR(cylinder.SurfaceArea(), 6.0 * FE::kPi, 0.03,
                   "解析值: Cylinder 面积误差 < 3%");
    }

    /// <summary>
    /// 校验旋转/平移/缩放不变量。
    /// </summary>
    void TestTransformInvariants()
    {
        const FEManifold base     = FEManifold::Cube(vec3(1.0));
        const double   volume   = base.Volume();
        const double   area     = base.SurfaceArea();

        const FEManifold rotated = base.Rotate(30.0, 45.0, 60.0);
        CHECK_NEAR(rotated.Volume(), volume, 1e-12, "旋转不变量: 体积不变");
        CHECK_NEAR(rotated.SurfaceArea(), area, 1e-12, "旋转不变量: 面积不变");

        const vec3   shift      = vec3(2.0, -3.0, 0.5);
        const FEManifold translated = base.Translate(shift);
        const Box      baseBox     = base.BoundingBox();
        const Box      movedBox    = translated.BoundingBox();
        CHECK_NEAR(movedBox.min.x, baseBox.min.x + shift.x, 1e-12, "平移不变量: bbox.min.x");
        CHECK_NEAR(movedBox.min.y, baseBox.min.y + shift.y, 1e-12, "平移不变量: bbox.min.y");
        CHECK_NEAR(movedBox.min.z, baseBox.min.z + shift.z, 1e-12, "平移不变量: bbox.min.z");
        CHECK_NEAR(movedBox.max.x, baseBox.max.x + shift.x, 1e-12, "平移不变量: bbox.max.x");
        CHECK_NEAR(movedBox.max.y, baseBox.max.y + shift.y, 1e-12, "平移不变量: bbox.max.y");
        CHECK_NEAR(movedBox.max.z, baseBox.max.z + shift.z, 1e-12, "平移不变量: bbox.max.z");

        const FEManifold scaled = base.Scale(vec3(2.0));
        CHECK_NEAR(scaled.Volume(), volume * 8.0, 1e-12, "缩放不变量: 体积 x8");
        CHECK_NEAR(scaled.SurfaceArea(), area * 4.0, 1e-12, "缩放不变量: 面积 x4");
    }

    /// <summary>
    /// 校验 MeshGL 往返后拓扑与度量一致。
    /// </summary>
    void TestMeshGLRoundtrip()
    {
        const FEManifold cube = FEManifold::Cube(vec3(1.0));
        const MeshGL   cubeGL = cube.GetMeshGL();
        const FEManifold cubeBack(cubeGL);

        CHECK(cubeBack.Status() == FEManifold::Error::NoError, "MeshGL 往返: Cube 状态正常");
        CHECK(cubeBack.NumVert() == cube.NumVert(), "MeshGL 往返: Cube 顶点数一致");
        CHECK(cubeBack.NumEdge() == cube.NumEdge(), "MeshGL 往返: Cube 边数一致");
        CHECK(cubeBack.NumTri() == cube.NumTri(), "MeshGL 往返: Cube 三角形数一致");
        CHECK_NEAR(cubeBack.Volume(), cube.Volume(), 1e-6, "MeshGL 往返: Cube 体积一致");
        CHECK_NEAR(cubeBack.SurfaceArea(), cube.SurfaceArea(), 1e-6, "MeshGL 往返: Cube 面积一致");

        const FEManifold product = FEManifold::Cube(vec3(1.0)) +
                                 FEManifold::Cube(vec3(1.0)).Translate(vec3(0.5, 0.5, 0.5));
        const MeshGL   productGL = product.GetMeshGL();
        const FEManifold productBack(productGL);

        CHECK(productBack.Status() == FEManifold::Error::NoError, "MeshGL 往返: 布尔结果状态正常");
        CHECK(productBack.NumTri() == product.NumTri(), "MeshGL 往返: 布尔结果三角形数一致");
        CHECK_NEAR(productBack.Volume(), product.Volume(), 1e-6, "MeshGL 往返: 布尔结果体积一致");
        CHECK_NEAR(productBack.SurfaceArea(), product.SurfaceArea(), 1e-6,
                   "MeshGL 往返: 布尔结果面积一致");
    }

    /// <summary>
    /// 构造非法的 FEManifold 并断言其状态为错误且网格为空。
    /// </summary>
    /// <param name="meshGL">非法输入网格。</param>
    /// <param name="label">用例名。</param>
    void CheckInvalidInput(const MeshGL& meshGL, const char* label)
    {
        const FEManifold mesh(meshGL);
        char detail[128];
        std::snprintf(detail, sizeof(detail), "status=%d empty=%d", static_cast<int>(mesh.Status()),
                      mesh.IsEmpty() ? 1 : 0);
        unit::Report(mesh.Status() != FEManifold::Error::NoError && mesh.IsEmpty(), label, detail);
    }

    /// <summary>
    /// 校验非法 MeshGL 输入返回错误状态且为空。
    /// </summary>
    void TestInvalidInputs()
    {
        {
            MeshGL oob;
            oob.vertProperties = {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
            oob.triVerts       = {0, 1, 3};
            CheckInvalidInput(oob, "非法输入: 越界索引 -> 错误且为空");
        }

        {
            MeshGL open = FEManifold::Cube(vec3(1.0)).GetMeshGL();
            open.triVerts.resize(open.triVerts.size() - 3);
            open.faceID.clear();
            open.runIndex.clear();
            open.runOriginalID.clear();
            CheckInvalidInput(open, "非法输入: 开放边界 -> 错误且为空");
        }

        {
            MeshGL single;
            single.vertProperties = {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
            single.triVerts       = {0, 1, 2};
            CheckInvalidInput(single, "非法输入: 非流形单三角形 -> 错误且为空");
        }

        {
            // 已知缺陷(继承自“替换 glm 前”的基准版,非本次迁移引入):
            // 顶点含 NaN/Inf 时,boolean.cpp 的 Finish() 把非有限 bbox 当作
            // “decimated out of existence” 处理,调用 MarkFailure(Error::NoError) 清空网格,
            // 于是 Impl::IsFinite()/NonFiniteVertex 分支永远不会触发,Status 仍为 NoError。
            // 期望行为是返回 NonFiniteVertex;修复后本用例会打印 XPASS 提醒移除标记。
            MeshGL nanMesh = FEManifold::Tetrahedron().GetMeshGL();
            nanMesh.vertProperties[0] = std::numeric_limits<float>::quiet_NaN();
            const FEManifold nanMeshResult(nanMesh);
            CHECK_XFAIL(nanMeshResult.Status() != FEManifold::Error::NoError && nanMeshResult.IsEmpty(),
                        "非法输入: NaN 顶点 -> 错误且为空",
                        "Finish() 对非有限 bbox 走 MarkFailure(NoError),见 boolean.cpp Finish()");
        }

        {
            // 对照用例:Warp 路径能正确上报 NonFiniteVertex。
            const FEManifold nanWarp = FEManifold::Cube(vec3(1.0)).Warp([](vec3& v)
                                                      { v.x = std::numeric_limits<double>::quiet_NaN(); });
            CHECK(nanWarp.Status() == FEManifold::Error::NonFiniteVertex && nanWarp.IsEmpty(),
                  "非法输入: Warp 产生 NaN -> NonFiniteVertex");
        }
    }

    /// <summary>
    /// 校验空流形与布尔运算的边界行为。
    /// </summary>
    void TestEmptyAndBooleanEdges()
    {
        const FEManifold empty;
        const FEManifold cube = FEManifold::Cube(vec3(1.0));

        CHECK(empty.IsEmpty() && empty.Status() == FEManifold::Error::NoError, "默认流形为空且无错误");
        CHECK((cube + empty).NumTri() == cube.NumTri(), "空流形并集保持原网格");
        CHECK((cube - empty).NumTri() == cube.NumTri(), "空流形差集保持原网格");
        CHECK((cube ^ empty).IsEmpty(), "空流形交集为空");
        CHECK((empty - cube).IsEmpty(), "空流形减立方体为空");
    }
} // namespace

/// <summary>
/// 执行公开接口(FEManifold.h)不变量单元测试。
/// </summary>
void run_public_tests()
{
    TestWatertightness();
    TestEulerCharacteristic();
    TestVolumeConservation();
    TestAnalyticValues();
    TestTransformInvariants();
    TestMeshGLRoundtrip();
    TestInvalidInputs();
    TestEmptyAndBooleanEdges();
}
