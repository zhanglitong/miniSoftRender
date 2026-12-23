/// test.loft
/// 放样体(FEGeometryLoft)绘制测试:
///   1. 创建引擎 + 渲染窗口 + 场景
///   2. 三个不同半径圆截面按 Z 排列放样生成 mesh, 校验缓冲区与包围盒
///   3. 经 FEMaterialPBR 分发到渲染工厂并进入渲染循环显示
/// 用法: test.loft.exe [--vulkan|--webgpu]

#include    <cmath>
#include    <iostream>

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/FEAppHelper.hpp"
#include    "../../../inc/graphic/FEScene.h"
#include    "../../../inc/geometry/FEGeometryLoft.hpp"
#include    "../../../inc/material/FEMaterialPBR.hpp"

using   namespace   FE;

USING_PLUGIN(rs_vulkan);
USING_PLUGIN(rs_webgpu);

/// 生成圆周点列并抬升到指定 Z
static  float3s makeCircleSection(float radius,float z,uint segments)
{
    float3s pts;
    pts.reserve(segments);
    for (uint i = 0; i < segments; ++i)
    {
        const float a   =   float(TWO_PI) * (float)(i) / (float)(segments);
        pts.emplace_back(std::cos(a) * radius,std::sin(a) * radius,z);
    }
    return  pts;
}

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

    /// 三个不同半径的圆形截面按 Z 排列, 闭合截面
    bool    passed  =   false;
    {
        const uint  segments    =   16;

        FEGeometryLoft  geo(ctx);
        geo.param().sections    =   {   makeCircleSection(0.55f,-0.6f,segments)
                                    ,   makeCircleSection(0.30f, 0.0f,segments)
                                    ,   makeCircleSection(0.50f, 0.6f,segments) };
        geo.param().closedProfile   =   true;
        geo.param().closed          =   false;

        Mesh    mesh    =   geo.triangular({
            {IS_VERTEX_POS,       FMT_R32G32B32_FLOAT},
            {IS_VERTEX_NOR,       FMT_R32G32B32_FLOAT},
            {IS_VERTEX_TEXCOORD0, FMT_R32G32_FLOAT} });

        uint    posCount    =   0;
        uint    norCount    =   0;
        if (auto* p = mesh->get(FEAttribute(IS_VERTEX_POS)))
            posCount    =   p->count();
        if (auto* n = mesh->get(FEAttribute(IS_VERTEX_NOR)))
            norCount    =   n->count();
        const auto& box =   mesh->updateAabb();
        std::cout << "loft buffers=" << mesh->buffers().size()
                  << " pos=" << posCount
                  << " nor=" << norCount
                  << " primitives=" << mesh->primitives().size()
                  << " aabb=[" << box._minimum.x << "," << box._minimum.y << "," << box._minimum.z
                  << "]-["    << box._maximum.x << "," << box._maximum.y << "," << box._maximum.z << "]"
                  << std::endl;

        passed  =   (mesh->buffers().size() >= 3)
                 && (posCount > 0)
                 && (norCount == posCount)
                 && (!mesh->primitives().empty())
                 && (box._maximum.x > box._minimum.x)
                 && (box._maximum.y > box._minimum.y)
                 && (box._maximum.z > box._minimum.z);

        if (passed)
        {
            Node    node    =   new FENode(ctx);
            node->setName("loft");
            node->setMesh(mesh);
            FEMaterialPBR* pMat  =   new FEMaterialPBR(ctx);
            pMat->data()._value._diffuse  =   float4(0.85f,0.55f,0.95f,1.0f);
            pMat->data()._value._emissive =   float4(0.21f,0.14f,0.24f,1.0f);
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
        std::cerr << "loft build validation failed" << std::endl;
        scene   =   nullptr;
        app->destroy();
        return  1;
    }
    std::cout << "loft build ok, entering render loop..." << std::endl;

    app->run();

    scene   =   nullptr;
    app->destroy();

    return  0;
}
