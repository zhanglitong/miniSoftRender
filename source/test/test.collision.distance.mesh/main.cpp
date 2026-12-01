/// test.collision.distance.mesh
/// 参考 CELL 引擎 engine.basic.distance.mesh 示例移植的网格最近距离可视化测试:
///   1. 创建引擎 + 渲染窗口
///   2. 用 FEGeometryTorus 生成两个相同的圆环网格,分别为两个节点建立 BVH
///   3. 启动时校验轴向摆放的最小距离(0.2)与相互嵌入时的距离(0)
///   4. 每帧用两棵 BVH 双树遍历求最小距离,并把最近点用小球标记出来
///   5. 方向键移动节点 A,实时观察最近距离与最近点变化
/// 用法: test.collision.distance.mesh.exe [--vulkan|--webgpu]

#include <cmath>
#include <iostream>

#include "../../../inc/FEContext.hpp"
#include "../../../inc/FEAppHelper.hpp"
#include "../../../inc/graphic/FEScene.h"
#include "../../../inc/geometry/FEGeometryTorus.hpp"
#include "../../../inc/geometry/FEGeometrySphere.hpp"
#include "../../../inc/material/FEMaterialPBR.hpp"
#include "../../../inc/collision/FEBVHTreeHelper.hpp"

using namespace FE;

USING_PLUGIN(rs_vulkan);
USING_PLUGIN(rs_webgpu);

namespace
{
    int g_failed = 0;

    void check(bool ok, const char* label)
    {
        std::cout << (ok ? "[PASS] " : "[FAIL] ") << label << std::endl;
        if (!ok)
            ++g_failed;
    }

    bool closeTo(real actual, real expected, real tol)
    {
        return std::fabs(actual - expected) <= tol;
    }

    /// 键盘方向键(Win32 虚拟键码)
    constexpr uint KeyArrowLeft  = 0x25;
    constexpr uint KeyArrowUp    = 0x26;
    constexpr uint KeyArrowRight = 0x27;
    constexpr uint KeyArrowDown  = 0x28;
}

int main(int argc, char** argv)
{
    FEUuid rendererId = RS_VULKAN;
    for (int i = 1; i < argc; ++i)
    {
        if (_stricmp(argv[i], "--webgpu") == 0 || _stricmp(argv[i], "-webgpu") == 0)
            rendererId = RS_WEBGPU;
        else if (_stricmp(argv[i], "--vulkan") == 0 || _stricmp(argv[i], "-vulkan") == 0)
            rendererId = RS_VULKAN;
    }

    FEContext& ctx    = FEContext::instance();
    FEScene*   pScene = nullptr;

    /// ==================== 1. 创建窗口与场景 ====================
    FEApp::CreateInfo info = {};
    info._width            = 1280;
    info._height           = 720;
    info._appInst          = GetModuleHandle(nullptr);
    info._notify           = [&](const FEMessage& msg)
    {
        if (pScene)
            pScene->onMessage(msg);
    };
    App app = FEAppHelper::create(ctx, info);
    if (app == nullptr)
    {
        std::cerr << "create app failed" << std::endl;
        return 1;
    }
    ctx.setWindow(app.get());
    ctx.setWorkPath(app->path());
    ctx.setResourcePath(app->path() + "/../");

    Scene scene = new FEScene(ctx);
    pScene      = scene.get();
    if (!scene->setup(app, rendererId))
    {
        std::cerr << "scene setup failed" << std::endl;
        scene = nullptr;
        app->destroy();
        return 1;
    }

    /// ==================== 2. 圆环网格与 BVH ====================
    FEGeometryTorus geo(ctx);
    geo.param().radius          = 1.0f;
    geo.param().tube            = 0.4f;
    geo.param().radialSegments  = 24;
    geo.param().tubularSegments = 72;

    Mesh mesh = geo.triangular({{IS_VERTEX_POS, FMT_R32G32B32_FLOAT},
                                {IS_VERTEX_NOR, FMT_R32G32B32_FLOAT},
                                {IS_VERTEX_TEXCOORD0, FMT_R32G32_FLOAT}});
    if (mesh == nullptr || mesh->primitives().empty())
    {
        std::cerr << "torus build failed" << std::endl;
        scene = nullptr;
        app->destroy();
        return 1;
    }

    /// 两个节点共用同一份网格,各自建立 BVH(BVH 场景按网格索引三角形)
    BVHPtr tree = makeBVHTree(mesh);
    if (tree != nullptr)
        tree->build();
    check(tree != nullptr && !tree->empty(), "BVH 构建成功且非空");

    /// ==================== 3. 节点与材质 ====================
    auto makeMaterial = [&](const float4& diffuse, const float4& emissive) -> Material
    {
        FEMaterialPBR* mat           = new FEMaterialPBR(ctx);
        mat->data()._value._diffuse  = diffuse;
        mat->data()._value._emissive = emissive;
        mat->data().update();
        return mat;
    };

    Node nodeA = new FENode(ctx);
    nodeA->setMesh(mesh);
    nodeA->setMaterial(makeMaterial(float4(0.70f, 0.30f, 0.90f, 1.0f), float4(0.35f, 0.12f, 0.50f, 1.0f)));
    nodeA->setLocalTranslation(real3(0, 0, 0));
    nodeA->makeDirty();
    nodeA->update();

    Node nodeB = new FENode(ctx);
    nodeB->setMesh(mesh);
    nodeB->setMaterial(makeMaterial(float4(0.20f, 0.55f, 0.95f, 1.0f), float4(0.10f, 0.30f, 0.60f, 1.0f)));
    nodeB->setLocalTranslation(real3(3, 0, 0));
    nodeB->makeDirty();
    nodeB->update();

    /// 最近点标记小球(A 点绿色,B 点橙色)
    FEGeometrySphere sphere(ctx);
    sphere.param().radius         = 0.07f;
    sphere.param().widthSegments  = 12;
    sphere.param().heightSegments = 8;
    Mesh pointMesh                = sphere.triangular({{IS_VERTEX_POS, FMT_R32G32B32_FLOAT},
                                                       {IS_VERTEX_NOR, FMT_R32G32B32_FLOAT},
                                                       {IS_VERTEX_TEXCOORD0, FMT_R32G32_FLOAT}});

    auto makeMarker = [&](const float4& color) -> Node
    {
        Node node = new FENode(ctx);
        node->setMesh(pointMesh);
        node->setMaterial(makeMaterial(color, color));
        node->makeDirty();
        node->update();
        return node;
    };
    Node markerA = makeMarker(float4(0.10f, 1.00f, 0.25f, 1.0f));
    Node markerB = makeMarker(float4(1.00f, 0.65f, 0.10f, 1.0f));

    /// ==================== 4. 最近距离计算 ====================
    /// 返回两节点网格的最小距离,并输出世界空间最近点 p0/p1
    auto computeMinDistance = [&](real3& p0, real3& p1) -> real
    {
        if (tree == nullptr || tree->empty() || nodeA == nullptr || nodeB == nullptr)
            return real(-1);

        const mat4r matA = nodeA->globalTransform();
        const mat4r matB = nodeB->globalTransform();
        /// 把 B 变换到 A 的局部空间,双树遍历在 A 空间完成
        const mat4r matB2A = FE::inverse(matA) * matB;

        real3      localA;
        real3      localB;
        const real dist = FEBVHTreeDistance::computeMinDistance(*tree, &tree->root(), *tree, &tree->root(),
                                                                matB2A, localA, localB);
        /// 最近点变换回世界空间
        p0 = real3(matA * real4(localA, real(1.0)));
        p1 = real3(matA * real4(localB, real(1.0)));
        return dist;
    };

    /// ---------- 启动校验 ----------
    {
        /// 轴向分离:两个圆环外缘 1.4,中心距 3,最小距离应为 0.2
        real3      p0;
        real3      p1;
        const real dist = computeMinDistance(p0, p1);
        check(closeTo(dist, real(0.2), real(1e-3)), "轴向摆放最小距离 = 0.2");
        check(closeTo(length(p0 - p1), dist, real(1e-5)), "最近点间距与返回值一致");

        /// 相互嵌入:中心距 2.5 小于外缘直径,表面相交,距离应为 0
        nodeB->setLocalTranslation(real3(2.5, 0, 0));
        nodeB->makeDirty();
        nodeB->update();
        const real distHit = computeMinDistance(p0, p1);
        check(distHit < real(1e-3), "相互嵌入时最小距离 = 0");

        /// 恢复演示摆放
        nodeB->setLocalTranslation(real3(3, 0, 0));
        nodeB->makeDirty();
        nodeB->update();
    }

    /// 演示摆放:节点 A 绕 (1,0,1) 旋转 60°,节点 B 平移到 x=3
    nodeA->setLocalRotation(quatr(glm::angleAxis(real(DEG2RAD(60.0)), glm::normalize(real3(1, 0, 1)))));
    nodeA->makeDirty();
    nodeA->update();

    /// 初始化标记位置
    {
        real3 p0;
        real3 p1;
        computeMinDistance(p0, p1);
        markerA->setLocalTranslation(p0);
        markerB->setLocalTranslation(p1);
        markerA->makeDirty();
        markerB->makeDirty();
        markerA->update();
        markerB->update();
    }

    /// ==================== 5. 相机与分发 ====================
    if (auto cam = scene->camera())
    {
        cam->setEye(real3(1.5, 2.5, 7.0));
        cam->setTarget(real3(1.5, 0.0, 0.0));
        cam->setViewSize(real2(1280.0, 720.0));
        cam->update();
    }

    Nodes allNodes = {nodeA, nodeB, markerA, markerB};
    scene->dispatchNodesToSystem(allNodes);

    /// ==================== 6. 每帧刷新最近点 ====================
    int  frameCounter = 0;
    auto updateSub    = app->messageBus().subscribe(MSG_UPDATE, [&](const FEMessage&)
                                                    {
        if (tree == nullptr || nodeA == nullptr || nodeB == nullptr ||
            markerA == nullptr || markerB == nullptr)
            return;

        real3   p0;
        real3   p1;
        const   real    dist    =   computeMinDistance(p0,p1);

        markerA->setLocalTranslation(p0);
        markerB->setLocalTranslation(p1);
        markerA->makeDirty();
        markerB->makeDirty();
        markerA->update();
        markerB->update();
        scene->updateNodesToSystem({ nodeA,markerA,markerB });

        /// 每 60 帧输出一次当前距离,便于观察
        if (++frameCounter >= 60)
        {
            frameCounter    =   0;
            std::cout << "min distance = " << dist << std::endl;
        } });

    /// ==================== 7. 方向键移动节点 A ====================
    auto keySub = app->messageBus().subscribe(MSG_KEYDOWN, [&](const FEMessage& msg)
                                              {
        if (nodeA == nullptr)
            return;

        const   uint    key     =   static_cast<const MsgKeyDown&>(msg)._info._key;
        real3           step(real(0));
        switch (key)
        {
        case KeyArrowLeft   :  step = real3(-0.1,0,0);     break;
        case KeyArrowRight  :  step = real3( 0.1,0,0);     break;
        case KeyArrowUp     :  step = real3(0,0,-0.1);     break;
        case KeyArrowDown   :  step = real3(0,0, 0.1);     break;
        default             :  return;
        }
        nodeA->setLocalTranslation(nodeA->localTranslation() + step);
        nodeA->makeDirty();
        nodeA->update();
        std::cout << "move A -> (" << nodeA->localTranslation().x << ", "
                  << nodeA->localTranslation().y << ", "
                  << nodeA->localTranslation().z << ")" << std::endl; });

    std::cout << "distance mesh test ready, use arrow keys to move node A" << std::endl;

    /// ==================== 8. 关闭清理 ====================
    auto closeSub = app->messageBus().subscribe(MSG_CLOSE, [&](const FEMessage&)
                                                {
        for (auto& node : allNodes)
        {
            if (node)
                node->clear();
        }
        allNodes.clear();
        nodeA       =   nullptr;
        nodeB       =   nullptr;
        markerA     =   nullptr;
        markerB     =   nullptr;
        tree        =   nullptr;
        pointMesh   =   nullptr;
        mesh        =   nullptr; });

    app->run();

    app->messageBus().unsubscribe(updateSub);
    app->messageBus().unsubscribe(keySub);
    app->messageBus().unsubscribe(closeSub);

    scene = nullptr;
    app->destroy();

    return (g_failed == 0) ? 0 : 1;
}
