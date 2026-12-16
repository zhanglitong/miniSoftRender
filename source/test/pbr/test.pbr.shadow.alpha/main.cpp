/// test.pbr.shadow.alpha
/// alpha 裁剪(镂空卡片)阴影测试:CSM 3 级级联平行光阴影 + 树叶卡片
///   场景 = 地面(接收面) + 树干 + 多张交叉树叶卡片(alpha 镂空)
///   重点验证:
///     1. 阴影趟片元着色器按基础色贴图 alpha 裁剪,叶片投出的是叶形阴影而非整张方片
///     2. 双面卡片(cullMode=NONE)正反两面都能正确投影
///     3. 卡片几何法线(flatNormal)下叶片的 PBR 着色
/// 用法: test.pbr.shadow.alpha.exe [--vulkan|--webgpu] [--capture <out.bmp>] [--capture-frames N]
///       运行后鼠标左键/右键拖动、滚轮缩放,Esc 关闭
/// 说明:阴影目前仅 Vulkan 后端实现;WebGPU 下只显示无阴影的光照(alpha 裁剪仍生效)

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
#include    "../../../inc/geometry/FEGeometryBox.hpp"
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
    /// 生成一个地面/物体通用的顶点属性集(位置 + 法线 + 第一套 UV)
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
    /// 程序化生成叶片簇 alpha 贴图(RGBA8,sRGB 颜色 + 镂空 alpha):
    /// 在方形卡片上随机撒若干椭圆叶片,中心密集、边缘稀疏,
    /// 裁掉后得到不规则树冠轮廓,用于验证阴影趟的 alpha 裁剪
    /// </summary>
    TexPtr  makeLeafTexture(FEContext& ctx)
    {
        const   uint    N   =   512;
        std::vector<unsigned char>  pixels(size_t(N) * N * 4,0);

        /// 固定种子的线性同余伪随机,保证每次运行贴图一致
        uint32_t    seed    =   20241206u;
        auto    rnd =   [&seed]() -> float
        {
            seed =  seed * 1664525u + 1013904223u;
            return  float((seed >> 8) & 0xFFFFFFu) / float(0xFFFFFFu);
        };

        struct  Leaf
        {
            float   _cx,_cy,_sx,_sy,_ang;
            float   _r,_g,_b;
        };
        std::vector<Leaf>   leaves;
        leaves.reserve(64);
        /// 三圈叶片:内圈大、外圈小,形成自然树冠
        for (int ring = 0; ring < 3; ++ring)
        {
            const   int     count   =   (ring == 0) ? 16 : ((ring == 1) ? 22 : 30);
            const   float   radius  =   (ring == 0) ? 0.10f : ((ring == 1) ? 0.26f : 0.42f);
            const   float   size    =   (ring == 0) ? 0.100f : ((ring == 1) ? 0.082f : 0.060f);
            for (int i = 0; i < count; ++i)
            {
                const   float   ang =   rnd() * 6.2831853f;
                Leaf    leaf;
                leaf._cx    =   0.5f + std::cos(ang) * radius * (0.75f + 0.25f * rnd());
                leaf._cy    =   0.50f + std::sin(ang) * radius * (0.95f + 0.05f * rnd());
                leaf._sx    =   size * (0.75f + 0.5f * rnd());
                leaf._sy    =   leaf._sx * (0.52f + 0.18f * rnd());
                leaf._ang   =   rnd() * 6.2831853f;
                const   float   t   =   rnd();
                leaf._r     =   0.16f + 0.18f * t;
                leaf._g     =   0.34f + 0.28f * (1.0f - 0.5f * t);
                leaf._b     =   0.07f + 0.10f * t;
                leaves.push_back(leaf);
            }
        }

        for (uint y = 0; y < N; ++y)
        {
            for (uint x = 0; x < N; ++x)
            {
                const   float   u   =   (float(x) + 0.5f) / float(N);
                const   float   v   =   (float(y) + 0.5f) / float(N);
                float   bestCov     =   0.0f;
                float   cr = 0.0f, cg = 0.0f, cb = 0.0f;
                for (auto& leaf : leaves)
                {
                    const   float   dx =   u - leaf._cx;
                    const   float   dy =   v - leaf._cy;
                    const   float   ca =   std::cos(leaf._ang);
                    const   float   sa =   std::sin(leaf._ang);
                    /// 叶片局部坐标:椭圆,长轴为叶长方向
                    const   float   lx =   ( ca * dx + sa * dy) / leaf._sx;
                    const   float   ly =   (-sa * dx + ca * dy) / leaf._sy;
                    const   float   d  =   lx * lx + ly * ly;
                    if (d >= 1.0f)
                        continue;
                    /// 软边:边缘 2 像素渐变,配合 alpha 阈值得到抗锯齿的镂空边
                    const   float   cov =   (std::min)(1.0f,(1.0f - d) * 24.0f);
                    if (cov <= bestCov)
                        continue;
                    bestCov =   cov;
                    cr      =   leaf._r;
                    cg      =   leaf._g;
                    cb      =   leaf._b;
                    /// 叶脉:沿长轴的深色细线
                    if (std::fabs(ly) < 0.08f)
                    {
                        cr *= 0.72f;
                        cg *= 0.80f;
                        cb *= 0.70f;
                    }
                }
                unsigned char*  dst =   &pixels[(size_t(y) * N + x) * 4];
                if (bestCov <= 0.0f)
                    continue;
                dst[0]  =   (unsigned char)((std::min)(1.0f,cr) * 255.0f);
                dst[1]  =   (unsigned char)((std::min)(1.0f,cg) * 255.0f);
                dst[2]  =   (unsigned char)((std::min)(1.0f,cb) * 255.0f);
                dst[3]  =   (unsigned char)(bestCov * 255.0f);
            }
        }

        ImagePtr    image   =   new FEImage(ctx,N,N,FMT_R8G8B8A8_UNORM);
        FEImage::CreateInfo imgInfo;
        imgInfo._extent =   uint3(N,N,1);
        imgInfo._format =   FMT_R8G8B8A8_UNORM;
        imgInfo._align  =   4;              /// RGBA8 行宽 512*4,天然 4 字节对齐
        if (image == nullptr || !image->create(imgInfo))
            return  nullptr;
        std::memcpy(image->pixel(0,0),pixels.data(),pixels.size());
        /// 带 mip 链:远处叶片缩小时 alpha 边缘更稳定
        return  FETextureHelper::createMipmapped(ctx,*image,
                                                 FILTER_LINEAR,FILTER_LINEAR,
                                                 ADDRESS_CLAMP_TO_EDGE,0);
    }

    /// <summary>
    /// 由网格 + 材质创建节点,设置世界位置与绕 Y 轴朝向
    /// </summary>
    Node    makeNode(FEContext& ctx,Mesh mesh,Material mat,const real3& position,
                     real yawDegrees = 0.0)
    {
        if (mesh == nullptr)
            return  nullptr;
        Node    node    =   new FENode(ctx);
        node->setMesh(mesh);
        node->setMaterial(mat);
        node->setLocalTranslation(position);
        if (yawDegrees != 0.0)
            node->setLocalRotation(quatr(glm::radians(real3(0.0,yawDegrees,0.0))));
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

    /// 天空与主方向光(CSM 阴影来源)
    if (scene->sky() != nullptr)
    {
        scene->sky()->setSunLightIntensity(0.8f);
        scene->sky()->setPanelVisible(false);
        /// 天空默认 Z 朝上并按太阳方向回写主光;本用例是 Y 朝上场景,
        /// 必须关闭同步,否则主光方向会被改回 (0,0,1)
        scene->sky()->setSunAsLight(false);
    }
    {
        Light mainLight;
        if (ctx.device().lights().query("main", mainLight) && mainLight)
        {
            if (auto dir = mainLight->as<FELightDir>())
            {
                dir->_color =   float3(8.0f, 7.6f, 7.0f);
                /// 光源位于物体右后上方:阴影投向相机一侧,叶片投影清晰可见
                dir->_dir   =   float3(0.55f, 0.45f, -0.70f);
            }
        }
    }

    /// 环境 IBL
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

    /// 相机:略微俯视,同时看到树冠与地面上的叶片阴影
    {
        auto    cam =   scene->camera();
        if (cam)
        {
            cam->setEye   (real3(7.5, 4.6, 9.8));
            cam->setTarget(real3(0.0, 3.0, 0.0));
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
        Material ground =   makePbr(ctx,float4(0.09f,0.09f,0.10f,1.0f),
                                    0.98f,0.0f,envCube,irrCube,brdfLUT);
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

    /// ===== 树叶 alpha 卡片材质 =====
    TexPtr  leafTex    =   makeLeafTexture(ctx);
    Material leafMat   =   nullptr;
    if (leafTex != nullptr)
    {
        FEMaterialPBR*  leaf    =   makePbr(ctx,float4(1.0f,1.0f,1.0f,1.0f),
                                           0.82f,0.0f,envCube,irrCube,brdfLUT);
        leaf->setBaseColorMap(leafTex);
        /// 0.5 阈值:低于该 alpha 的片元在光照与阴影两趟都被裁掉
        leaf->setAlphaCutoff(0.5f);
        /// 卡片几何:片元阶段用几何面法线,避免平滑法线导致的整片泛白
        leaf->setFlatNormal(true);
        /// 单面卡片需要双面渲染(阴影趟同样不剔除背面)
        leaf->setDoubleSided(true);
        leafMat =   leaf;
    }
    else
        std::cerr << "create leaf texture failed\n";

    /// ===== 树干 + 树冠 =====
    if (leafMat != nullptr)
    {
        /// 树干
        FEGeometryBox   trunk(ctx);
        trunk.param()._size =   float3(0.38f, 3.6f, 0.38f);
        trunk.param()._segs =   uint3(1, 1, 1);
        Material    matTrunk=   makePbr(ctx,float4(0.22f,0.13f,0.07f,1.0f),
                                        0.85f,0.0f,envCube,irrCube,brdfLUT);
        Node    nodeTrunk   =   makeNode(ctx,trunk.triangular(makeAttrs()),matTrunk,
                                         real3(0.0,1.8f,0.0));
        if (nodeTrunk) nodes.push_back(nodeTrunk);

        /// 树冠:三张竖直交叉的大卡片 + 两张上层小卡片
        struct  CardDesc
        {
            float   _w,_h,_y,_yaw;
        };
        const   CardDesc    cards[] =
        {
            { 5.4f, 4.8f, 3.5f,   0.0f },
            { 5.4f, 4.8f, 3.5f,  60.0f },
            { 5.4f, 4.8f, 3.5f, 120.0f },
            { 3.8f, 3.4f, 5.0f,  30.0f },
            { 3.8f, 3.4f, 5.0f, 120.0f },
        };
        for (const auto& card : cards)
        {
            FEGeometryPlane    geo(ctx);
            geo.param()._width  =   card._w;
            geo.param()._height =   card._h;
            geo.param()._wSegs  =   1;
            geo.param()._hSegs  =   1;
            Node    node    =   makeNode(ctx,geo.triangular(makeAttrs()),leafMat,
                                         real3(0.0,card._y,0.0),card._yaw);
            if (node) nodes.push_back(node);
        }
    }

    if (!nodes.empty())
    {
        scene->dispatchNodesToSystem(nodes);
        scene->addNodesToTree(nodes);
    }

    scene->showGrid(false);
    scene->setClearColor(float4(0.55f,0.62f,0.72f,1.0f));

    std::cout << "pbr shadow alpha test ready: alpha-cut foliage casting CSM shadows\n";
    std::cout << "press Esc to close\n";

    app->messageBus().subscribe(MSG_CLOSE,[&](const FEMessage&)
    {
        envCube =   nullptr;
        irrCube =   nullptr;
        brdfLUT =   nullptr;
        leafTex =   nullptr;
        /// 树叶材质由节点持有;这里释放测试侧额外引用,避免在 app->destroy()
        /// 之后才析构材质(那时设备已销毁)
        leafMat =   nullptr;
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
