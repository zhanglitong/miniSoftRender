/// test.nurbs
/// NURBS 曲面(FEGeometryNurbsSurface)绘制测试:
///   1. 创建引擎 + 渲染窗口 + 场景
///   2. 4x4 控制点网格按 pos/nor/uv 生成曲面 mesh, 校验缓冲区与包围盒
///   3. 经 FEMaterialPBR 分发到渲染工厂并进入渲染循环显示
/// 用法: test.nurbs.exe [--vulkan|--webgpu]

#include    <cmath>
#include    <iostream>

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/FEAppHelper.hpp"
#include    "../../../inc/graphic/FEScene.h"
#include    "../../../inc/geometry/FEGeometryNurbsSurface.hpp"
#include    "../../../inc/material/FEMaterialPBR.hpp"

using   namespace   FE;

USING_PLUGIN(rs_vulkan);
USING_PLUGIN(rs_webgpu);

int     main(int argc, char** argv)
{
    FEUuid  rendererId  =   RS_VULKAN;
    for (int i = 1; i < argc; ++i)
    {
        const char* arg = argv[i];
        if (_stricmp(arg, "--webgpu") == 0 || _stricmp(arg, "-webgpu") == 0 ||
            _stricmp(arg, "/webgpu") == 0)
            rendererId = RS_WEBGPU;
        else if (_stricmp(arg, "--vulkan") == 0 || _stricmp(arg, "-vulkan") == 0 ||
                 _stricmp(arg, "/vulkan") == 0)
            rendererId = RS_VULKAN;
    }

    FEContext&  ctx =   FEContext::instance();
    FEScene*    pScene  =   nullptr;

    FEApp::CreateInfo  info   =   {};
    info._width     =   1280;
    info._height    =   720;
    info._notify    =   [&](const FEMessage& msg)
    {
        if (pScene)
            pScene->onMessage(msg);
    };
    App app =   FEAppHelper::create(ctx, info);
    if (app == nullptr)
    {
        std::cerr << "create app failed" << std::endl;
        return  1;
    }
    ctx.setWindow(app.get());
    ctx.setWorkPath(app->path());
    ctx.setResourcePath(app->path() + "/../");

    Scene   scene   =   new FEScene(ctx);
    pScene          =   scene.get();
    if (!scene->setup(app, rendererId))
    {
        std::cerr << "scene setup failed" << std::endl;
        scene   =   nullptr;
        app->destroy();
        return  1;
    }

    /// 4x4 控制点网格, 中间抬高形成曲面
    bool    passed  =   false;
    {
        FEGeometryNurbsSurface geo(ctx);
        FEParamNurbsSurface&    p   =   geo.param();
        p.rows      =   4;
        p.cols      =   4;
        p.degreeU   =   3;
        p.degreeV   =   3;
        p.segmentsU =   24;
        p.segmentsV =   24;
        p.controlPoints.clear();
        p.controlPoints.reserve((size_t)p.rows * p.cols);
        for (uint r = 0; r < p.rows; ++r)
        {
            for (uint c = 0; c < p.cols; ++c)
            {
                const float u   =   (float)(c) / (float)(p.cols - 1) - 0.5f;
                const float v   =   (float)(r) / (float)(p.rows - 1) - 0.5f;
                p.controlPoints.emplace_back(u * 1.2f,v * 1.2f,
                                             0.45f * std::cos(u * float(PI)) * std::cos(v * float(PI)));
            }
        }

        Mesh    mesh    =   geo.triangular({
            {IS_VERTEX_POS,       FMT_R32G32B32_FLOAT},
            {IS_VERTEX_NOR,       FMT_R32G32B32_FLOAT},
            {IS_VERTEX_TEXCOORD0, FMT_R32G32_FLOAT} });

        uint    posCount    =   0;
        uint    norCount    =   0;
        if (auto* p0 = mesh->get(FEAttribute(IS_VERTEX_POS)))
            posCount    =   p0->count();
        if (auto* n = mesh->get(FEAttribute(IS_VERTEX_NOR)))
            norCount    =   n->count();
        const auto& box =   mesh->updateAabb();
        std::cout << "nurbs buffers=" << mesh->buffers().size()
                  << " pos=" << posCount
                  << " nor=" << norCount
                  << " primitives=" << mesh->primitives().size()
                  << " aabb=[" << box._minimum.x << "," << box._minimum.y << "," << box._minimum.z
                  << "]-["    << box._maximum.x << "," << box._maximum.y << "," << box._maximum.z << "]"
                  << std::endl;

        /// 曲面应在 XY 方向铺满控制点范围, Z 方向有隆起
        passed  =   (mesh->buffers().size() >= 3)
                 && (posCount > 0)
                 && (norCount == posCount)
                 && (!mesh->primitives().empty())
                 && (box._maximum.x - box._minimum.x > 0.4f)
                 && (box._maximum.y - box._minimum.y > 0.4f)
                 && (box._maximum.z - box._minimum.z > 0.05f);

        if (passed)
        {
            Node    node    =   new FENode(ctx);
            node->setName("nurbs");
            node->setMesh(mesh);
            FEMaterialPBR* pMat  =   new FEMaterialPBR(ctx);
            pMat->data()._value._diffuse  =   float4(0.95f,0.85f,0.30f,1.0f);
            pMat->data()._value._emissive =   float4(0.24f,0.21f,0.07f,1.0f);
            pMat->data().update();
            node->setMaterial(pMat);
            node->makeDirty();
            node->update();
            scene->dispatchNodesToSystem({node});
            /// 登记到节点树:锚点点选走 nodeTree 的顶层节点做射线拾取,
            /// 只分发不登记时场景里没有可拾取对象,点选锚点不会生效
            scene->addNodesToTree({node});
        }
    }

    if (!passed)
    {
        std::cerr << "nurbs build validation failed" << std::endl;
        scene   =   nullptr;
        app->destroy();
        return  1;
    }
    std::cout << "nurbs build ok, entering render loop..." << std::endl;

    app->run();

    scene   =   nullptr;
    app->destroy();

    return  0;
}
