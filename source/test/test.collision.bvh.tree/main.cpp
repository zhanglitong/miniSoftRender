/// test.collision.bvh.tree
/// 参考 CELL 引擎 engine.basic.bvhTree 示例移植的 BVH 叶子包围盒可视化测试:
///   1. 创建引擎 + 渲染窗口
///   2. 用 FEGeometryTorus 生成网格并建立 BVH
///   3. 遍历 BVH 叶子节点,为每个叶子生成一个包围盒线框节点(位置=中心,缩放=尺寸)
///   4. 校验叶子数量与生成的线框节点数量一致
///   5. 进入渲染循环观察叶子包围盒是否覆盖整个圆环
/// 用法: test.collision.bvh.tree.exe [--vulkan|--webgpu]

#include <iostream>

#include "../../../inc/FEContext.hpp"
#include "../../../inc/FEAppHelper.hpp"
#include "../../../inc/graphic/FEScene.h"
#include "../../../inc/geometry/FEGeometryTorus.hpp"
#include "../../../inc/geometry/FEGeometryAabb.hpp"
#include "../../../inc/material/FEMaterialPBR.hpp"
#include "../../../inc/material/FEMaterialV3C4.hpp"
#include "../../../inc/collision/FEBVHTree.hpp"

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

    Mesh torusMesh = geo.triangular({{IS_VERTEX_POS, FMT_R32G32B32_FLOAT},
                                     {IS_VERTEX_NOR, FMT_R32G32B32_FLOAT},
                                     {IS_VERTEX_TEXCOORD0, FMT_R32G32_FLOAT}});
    if (torusMesh == nullptr || torusMesh->primitives().empty())
    {
        std::cerr << "torus build failed" << std::endl;
        scene = nullptr;
        app->destroy();
        return 1;
    }

    BVHPtr tree = makeBVHTree(torusMesh);
    if (tree != nullptr)
        tree->build();
    check(tree != nullptr && !tree->empty(), "BVH 构建成功且非空");

    /// 圆环本体(实体渲染,便于与叶子包围盒对照)
    Node torusNode = new FENode(ctx);
    torusNode->setMesh(torusMesh);
    {
        FEMaterialPBR* mat           = new FEMaterialPBR(ctx);
        mat->data()._value._diffuse  = float4(0.65f, 0.25f, 0.85f, 1.0f);
        mat->data()._value._emissive = float4(0.30f, 0.10f, 0.45f, 1.0f);
        mat->data().update();
        torusNode->setMaterial(mat);
    }
    torusNode->setLocalTranslation(real3(0, 0, 0));
    torusNode->makeDirty();
    torusNode->update();
    scene->dispatchNodesToSystem({torusNode});

    /// ==================== 3. 叶子包围盒线框 ====================
    /// 所有叶子共用一份单位立方体线框网格与材质,节点只做位置/缩放
    FEGeometryAabb boxGeo(ctx);
    boxGeo.param()._size  = float3(1.0f, 1.0f, 1.0f);
    boxGeo.param()._color = Rgba8(80, 220, 120, 255);
    Mesh leafMesh         = boxGeo.triangular({{IS_VERTEX_POS, FMT_R32G32B32_FLOAT},
                                               {IS_VERTEX_COLOR0, FMT_R8G8B8A8_UNORM}});

    FEMaterialV3C4* leafMat = new FEMaterialV3C4(ctx);

    Node leafRoot  = new FENode(ctx);
    uint leafCount = 0;
    uint nodeCount = 0;
    if (tree != nullptr && leafMesh != nullptr)
    {
        for (auto& leaf : tree->_nodes)
        {
            if (!leaf.isLeaf())
                continue;
            ++leafCount;

            Node leafNode = new FENode(ctx);
            leafNode->setMesh(leafMesh);
            leafNode->setMaterial(leafMat);
            leafNode->setLocalTranslation(leaf.bounds.center());
            leafNode->setLocalScaling(leaf.bounds.getSize());
            leafNode->makeDirty();
            leafNode->update();
            leafRoot->addChild(leafNode);
            ++nodeCount;
        }
    }
    leafRoot->makeDirty();
    leafRoot->update();
    scene->dispatchNodesToSystem({leafRoot});

    check(leafCount > 0, "BVH 叶子数量 > 0");
    check(nodeCount == leafCount, "叶子数量与线框节点数量一致");

    /// ==================== 4. 相机与渲染循环 ====================
    if (auto cam = scene->camera())
    {
        cam->setEye(real3(2.0, 2.0, 3.0));
        cam->setTarget(real3(0.0, 0.0, 0.0));
        cam->setViewSize(real2(1280.0, 720.0));
        cam->update();
    }

    std::cout << "bvh tree test: leaves=" << leafCount << ", nodes=" << nodeCount << std::endl;

    /// ==================== 5. 关闭清理 ====================
    auto closeSub = app->messageBus().subscribe(MSG_CLOSE, [&](const FEMessage&)
                                                {
        if (leafRoot)
            leafRoot->clear();
        if (torusNode)
            torusNode->clear();
        leafRoot   = nullptr;
        torusNode  = nullptr;
        leafMat    = nullptr;
        leafMesh   = nullptr;
        torusMesh  = nullptr;
        tree       = nullptr; });

    app->run();

    app->messageBus().unsubscribe(closeSub);

    scene = nullptr;
    app->destroy();

    return (g_failed == 0) ? 0 : 1;
}
