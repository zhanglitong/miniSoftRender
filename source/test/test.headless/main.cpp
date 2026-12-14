/// test.headless
/// 无头(离屏)渲染测试(通过 FEOffscreenRenderer 工具类驱动):
///   1. 创建后清屏回读,校验清屏色
///   2. 用 FEMaterialV3C4 + 大三角形验证几何确实被绘制到离屏目标
///   3. resize 后重新渲染,校验回读尺寸与像素
///   4. 保存 PNG 并校验文件产物
/// 用法: test.headless.exe [--vulkan|--webgpu]

#include    <iostream>
#include    <filesystem>

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/FEPath.hpp"
#include    "../../../inc/graphic/FEOffscreenRenderer.h"
#include    "../../../inc/mesh/FEMeshBuilder.hpp"
#include    "../../../inc/mesh/FEDrawElementUint8.hpp"
#include    "../../../inc/mesh/FEDrawElementUint16.hpp"
#include    "../../../inc/material/FEMaterialV3C4.hpp"

using   namespace   FE;

USING_PLUGIN(rs_vulkan);
USING_PLUGIN(rs_webgpu);

static  int     g_passed    =   0;
static  int     g_failed    =   0;

static  void    check(bool condition,const char* message)
{
    if (condition)
    {
        ++g_passed;
    }
    else
    {
        ++g_failed;
        std::cerr << "[FAILED] " << message << std::endl;
    }
}

static  String  exeDirPath()
{
    const   std::filesystem::path   filePath    =   FE::exeDir();
    return  filePath.string();
}

static  bool    pixelIs(const uint8s& pixels,uint width,uint x,uint y
                       ,uint8 r,uint8 g,uint8 b,uint8 a)
{
    const uint8*    p   =   &pixels[(y * width + x) * 4];
    return  p[0] == r && p[1] == g && p[2] == b && p[3] == a;
}

int     main(int argc,char** argv)
{
    FEUuid  rendererId  =   RS_VULKAN;
    for (int i = 1; i < argc; ++i)
    {
        const char* arg = argv[i];
        if (_stricmp(arg,"--webgpu") == 0 || _stricmp(arg,"-webgpu") == 0)
            rendererId  =   RS_WEBGPU;
        else if (_stricmp(arg,"--vulkan") == 0 || _stricmp(arg,"-vulkan") == 0)
            rendererId  =   RS_VULKAN;
    }

    FEContext&  ctx     =   FEContext::instance();
    const String    path    =   exeDirPath();

    OffscreenRenderer   renderer    =   new FEOffscreenRenderer(ctx);

    FEOffscreenRenderer::CreateInfo renderInfo  =   {};
    renderInfo._width       =   32;
    renderInfo._height      =   32;
    renderInfo._rendererId  =   rendererId;
    renderInfo._workPath    =   path;
    renderInfo._resourcePath=   path + "/../";
    if (!renderer->create(renderInfo))
    {
        std::cerr << "FEOffscreenRenderer::create failed" << std::endl;
        renderer    =   nullptr;
        return  1;
    }

    Scene   scene   =   renderer->scene();
    check(scene != nullptr,"renderer->scene() == nullptr");

    /// 本用例校验清屏色/几何覆盖,关闭引擎默认天空盒,避免背景被天空覆盖
    scene->showSky(false);

    /// 用例 1:纯清屏色回读
    {
        scene->setClearColor(float4(1,0,0,1));
        check(renderer->render(),"render() failed");
        check(renderer->width()  ==  32,"width != 32");
        check(renderer->height() ==  32,"height != 32");

        const uint8s&   pixels  =   renderer->pixels();
        check(pixels.size() == 32 * 32 * 4,"pixels size != 32*32*4");
        check(pixelIs(pixels,32,0,0,255,0,0,255),"corner pixel != clear red");
        check(pixelIs(pixels,32,31,31,255,0,0,255),"corner pixel(31,31) != clear red");
        check(pixelIs(pixels,32,31,0,255,0,0,255),"corner pixel(31,0) != clear red");
    }

    /// 用例 2:几何绘制(蓝色背景 + 覆盖视口的绿色三角形)
    {
        scene->setClearColor(float4(0,0,1,1));

        float3s     poss    =   {float3(-2,-2,0),float3(2,-2,0),float3(0,2,0)};
        Rgba8s      colors  =   {Rgba8(0,255,0,255),Rgba8(0,255,0,255),Rgba8(0,255,0,255)};
        Mesh        mesh    =   FEMeshBuilder::makeMesh(ctx,poss,colors);
        check(mesh != nullptr,"triangle mesh build failed");

        Node        triNode;
        if (mesh)
        {
            Node    node    =   new FENode(ctx);
            node->setMesh(mesh);
            node->setMaterial(new FEMaterialV3C4(ctx));
            node->makeDirty();
            node->update();
            scene->dispatchNodesToSystem({node});
            triNode     =   node;
        }

        check(renderer->render(),"render(triangle) failed");

        const uint8s&   pixels  =   renderer->pixels();
        /// 角落在三角形之外,应保持清屏蓝
        check(pixelIs(pixels,32,0,0,0,0,255,255),"corner pixel != clear blue");
        /// 三角形在视口中下部覆盖屏幕,取靠下中间位置的像素
        check(pixelIs(pixels,32,16,28,0,255,0,255),"triangle pixel(16,28) != green");
        check(pixelIs(pixels,32,8,26,0,255,0,255),"triangle pixel(8,26) != green");

        /// 移除三角形,后续索引绘制用例不受其遮挡
        if (triNode != nullptr)
            scene->removeNodesFromSystem({triNode});
        check(renderer->render(),"render(remove triangle) failed");
    }

    /// 用例 2.1:8 位索引存储(最大索引 < 256)经渲染层展开为 16 位后绘制正确
    {
        Attrs   attrs   =   {
            FEAttribute(IS_VERTEX_POS   ,FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_COLOR0,FMT_R8G8B8A8_UNORM)
        };
        const   floats  poss    =   { -2,-2,0.0f,  2,-2,0.0f,  2,2,0.0f,  -2,2,0.0f };
        const   Rgba8s  colors  =   { Rgba8(255,255,0,255),Rgba8(255,255,0,255),
                                      Rgba8(255,255,0,255),Rgba8(255,255,0,255) };
        const   uints   indices =   { 0,1,2, 0,2,3 };
        Mesh    mesh    =   FEMeshBuilder::makeMesh(ctx,attrs,poss,floats(),colors,floats(),indices);
        check(mesh != nullptr,"uint8 index mesh build failed");

        if (mesh != nullptr)
        {
            auto    pri     =   mesh->primitives().front();
            auto*   draw    =   pri->as<FEDrawElementUint8>();
            check(pri != nullptr && pri->type() == DRAW_ELEMENT_UINT8,"small mesh index is not stored as uint8");
            bool    same    =   (draw != nullptr && draw->count() == 6);
            for (uint i = 0; same && i < 6; ++i)
                same    =   (draw->index()[i] == indices[i]);
            check(same,"uint8 index value or count changed");

            Node    node    =   new FENode(ctx);
            node->setMesh(mesh);
            node->setMaterial(new FEMaterialV3C4(ctx));
            node->makeDirty();
            node->update();
            scene->dispatchNodesToSystem({node});

            check(renderer->render(),"render(uint8 index) failed");
            check(pixelIs(renderer->pixels(),32,4,4,255,255,0,255),"uint8 index quad pixel != yellow");

            scene->removeNodesFromSystem({node});
            check(renderer->render(),"render(remove uint8 quad) failed");
        }
    }

    /// 用例 2.2:16 位索引存储(最大索引 > 255)绘制正确
    {
        constexpr   int     seg     =   20;
        floats  poss;
        Rgba8s  colors;
        uints   indices;
        for (int j = 0; j <= seg; ++j)
        {
            for (int i = 0; i <= seg; ++i)
            {
                poss.push_back(-2.0f + 4.0f * float(i) / float(seg));
                poss.push_back(-2.0f + 4.0f * float(j) / float(seg));
                poss.push_back(0.0f);
                colors.push_back(Rgba8(255,0,255,255));
            }
        }
        for (int j = 0; j < seg; ++j)
        {
            for (int i = 0; i < seg; ++i)
            {
                const   uint    v0  =   uint(j * (seg + 1) + i);
                const   uint    v1  =   v0 + 1;
                const   uint    v3  =   v0 + uint(seg + 1);
                const   uint    v2  =   v3 + 1;
                indices.push_back(v0);  indices.push_back(v1);  indices.push_back(v2);
                indices.push_back(v0);  indices.push_back(v2);  indices.push_back(v3);
            }
        }
        Attrs   attrs   =   {
            FEAttribute(IS_VERTEX_POS   ,FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_COLOR0,FMT_R8G8B8A8_UNORM)
        };
        Mesh    mesh    =   FEMeshBuilder::makeMesh(ctx,attrs,poss,floats(),colors,floats(),indices);
        check(mesh != nullptr,"uint16 index mesh build failed");

        if (mesh != nullptr)
        {
            auto    pri =   mesh->primitives().front();
            check(pri != nullptr && pri->type() == DRAW_ELEMENT_UINT16,"large mesh index is not stored as uint16");

            Node    node    =   new FENode(ctx);
            node->setMesh(mesh);
            node->setMaterial(new FEMaterialV3C4(ctx));
            node->makeDirty();
            node->update();
            scene->dispatchNodesToSystem({node});

            check(renderer->render(),"render(uint16 index) failed");
            check(pixelIs(renderer->pixels(),32,4,4,255,0,255,255),"uint16 index grid pixel != magenta");

            scene->removeNodesFromSystem({node});
            check(renderer->render(),"render(remove uint16 grid) failed");
        }
    }

    /// 用例 3:尺寸切换后重新渲染与回读
    {
        check(renderer->resize(64,24),"resize(64,24) failed");
        scene->setClearColor(float4(0,1,0,1));
        check(renderer->render(),"render(resize) failed");

        check(renderer->width()  ==  64,"width != 64 after resize");
        check(renderer->height() ==  24,"height != 24 after resize");

        const uint8s&   pixels  =   renderer->pixels();
        check(pixels.size() == 64 * 24 * 4,"pixels size != 64*24*4 after resize");
        check(pixelIs(pixels,64,0,0,0,255,0,255),"corner pixel != clear green after resize");
        check(pixelIs(pixels,64,63,23,0,255,0,255),"corner pixel(63,23) != clear green after resize");
    }

    /// 用例 4:保存 PNG
    {
        const String    fileName    =   path + "/headless_out.png";
        std::filesystem::remove(fileName);

        check(renderer->save(fileName.c_str()),"save(png) failed");
        check(std::filesystem::exists(fileName),"saved png does not exist");
        check(std::filesystem::file_size(fileName) > 0,"saved png is empty");
        std::filesystem::remove(fileName);
    }

    renderer    =   nullptr;
    scene       =   nullptr;

    std::cout << "=== " << g_passed << " passed, " << g_failed << " failed ===" << std::endl;
    return  g_failed == 0 ? 0 : 1;
}
