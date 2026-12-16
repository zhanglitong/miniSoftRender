/// test.pbr.shadow
/// 独立阴影测试:CSM 3 级级联平行光阴影
///   场景 = 大面积地面(接收面) + 球/立方体/圆环/立柱(投影体)
///   光源为低角度平行光,阴影被拉长,便于直观检查级联过渡与阴影质量
/// 用法: test.pbr.shadow.exe [--vulkan|--webgpu] [--capture <out.bmp>] [--capture-frames N]
///       运行后鼠标左键/右键拖动、滚轮缩放,Esc 关闭
/// 说明:阴影目前仅 Vulkan 后端实现;WebGPU 下只显示无阴影的光照

#include    <iostream>
#include    <fstream>
#include    <vector>
#include    <cmath>
#include    <cstring>
#include    <cstdint>

#include    <windows.h>

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/FEAppHelper.hpp"
#include    "../../../inc/graphic/FEScene.h"
#include    "../../../inc/graphic/FELightDir.h"
#include    "../../../inc/material/FEMaterialPBR.hpp"
#include    "../../../inc/component/FESkyComponent.hpp"
#include    "../../../inc/geometry/FEGeometryPlane.hpp"
#include    "../../../inc/geometry/FEGeometrySphere.hpp"
#include    "../../../inc/geometry/FEGeometryBox.hpp"
#include    "../../../inc/geometry/FEGeometryTorus.hpp"
#include    "../../../inc/image/FEImageHelper.hpp"
#include    "../../../core/graphic/FETextureHelper.hpp"

using   namespace   FE;

USING_PLUGIN(rs_vulkan);
USING_PLUGIN(rs_webgpu);

namespace
{
    #pragma pack(push,1)
    /// <summary>
    /// 32 位 BMP 文件头
    /// </summary>
    struct  BmpFileHeader32
    {
        uint16_t    _type;
        uint32_t    _size;
        uint16_t    _reserved0;
        uint16_t    _reserved1;
        uint32_t    _offBits;
    };
    /// <summary>
    /// BMP 信息头(32bpp BI_RGB)
    /// </summary>
    struct  BmpInfoHeader32
    {
        uint32_t    _size;
        int32_t     _width;
        int32_t     _height;
        uint16_t    _planes;
        uint16_t    _bitCount;
        uint32_t    _compression;
        uint32_t    _sizeImage;
        int32_t     _xPelsPerMeter;
        int32_t     _yPelsPerMeter;
        uint32_t    _clrUsed;
        uint32_t    _clrImportant;
    };
    #pragma pack(pop)

    /// <summary>
    /// 把交换链回读的 BGRA8 像素(顶向下)写成 32 位 BMP(底向上)
    /// </summary>
    bool    saveBmpBgra(const char* path,uint width,uint height,
                        const std::vector<unsigned char>& pixels)
    {
        if (path == nullptr || width == 0 || height == 0)
            return  false;
        const   size_t  rowSize =   size_t(width) * 4;
        if (pixels.size() < rowSize * size_t(height))
            return  false;

        const   uint32_t    dataSize=   uint32_t(rowSize * size_t(height));
        BmpFileHeader32 fh =   {};
        fh._type        =   0x4D42;     /// 'BM'
        fh._size        =   sizeof(BmpFileHeader32) + sizeof(BmpInfoHeader32) + dataSize;
        fh._offBits     =   sizeof(BmpFileHeader32) + sizeof(BmpInfoHeader32);

        BmpInfoHeader32 ih =   {};
        ih._size        =   sizeof(BmpInfoHeader32);
        ih._width       =   int32_t(width);
        ih._height      =   int32_t(height);    /// 正数 = 底向上
        ih._planes      =   1;
        ih._bitCount    =   32;
        ih._compression =   0;                  /// BI_RGB
        ih._sizeImage   =   dataSize;

        std::ofstream   file(path,std::ios::binary);
        if (!file)
            return  false;
        file.write((const char*)&fh,sizeof(fh));
        file.write((const char*)&ih,sizeof(ih));
        for (int y = int(height) - 1; y >= 0; --y)
            file.write((const char*)&pixels[size_t(y) * rowSize],rowSize);
        const   bool    ok  =   file.good();
        file.close();
        return  ok;
    }

    /// <summary>
    /// 生成一个地面/物体通用的顶点属性集
    /// </summary>
    Attrs   makeAttrs()
    {
        return  {
            FEAttribute(IS_VERTEX_POS,       FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_NOR,       FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_TEXCOORD0, FMT_R32G32_FLOAT),
        };
    }

    /// <summary>
    /// 创建 PBR 材质:基础色/粗糙度/金属度 + 环境 IBL
    /// </summary>
    FEMaterialPBR*  makePbr(FEContext& ctx,const float4& color,
                            float roughness,float metallic,
                            TexPtr env,TexPtr irradiance,TexPtr brdfLUT)
    {
        FEMaterialPBR*  mat =   new FEMaterialPBR(ctx);
        mat->data()._value._diffuse     =   color;
        mat->data()._value._emissive    =   float4(0.0f,0.0f,0.0f,1.0f);
        mat->data()._value._roughness   =   roughness;
        mat->data()._value._metallic    =   metallic;
        mat->data().update();
        mat->setEnvironmentMap(env,irradiance);
        mat->setBRDFLUT(brdfLUT);
        return  mat;
    }

    /// <summary>
    /// 由网格 + 材质创建节点,并设置世界位置
    /// </summary>
    Node    makeNode(FEContext& ctx,Mesh mesh,Material mat,const real3& position)
    {
        if (mesh == nullptr)
            return  nullptr;
        Node    node    =   new FENode(ctx);
        node->setMesh(mesh);
        node->setMaterial(mat);
        node->setLocalTranslation(position);
        node->makeDirty();
        node->update();
        return  node;
    }
}

int main(int argc, char** argv)
{
    FEUuid  rendererId  =   RS_VULKAN;
    String  capturePath;                    /// 非空时启用自动截图并退出
    uint    captureFrames   =   40;         /// 截图前预热帧数
    for (int i = 1; i < argc; ++i)
    {
        const char* arg =   argv[i];
        if (_stricmp(arg,"--webgpu") == 0 || _stricmp(arg,"-webgpu") == 0)
            rendererId  =   RS_WEBGPU;
        else if (_stricmp(arg,"--vulkan") == 0 || _stricmp(arg,"-vulkan") == 0)
            rendererId  =   RS_VULKAN;
        else if (_stricmp(arg,"--capture") == 0 && i + 1 < argc)
            capturePath =   argv[++i];
        else if (_stricmp(arg,"--capture-frames") == 0 && i + 1 < argc)
            captureFrames = uint(atoi(argv[++i]));
    }

    FEContext& ctx = FEContext::instance();
    FEScene* pScene = nullptr;

    FEApp::CreateInfo info{};
    info._width     =   1280;
    info._height    =   720;
    info._appInst   =   GetModuleHandle(nullptr);
    info._notify    =   [&](const FEMessage& msg)
    {
        if (pScene)
            pScene->onMessage(msg);
    };
    App app = FEAppHelper::create(ctx, info);
    if (!app) { std::cerr << "create app failed\n"; return 1; }
    ctx.setWindow(app.get());
    ctx.setWorkPath(app->path());
    ctx.setResourcePath(app->path() + "/../");

    Scene scene = new FEScene(ctx);
    pScene = scene.get();
    scene->setSampleCount(1);
    if (!scene->setup(app, rendererId))
    {
        std::cerr << "scene setup failed\n";
        scene = nullptr; app->destroy(); return 1;
    }

    /// 天空与主方向光(CSM 阴影来源):低角度入射让阴影明显拉长
    if (scene->sky() != nullptr)
    {
        scene->sky()->setSunLightIntensity(0.8f);
        scene->sky()->setPanelVisible(false);
        /// 天空默认 Z 朝上并按太阳方向回写主光;本用例是 Y 朝上场景,
        /// 必须关闭同步,否则主光方向会被改回 (0,0,1) 导致地面与光平行
        scene->sky()->setSunAsLight(false);
    }
    {
        Light mainLight;
        if (ctx.device().lights().query("main", mainLight) && mainLight)
        {
            if (auto dir = mainLight->as<FELightDir>())
            {
                dir->_color =   float3(4.2f, 4.0f, 3.7f);
                /// 光源位于物体右后上方:阴影投向相机一侧,地面投影清晰可见
                dir->_dir   =   float3(0.55f, 0.45f, -0.70f);
            }
            else
                std::cerr << "[test] main light is not FELightDir\n";
        }
        else
            std::cerr << "[test] query main light failed\n";
    }

    /// 环境 IBL(金属材质的反射)
    TexPtr  envCube, irrCube, brdfLUT;
    {
        const   String  hdrFile =   ctx.resourcePath() + "/data/env/Cannon_Exterior.hdr";
        ImagePtr        envImage    =   FEImageHelper::load(ctx,hdrFile.c_str());
        if (envImage != nullptr)
        {
            envCube =   FETextureHelper::createCube(ctx,*envImage,256);
            irrCube =   FETextureHelper::createIrradianceCube(ctx,*envImage,32);
            brdfLUT =   FETextureHelper::createBRDFLUT(ctx,512);
        }
        else
            std::cerr << "load environment hdr failed: " << hdrFile << "\n";
    }

    /// 相机:斜俯视,同时看到地面阴影与物体
    {
        auto    cam =   scene->camera();
        if (cam)
        {
            cam->setEye   (real3(8.0, 7.0, 10.0));
            cam->setTarget(real3(0.5, 0.8, 0.8));
            cam->setUp    (real3(0.0, 1.0, 0.0));
            cam->setNear(0.1f);
            cam->setFar (200.0f);
            cam->updatePerspective();
        }
    }

    /// ===== 地面接收面 =====
    Nodes   nodes;
    {
        FEGeometryPlane    geo(ctx);
        geo.param()._width  =   40.0f;
        geo.param()._height =   40.0f;
        geo.param()._wSegs  =   8;
        geo.param()._hSegs  =   8;
        Mesh    mesh    =   geo.triangular(makeAttrs());
        Material ground =   makePbr(ctx,float4(0.16f,0.16f,0.18f,1.0f),
                                    0.95f,0.0f,envCube,irrCube,brdfLUT);
        /// xoy 平面绕 X 轴 -90° 后成为 xz 水平面,法线朝 +Y
        Node    node    =   makeNode(ctx,mesh,ground,real3(0.0,0.0,0.0));
        if (node != nullptr)
        {
            node->setLocalRotation(quatr(glm::radians(real3(-90.0,0.0,0.0))));
            node->makeDirty();
            node->update();
            nodes.push_back(node);
        }
    }

    /// ===== 投影体:球 / 立方体 / 圆环 / 立柱 =====
    {
        /// 铜色金属球
        FEGeometrySphere    sphere(ctx);
        sphere.param().radius           =   1.3f;
        sphere.param().widthSegments    =   32;
        sphere.param().heightSegments   =   24;
        Material matSphere  =   makePbr(ctx,float4(0.85f,0.42f,0.20f,1.0f),
                                        0.28f,0.95f,envCube,irrCube,brdfLUT);
        Node    nodeSphere  =   makeNode(ctx,sphere.triangular(makeAttrs()),matSphere,
                                         real3(-2.6, 1.3, 0.0));
        if (nodeSphere) nodes.push_back(nodeSphere);

        /// 白色立方体
        FEGeometryBox   box(ctx);
        box.param()._size   =   float3(1.6f, 2.6f, 1.6f);
        box.param()._segs   =   uint3(1, 1, 1);
        Material matBox =   makePbr(ctx,float4(0.88f,0.88f,0.90f,1.0f),
                                    0.62f,0.0f,envCube,irrCube,brdfLUT);
        Node    nodeBox =   makeNode(ctx,box.triangular(makeAttrs()),matBox,
                                     real3(1.9, 1.3, 0.4));
        if (nodeBox) nodes.push_back(nodeBox);

        /// 青色金属圆环(竖直放置,投影为环状)
        FEGeometryTorus torus(ctx);
        torus.param().radius            =   1.1f;
        torus.param().tube              =   0.35f;
        torus.param().radialSegments    =   24;
        torus.param().tubularSegments   =   64;
        Material matTorus   =   makePbr(ctx,float4(0.15f,0.55f,0.58f,1.0f),
                                        0.22f,0.85f,envCube,irrCube,brdfLUT);
        Node    nodeTorus   =   makeNode(ctx,torus.triangular(makeAttrs()),matTorus,
                                         real3(0.2, 1.45, 2.6));
        if (nodeTorus) nodes.push_back(nodeTorus);

        /// 细高立柱:展示长阴影与级联过渡
        FEGeometryBox   pillar(ctx);
        pillar.param()._size    =   float3(0.5f, 4.0f, 0.5f);
        pillar.param()._segs    =   uint3(1, 1, 1);
        Material matPillar  =   makePbr(ctx,float4(0.80f,0.15f,0.12f,1.0f),
                                        0.55f,0.0f,envCube,irrCube,brdfLUT);
        Node    nodePillar  =   makeNode(ctx,pillar.triangular(makeAttrs()),matPillar,
                                         real3(3.6, 2.0, 1.8));
        if (nodePillar) nodes.push_back(nodePillar);
    }

    if (!nodes.empty())
    {
        scene->dispatchNodesToSystem(nodes);
        scene->addNodesToTree(nodes);
    }

    scene->showGrid(false);
    scene->setClearColor(float4(0.55f,0.62f,0.72f,1.0f));

    std::cout << "pbr shadow test ready: CSM 3-cascade directional shadow\n";
    std::cout << "press Esc to close\n";

    app->messageBus().subscribe(MSG_CLOSE,[&](const FEMessage&)
    {
        envCube =   nullptr;
        irrCube =   nullptr;
        brdfLUT =   nullptr;
        nodes.clear();
    });

    /// ===== 自动化截图(可选,用于视觉回归)=====
    uint    captureFrame    =   0;
    bool    capturePosted   =   false;
    bool    captureDone     =   false;
    if (!capturePath.empty())
    {
        std::cout << "auto capture: " << capturePath
                  << " after " << captureFrames << " frames\n";
        app->messageBus().subscribe(MSG_UPDATE,[&](const FEMessage&)
        {
            ++captureFrame;
            if (captureDone)
                return;
            if (!capturePosted)
            {
                if (captureFrame >= captureFrames)
                {
                    scene->requestCapture();
                    capturePosted   =   true;
                }
                return;
            }

            std::vector<unsigned char>  pixels;
            if (scene->takeCapture(pixels))
            {
                const   uint2   size    =   scene->renderSize();
                if (saveBmpBgra(capturePath.c_str(),size.x,size.y,pixels))
                    std::cout << "capture saved: " << capturePath << "\n";
                else
                    std::cerr << "capture save failed: " << capturePath << "\n";
                captureDone =   true;
                PostMessageW((HWND)app->cInfo()._window,WM_CLOSE,0,0);
            }
            else if (captureFrame > captureFrames + 8)
            {
                std::cerr << "capture timeout: no pixels read back\n";
                captureDone =   true;
                PostMessageW((HWND)app->cInfo()._window,WM_CLOSE,0,0);
            }
        });
    }
    app->run();

    scene = nullptr;
    app->destroy();
    return 0;
}
