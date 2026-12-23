/// test.lathe
/// 旋转体(FEGeometryLathe)绘制测试:
///   1. 创建引擎 + 渲染窗口 + 场景
///   2. 用花瓶轮廓绕 Y 轴旋转生成 mesh, 校验缓冲区、包围盒与顶点半径
///   3. 经 FEMaterialPBR 分发到渲染工厂并进入渲染循环显示
/// 用法: test.lathe.exe [--vulkan|--webgpu]

#include    <cmath>
#include    <iostream>

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/FEAppHelper.hpp"
#include    "../../../inc/graphic/FEScene.h"
#include    "../../../inc/geometry/FEGeometryLathe.hpp"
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

    /// 花瓶轮廓(x=半径, y=高度)绕 Y 轴旋转整圈
    bool    passed  =   false;
    {
        FEGeometryLathe geo(ctx);
        geo.param().points  =   {   float2(0.02f,-0.6f),float2(0.30f,-0.45f),float2(0.45f,0.0f)
                                ,   float2(0.30f, 0.45f),float2(0.16f, 0.6f) };
        geo.param().segments    =   32;
        geo.param().phiStart    =   0.0f;
        geo.param().phiLength   =   float(TWO_PI);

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
        std::cout << "lathe buffers=" << mesh->buffers().size()
                  << " pos=" << posCount
                  << " nor=" << norCount
                  << " primitives=" << mesh->primitives().size()
                  << " aabb=[" << box._minimum.x << "," << box._minimum.y << "," << box._minimum.z
                  << "]-["    << box._maximum.x << "," << box._maximum.y << "," << box._maximum.z << "]"
                  << std::endl;

        /// 顶点到 Y 轴距离不应超过轮廓最大半径 0.45, 高度应落在轮廓范围内
        bool    shapeOk =   true;
        if (auto* pos = mesh->get(FEAttribute(IS_VERTEX_POS)))
        {
            const float*    base    =   reinterpret_cast<const float*>(pos->data());
            for (uint i = 0; i < pos->count() && shapeOk; ++i)
            {
                const float r   =   std::sqrt(base[i * 3] * base[i * 3] + base[i * 3 + 2] * base[i * 3 + 2]);
                if (r > 0.4501f || base[i * 3 + 1] < -0.6001f || base[i * 3 + 1] > 0.6001f)
                    shapeOk =   false;
            }
        }
        else
        {
            shapeOk =   false;
        }

        passed  =   (mesh->buffers().size() >= 3)
                 && (posCount > 0)
                 && (norCount == posCount)
                 && (!mesh->primitives().empty())
                 && (box._maximum.x > box._minimum.x)
                 && (box._maximum.y > box._minimum.y)
                 && shapeOk;

        if (passed)
        {
            Node    node    =   new FENode(ctx);
            node->setName("lathe");
            node->setMesh(mesh);
            FEMaterialPBR* pMat  =   new FEMaterialPBR(ctx);
            pMat->data()._value._diffuse  =   float4(0.25f,0.75f,0.95f,1.0f);
            pMat->data()._value._emissive =   float4(0.06f,0.19f,0.24f,1.0f);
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
        std::cerr << "lathe build validation failed" << std::endl;
        scene   =   nullptr;
        app->destroy();
        return  1;
    }
    std::cout << "lathe build ok, entering render loop..." << std::endl;

    app->run();

    scene   =   nullptr;
    app->destroy();

    return  0;
}
