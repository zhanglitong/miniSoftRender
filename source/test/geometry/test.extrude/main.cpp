/// test.extrude
/// 拉伸体(FEGeometryExtrude)绘制测试:
///   1. 创建引擎 + 渲染窗口 + 场景
///   2. 用沟渠"凹"字形截面按 pos/nor/uv 生成拉伸体 mesh, 校验缓冲区与包围盒
///   3. 程序生成砖墙颜色图, 经 FEImageHelper::colorToNormal 由颜色图估算法线图,
///      经 FEMaterialPBR 渲染显示
/// 用法: test.extrude.exe [--vulkan|--webgpu]

#include    <algorithm>
#include    <cmath>
#include    <cstring>
#include    <iostream>
#include    <vector>

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/FEAppHelper.hpp"
#include    "../../../inc/graphic/FEScene.h"
#include    "../../../inc/graphic/FETexture.h"
#include    "../../../inc/geometry/FEGeometryExtrude.hpp"
#include    "../../../inc/material/FEMaterialPBR.hpp"
#include    "../../../inc/image/FEImageHelper.hpp"
#include    "../../../core/graphic/FETextureHelper.hpp"

using   namespace   FE;

USING_PLUGIN(rs_vulkan);
USING_PLUGIN(rs_webgpu);

namespace
{
    constexpr uint  kTexSize    =   256;
    constexpr uint  kBrickCols  =   4;                          ///< 横向砖块数
    constexpr uint  kBrickRows  =   8;                          ///< 纵向砖块数
    constexpr uint  kBrickW     =   kTexSize / kBrickCols;
    constexpr uint  kBrickH     =   kTexSize / kBrickRows;
    constexpr uint  kMortar     =   3;                          ///< 灰缝宽度(像素)

    /// 程序生成砖墙贴图: 4 列 x 8 行交错砖块, 灰缝加每块砖的明暗差异
    std::vector<uint8_t>    makeBrick()
    {
        std::vector<uint8_t>    data(size_t(kTexSize) * kTexSize * 4);
        for (uint y = 0; y < kTexSize; ++y)
        {
            const uint  row     =   y / kBrickH;
            const uint  offset  =   (row & 1) ? kBrickW / 2 : 0;        /// 奇数行错半砖
            for (uint x = 0; x < kTexSize; ++x)
            {
                const uint  lx  =   (x + offset) % kBrickW;
                const uint  ly  =   y % kBrickH;
                size_t      i   =   (size_t(y) * kTexSize + x) * 4;
                if (lx < kMortar || ly < kMortar)
                {
                    data[i + 0] =   0xB8;                           /// 灰缝
                    data[i + 1] =   0xB0;
                    data[i + 2] =   0xA4;
                }
                else
                {
                    const uint  bx      =   (x + offset) / kBrickW;
                    const uint  hash    =   (bx * 73856093u) ^ (row * 19349663u);
                    const float shade   =   0.85f + 0.15f * (float)(hash % 7) / 6.0f;
                    data[i + 0] =   (uint8_t)(0xA8 * shade);        /// 砖红
                    data[i + 1] =   (uint8_t)(0x5A * shade);
                    data[i + 2] =   (uint8_t)(0x42 * shade);
                }
                data[i + 3] =   0xFF;
            }
        }
        return  data;
    }

    /// 与砖墙基础色对齐的灰度凹凸图: 砖面亮、灰缝暗, 边缘 2px 线性倒角。
    /// 保留作备选资产(当前测试改用"颜色图直接生成法线"路径)
    [[maybe_unused]] std::vector<uint8_t>   makeBrickBump()
    {
        /// 像素坐标处的高度: 砖面 1, 灰缝 0, 靠近灰缝的 2px 内线性倒角
        auto    heightAt    =   [](int x,int y)->float
        {
            x   =   (x % int(kTexSize) + int(kTexSize)) % int(kTexSize);
            y   =   (y % int(kTexSize) + int(kTexSize)) % int(kTexSize);
            const uint  row     =   uint(y) / kBrickH;
            const uint  offset  =   (row & 1) ? kBrickW / 2 : 0;
            const int   lx      =   int((uint(x) + offset) % kBrickW);
            const int   ly      =   int(uint(y) % kBrickH);
            const int   d       =   (std::min)((std::min)(lx - int(kMortar),ly - int(kMortar))
                                              ,(std::min)(int(kBrickW) - lx,int(kBrickH) - ly));
            const float h       =   float(d) / 2.0f;
            return  (h < 0.0f) ? 0.0f : ((h > 1.0f) ? 1.0f : h);
        };

        std::vector<uint8_t>    data(size_t(kTexSize) * kTexSize * 4);
        for (int y = 0; y < int(kTexSize); ++y)
        {
            for (int x = 0; x < int(kTexSize); ++x)
            {
                const uint8_t   v   =   (uint8_t)(heightAt(x,y) * 255.0f + 0.5f);
                const size_t    i   =   (size_t(y) * kTexSize + uint(x)) * 4;
                data[i + 0] =   v;
                data[i + 1] =   v;
                data[i + 2] =   v;
                data[i + 3] =   0xFF;
            }
        }
        return  data;
    }

    /// 程序化像素填入 FEImage
    ImagePtr    makeImage(FEContext& ctx,const std::vector<uint8_t>& pixels)
    {
        ImagePtr    image   =   new FEImage(ctx,kTexSize,kTexSize,FMT_R8G8B8A8_UNORM);
        auto        plane   =   image->plane(0,0);
        const size_t rowByte =  size_t(kTexSize) * 4;
        for (uint y = 0; y < kTexSize; ++y)
            std::memcpy(plane.dataOffset<uint8>(y,0),pixels.data() + size_t(y) * rowByte,rowByte);
        return  image;
    }

    /// 由 FEImage 创建可平铺 GPU 纹理
    TexPtr  uploadImage(FEContext& ctx,ImagePtr image)
    {
        if (image == nullptr)
            return  nullptr;
        return  FETextureHelper::create(ctx,*image,FILTER_LINEAR,FILTER_LINEAR,ADDRESS_REPEAT);
    }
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

    /// 沟渠截面("凹"字形闭合轮廓), 沿 +Z 拉伸成槽体:
    ///   外宽 2.0 / 外高 1.0 / 壁厚 0.3 / 底厚 0.22, 截面开口朝 +Y
    ///   引擎 Z 轴朝上: 节点绕 X 轴旋转 +90°, 使开口朝 +Z, 槽体沿 Y 轴延伸
    bool    passed  =   false;
    {
        FEGeometryExtrude   geo(ctx);
        geo.param().points  =   {   float2(-1.00f,-0.50f),float2( 1.00f,-0.50f)      ///< 外底边
                                ,   float2( 1.00f, 0.50f),float2( 0.70f, 0.50f)      ///< 外右侧壁 / 右壁顶
                                ,   float2( 0.70f,-0.28f),float2(-0.70f,-0.28f)      ///< 内右侧壁 / 沟底
                                ,   float2(-0.70f, 0.50f),float2(-1.00f, 0.50f) };   ///< 内左侧壁 / 左壁顶
        geo.param().depth   =   3.0f;
        geo.param().steps   =   4;
        geo.param().closed  =   true;
        geo.param().capped  =   true;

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
        std::cout << "extrude buffers=" << mesh->buffers().size()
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
            node->setName("ditch");
            node->setMesh(mesh);
            FEMaterialPBR* pMat  =   new FEMaterialPBR(ctx);
            /// 砖墙贴图: 颜色完全由贴图决定, 粗糙介电体
            pMat->data()._value._diffuse  =   float4(1.0f,1.0f,1.0f,1.0f);
            pMat->data()._value._metallic =   0.0f;
            pMat->data()._value._roughness=   0.90f;
            pMat->data()._value._emissive =   float4(0.0f,0.0f,0.0f,1.0f);
            /// 截面周长约 7.56、拉伸长 3.0; 每 0.8 世界单位平铺一次贴图,
            /// 使单块砖约 0.2 x 0.1
            const float2    uvScale =   float2(9.5f,3.75f);
            ImagePtr        brick   =   makeImage(ctx,makeBrick());
            pMat->setBaseColorMap(uploadImage(ctx,brick));
            pMat->setUvTransform(FEMaterialPBR::SLOT_BASECOLOR,uvScale,float2(0.0f,0.0f),0.0f);
            /// 法线由颜色图直接估算(FEImageHelper::colorToNormal: 亮度 + 模糊 + 梯度),
            /// 与基础色使用同一平铺; 灰缝比砖面亮, 反相后砖面凸起、灰缝凹陷
            pMat->setNormalMap(uploadImage(ctx,FEImageHelper::colorToNormal(ctx,*brick,2.0f,1.0f,true)));
            pMat->setUvTransform(FEMaterialPBR::SLOT_NORMAL,uvScale,float2(0.0f,0.0f),0.0f);
            pMat->setNormalScale(1.0f);
            pMat->data().update();
            node->setMaterial(pMat);
            /// 拉伸从局部 z=0 到 z=depth: 绕 X 轴 +90° 后截面朝上(Z 朝上),
            /// 槽体沿 -Y 延伸, 再平移使其以原点为中心
            node->setLocalEuler(real3(90.0f,0.0f,0.0f));
            node->setLocalTranslation(real3(0.0f,1.5f,0.0f));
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
        std::cerr << "extrude build validation failed" << std::endl;
        scene   =   nullptr;
        app->destroy();
        return  1;
    }
    std::cout << "extrude build ok, entering render loop..." << std::endl;

    app->run();

    scene   =   nullptr;
    app->destroy();

    return  0;
}
