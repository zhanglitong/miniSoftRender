/// test.pbr.carconcept.water
/// 综合渲染测试:在一个场景里同时验证
///   1. CSM 平行光阴影(3 级级联)
///   2. AO(glTF occlusionTexture / TEXCOORD_1)
///   3. 平面镜面反射水面(FEPlanarReflection + FEMaterialWater)
///   4. PBR 材质(金属/粗糙度/清漆等 CarConcept 材质)
///   5. 透明玻璃(KHR_materials_transmission 双趟折射)
/// 模型:/data/model/CarConcept/CarConcept.gltf
/// 用法: test.pbr.carconcept.water.exe [--vulkan|--webgpu]
///        [--capture <out.bmp>] [--capture-frames N] [--no-reflection]
/// 说明:阴影与平面反射目前仅 Vulkan 后端实现;WebGPU 下水面只显示水色。
///       --capture       渲染 N 帧后自动回读帧缓冲保存 BMP 并退出(自动化视觉验证)
///       --no-reflection 不开启平面反射(水面绑定黑纹理),用于生成对照基线
///       搭配脚本 verify_water_reflection.ps1 可自动比对水面区域差异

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
#include    "../../../inc/FEFileFormatHelper.hpp"
#include    "../../../inc/material/FEMaterialPBR.hpp"
#include    "../../../inc/material/FEMaterialWater.hpp"
#include    "../../../inc/geometry/FEGeometryPlane.hpp"
#include    "../../../inc/component/FESkyComponent.hpp"
#include    "../../../inc/fileFormat/model/gltf/FEFormatGLTFReader.hpp"
#include    "../../../inc/image/FEImageHelper.hpp"
#include    "../../../core/graphic/FETextureHelper.hpp"

using   namespace   FE;

USING_PLUGIN(rs_vulkan);
USING_PLUGIN(rs_webgpu);

namespace
{
    /// 环境 IBL 缓存(水面反射同时受环境光影响)
    TexPtr  g_envCube, g_irrCube, g_brdfLUT;
    FEScene*    g_scene =   nullptr;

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
    /// <param name="path">输出文件</param>
    /// <param name="width">宽</param>
    /// <param name="height">高</param>
    /// <param name="pixels">BGRA8 像素</param>
    /// <returns>是否保存成功</returns>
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

    /// 递归为节点树上的 PBR 材质挂接环境贴图与 transmission 场景纹理
    void    applyEnvMap(const Node& node,TexPtr env,TexPtr irradiance,TexPtr brdfLUT)
    {
        if (node == nullptr)
            return;
        if (auto mat = node->material())
        {
            if (auto pbr = mat->as<FEMaterialPBR>())
            {
                pbr->setEnvironmentMap(env,irradiance);
                pbr->setBRDFLUT(brdfLUT);
                if (g_scene && g_scene->sceneTexture())
                    pbr->setSceneTexture(g_scene->sceneTexture());
            }
        }
        for (auto& child : node->children())
            applyEnvMap(child,env,irradiance,brdfLUT);
    }

    /// 加载 HDR 环境并挂到全部 PBR 材质
    void    applyEnvironment(FEContext& ctx,const Nodes& rootNodes)
    {
        const String    hdrFile =   ctx.resourcePath() + "/data/env/Cannon_Exterior.hdr";
        ImagePtr        envImage    =   FEImageHelper::load(ctx,hdrFile.c_str());
        if (envImage == nullptr)
        {
            std::cerr << "load environment hdr failed: " << hdrFile << "\n";
            return;
        }
        g_envCube   =   FETextureHelper::createCube(ctx,*envImage,256);
        g_irrCube   =   FETextureHelper::createIrradianceCube(ctx,*envImage,32);
        if (g_brdfLUT == nullptr)
            g_brdfLUT   =   FETextureHelper::createBRDFLUT(ctx,512);
        for (auto& node : rootNodes)
            applyEnvMap(node,g_envCube,g_irrCube,g_brdfLUT);
    }
}

int main(int argc, char** argv)
{
    FEUuid  rendererId  =   RS_VULKAN;
    String  capturePath;                    /// 非空时启用自动截图并退出
    uint    captureFrames   =   40;         /// 截图前预热帧数
    bool    noReflection    =   false;      /// 关闭平面反射(生成对照基线)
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
        else if (_stricmp(arg,"--no-reflection") == 0)
            noReflection    =   true;
    }

    FEContext& ctx = FEContext::instance();
    FEScene* pScene = nullptr;

    /// ---- 视口左键拾取:单击(不拖动)选中最近节点,点空白处取消选中 ----
    /// 选中标记走引擎约定:FLAG_SELECTED 决定描边/高亮,
    /// FLAG_PROP_STATE + fireChanged 通知渲染工厂刷新实例数据
    Nodes   rootNodes;
    Node    selectedNode;
    bool    clickPending    =   false;
    real2   clickStart      =   real2(0.0);
    real    clickMoveSq     =   0.0;
    auto    applySelection  =   [&](Node node)
    {
        if (selectedNode == node)
            return;
        if (selectedNode != nullptr)
        {
            selectedNode->flags().removeFlag(FLAG_SELECTED);
            selectedNode->flags().addFlag(FENode::FLAG_PROP_STATE);
            selectedNode->fireChanged();
        }
        selectedNode    =   node;
        if (selectedNode != nullptr)
        {
            selectedNode->flags().addFlag(FLAG_SELECTED);
            selectedNode->flags().addFlag(FENode::FLAG_PROP_STATE);
            selectedNode->fireChanged();
        }
    };
    auto    pickNodeAt  =   [&](real mx,real my) -> Node
    {
        if (pScene == nullptr || pScene->camera() == nullptr)
            return  nullptr;
        /// 消息坐标为左上原点客户区像素,与 createRayFromScreen 的约定一致
        Ray     ray =   pScene->camera()->createRayFromScreen(int(mx),int(my));
        Pickups hits;
        for (auto& root : rootNodes)
        {
            if (root != nullptr)
                root->intersect(ray,hits);
        }
        FEPickup    best;
        bool        found   =   false;
        for (auto& hit : hits)
        {
            if (hit.object == nullptr)
                continue;
            if (!found || hit.time < best.time)
            {
                best    =   hit;
                found   =   true;
            }
        }
        return  found ? best.object->cast<FENode>() : nullptr;
    };

    FEApp::CreateInfo info{};
    info._width     =   1280;
    info._height    =   720;
    info._appInst   =   GetModuleHandle(nullptr);
    info._notify    =   [&](const FEMessage& msg)
    {
        if (pScene)
            pScene->onMessage(msg);
        /// 左键单击拾取:按下记录起点,抬起时位移小于 4 像素才视为点击
        const   auto    msgId   =   msg.msgId();
        if (msgId == MSG_LBUTTON_DOWN)
        {
            const   auto&   m   =   static_cast<const MsgLButtonDown&>(msg)._info;
            clickPending    =   true;
            clickStart      =   real2(m._mouse.x,m._mouse.y);
            clickMoveSq     =   0.0;
        }
        else if (msgId == MSG_MOUSE_MOVE && clickPending)
        {
            const   auto&   m   =   static_cast<const MsgMouseMove&>(msg)._info;
            const   real    dx  =   real(m._mouse.x) - clickStart.x;
            const   real    dy  =   real(m._mouse.y) - clickStart.y;
            const   real    d2  =   dx * dx + dy * dy;
            if (d2 > clickMoveSq)
                clickMoveSq =   d2;
        }
        else if (msgId == MSG_LBUTTON_UP && clickPending)
        {
            clickPending    =   false;
            const   auto&   m   =   static_cast<const MsgLButtonUp&>(msg)._info;
            if (clickMoveSq <= 16.0)
                applySelection(pickNodeAt(m._mouse.x,m._mouse.y));
        }
    };
    App app = FEAppHelper::create(ctx, info);
    if (!app) { std::cerr << "create app failed\n"; return 1; }
    ctx.setWindow(app.get());
    ctx.setWorkPath(app->path());
    ctx.setResourcePath(app->path() + "/../");

    Scene scene = new FEScene(ctx);
    pScene = scene.get();
    g_scene = scene.get();
    /// 平面反射目标为单采样,主场景保持 1x MSAA 以复用同一批管线变体
    scene->setSampleCount(1);
    if (!scene->setup(app, rendererId))
    {
        std::cerr << "scene setup failed\n";
        scene = nullptr; app->destroy(); return 1;
    }

    /// 天空与主方向光(阴影来源)
    if (scene->sky() != nullptr)
    {
        scene->sky()->setSunLightIntensity(2.0f);
        scene->sky()->setPanelVisible(false);
    }
    {
        Light mainLight;
        if (ctx.device().lights().query("main", mainLight) && mainLight)
        {
            if (auto dir = mainLight->as<FELightDir>())
            {
                dir->_color =   float3(2.0f, 2.0f, 2.0f);
                dir->_dir   =   float3(0.4f, 0.7f, 0.8f);
            }
        }
    }

    /// 加载 CarConcept:网格 + PBR/清漆/虹彩材质 + AO + transmission 玻璃
    const String gltfFile =  ctx.resourcePath() + R"(/data/model/CarConcept/CarConcept.gltf)";
    FEFileFormat fmt(".gltf", "1.0.0.0", "GLTF text Format!");
    auto reader = FEFileFormatHelper::queryReader(ctx, fmt);
    if (!reader)
    {
        std::cerr << "query gltf reader failed\n";
        scene = nullptr; app->destroy(); return 1;
    }
    auto objects = reader->readFiles({gltfFile});
    for (auto var : objects)
    {
        if (Node node = var->cast<FENode>())
            rootNodes.push_back(node);
    }
    if (rootNodes.empty())
    {
        std::cerr << "load gltf failed: " << gltfFile << "\n";
        scene = nullptr; app->destroy(); return 1;
    }
    scene->dispatchNodesToSystem(rootNodes);
    scene->addNodesToTree(rootNodes);

    /// 环境 IBL(金属漆/玻璃反射)
    applyEnvironment(ctx,rootNodes);

    /// 相机:抬高视角以同时看到车、玻璃与水面反射
    {
        auto    cam =   scene->camera();
        if (cam)
        {
            cam->setEye   (real3(3.4, 1.9, 4.4));
            cam->setTarget(real3(0.6, 0.65, 1.5));
            cam->setUp    (real3(0.0, 1.0, 0.0));
            cam->setNear(0.1f);
            cam->setFar (200.0f);
            cam->updatePerspective();
        }
    }

    /// ===== 水面:开启平面反射趟,创建水面节点(Vulkan 专用)=====
    const   real    planeY  =   real(-0.03);
    if (rendererId == RS_VULKAN)
    {
        /// --no-reflection:只创建水色基线,不录制反射趟,水面绑定黑纹理
        if (!noReflection)
            scene->setPlanarReflectionEnabled(true);
        if (auto refl = scene->planarReflection())
            refl->setPlaneHeight(planeY);

        /// xoy 平面绕 X 轴 -90° 后成为 xz 水平面,法线朝 +Y
        FEGeometryPlane geo(ctx);
        geo.param()._width  =   40.0f;
        geo.param()._height =   40.0f;
        geo.param()._wSegs  =   16;
        geo.param()._hSegs  =   16;
        Attrs attrs =   {
            FEAttribute(IS_VERTEX_POS,       FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_NOR,       FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_TEXCOORD0, FMT_R32G32_FLOAT),
        };
        Mesh waterMesh = geo.triangular(attrs);
        if (waterMesh != nullptr)
        {
            Node waterNode = new FENode(ctx);
            waterNode->setMesh(waterMesh);

            FEMaterialWater* waterMat = new FEMaterialWater(ctx);
            if (!noReflection)
            {
                if (auto refl = scene->planarReflection())
                    waterMat->setReflectionTexture(refl->texture());
            }
            /// 偏青的深水 + 浅水色
            waterMat->data()._shallow   =   float4(0.08f,0.30f,0.36f,0.78f);
            waterMat->data()._deep      =   float4(0.01f,0.05f,0.09f,0.7f);
            waterMat->submit();
            waterNode->setMaterial(waterMat);

            waterNode->setLocalRotation(quatr(glm::radians(real3(-90.0,0.0,0.0))));
            waterNode->setLocalTranslation(real3(0.0,double(planeY),1.0));
            waterNode->makeDirty();
            waterNode->update();

            scene->dispatchNodesToSystem({waterNode});
            scene->addNodesToTree({waterNode});
        }
        else
        {
            std::cerr << "create water mesh failed\n";
        }
    }
    else
    {
        std::cout << "planar reflection / water is Vulkan-only, skipped on WebGPU\n";
    }

    scene->showGrid(false);
    scene->setClearColor(float4(0.62f,0.70f,0.78f,1.0f));

    std::cout << "carconcept water test ready: shadow(CSM) + AO + planar reflection + PBR + transmission\n";
    std::cout << "left click a model part to show selection outline, click empty space to clear\n";
    std::cout << "press Esc to close\n";

    app->messageBus().subscribe(MSG_CLOSE,[&](const FEMessage&)
    {
        g_envCube   =   nullptr;
        g_irrCube   =   nullptr;
        g_brdfLUT   =   nullptr;
        /// 先释放选中节点引用,避免材质/节点在设备销毁后才析构
        selectedNode    =   nullptr;
        rootNodes.clear();
        objects.clear();
        reader      =   nullptr;
    });

    /// ===== 自动化截图(配合 verify_water_reflection.ps1 做视觉验证)=====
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
                    /// 在场景 onFrameStart 之前登记回读,下帧开始读上一帧结果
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
