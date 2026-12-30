/// tool.viewer
/// 通用模型/场景浏览器:
///   1. 命令行(FECmdLine.hpp)传入模型文件(.gltf/.glb/.fbx)或场景工程文件(.fepj),启动后直接显示
///   2. 鼠标左键环绕、右键平移、滚轮缩放(由场景内置 FESceneBrowse 处理)
///   3. 只读模型树:左侧停靠面板(垂直占满、可隐藏/显示),浏览层级、按名查找、
///      单击高亮节点、双击把相机定位到该节点
///   4. 快捷键:F 重新构图 / R 复位 / E 切换 HDR 环境 / G 显示隐藏网格 / M 显示隐藏模型树
///   5. --register / --unregister 把 .fepj 关联到本程序(HKCU,无需管理员权限),
///      关联后双击 .fepj 即用 tool.viewer 打开
/// 用法:
///   tool.viewer.exe [model.gltf|model.glb|scene.fepj] [--vulkan|--webgpu]
///                   [--msaa 1|2|4|8] [--env <name|path>] [--bg r,g,b] [--grid] [--keep-camera]
///                   [--model-tree 0|1]
///   文件可省略:省略时启动空场景(网格/环境/模型树仍可用)
///   tool.viewer.exe --3dtile <tileset.json|目录>
///   tool.viewer.exe --register
///   tool.viewer.exe --unregister

#include    <iostream>
#include    <string>
#include    <vector>
#include    <algorithm>
#include    <cstdio>
#include    <cstring>
#include    <filesystem>
#include    <chrono>
#include    <unordered_map>

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/FEFileFormatRegistry.hpp"
#include    "../../../inc/FEAppHelper.hpp"
#include    "../../../inc/graphic/FEScene.h"
#include    "../../../inc/graphic/FEEnvironment.hpp"
#include    "../../../inc/graphic/FELightDir.h"
#include    "../../../inc/FEFileFormatHelper.hpp"
#include    "../../../inc/animation/FEAnimationSys.hpp"
#include    "../../../inc/fileFormat/model/fbx/FEFormatFBXReader.hpp"
#include    "../../inc/skin/asset/FESkin.hpp"
#include    "../../../inc/mesh/FEMeshOptimizer.hpp"
#include    "../../../inc/fileFormat/model/tiles/FEFormatTilesReader.hpp"
#include    "../../../inc/fileFormat/model/tiles/FETilesLod.hpp"

#include    "FEViewerPlatform.hpp"
#include    "FEViewerUi.hpp"
#include    "../../../inc/FETaskMgr.hpp"
#include    "../../../inc/graphic/FEProgressBar.hpp"
#include    "../../../inc/material/FEMaterialPBR.hpp"
#include    "../../../inc/component/FESkyComponent.hpp"
#include    "../../inc/image/FEImageHelper.hpp"
#include    "../../../core/graphic/FETextureHelper.hpp"
#include    "../../inc/FECmdLine.hpp"

using   namespace   FE;

USING_PLUGIN(rs_vulkan);
USING_PLUGIN(rs_webgpu);

namespace
{
    /// 可切换的 HDR 环境(bin/data/env 下)
    struct  EnvEntry
    {
        const char* name;
        const char* file;
    };
    const   EnvEntry    kEnvs[] =
    {
        { "pisa",            "/data/env/pisa.hdr"            },
        { "Cannon_Exterior", "/data/env/Cannon_Exterior.hdr" },
        { "Colorful_Studio", "/data/env/Colorful_Studio.hdr" },
    };
    constexpr int   kEnvCount   =   int(sizeof(kEnvs) / sizeof(kEnvs[0]));

    struct  ViewerOptions
    {
        String  _file;
        /// 附加动作文件:与主模型使用同一读取器批量导入(FBX 独立动作按骨骼名合并)
        Strings _actionFiles;
        FEUuid  _rendererId =   RS_VULKAN;
        uint    _sampleCount    =   2;
        String  _env            =   "Cannon_Exterior";
        float4  _clearColor     =   float4(0.22f, 0.22f, 0.22f, 1.0f);
        bool    _showGrid       =   true;
        /// 打开模型后是否自动按包围盒构图(false 时沿用配置里恢复的相机)
        bool    _autoFrame      =   true;
        /// 只读模型树面板(浏览/查找/双击定位),默认开启
        bool    _showModelTree  =   true;
        bool    _regAssociation =   false;
        bool    _unregAssociation   =   false;
        bool    _help           =   false;
        /// 倾斜摄影 3D Tiles 模式:文件为 tileset.json 或数据集目录
        bool    _tilesMode      =   false;
        String  _tilesPath;
        /// 3D Tiles 加载选项(未设置时与旧流程一致)
        String  _tilesFormat;
        int     _tilesMip           =   -1;
        bool    _tilesFingerprint   =   true;
        /// 轨道巡检:加载完成后让相机绕数据集来回扫,用于缓存复用/命中率验收
        bool    _orbit              =   false;
        /// 轨道巡检角速度(弧度/秒)
        real    _orbitSpeed         =   real(0.40);
        /// 瓦片不可见卸载阈值(秒),0 表示立即卸载
        real    _tilesUnload        =   real(0.0);
    };

    String  toLower(String text)
    {
        std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch)
        {
            return  char(std::tolower(ch));
        });
        return  text;
    }

    String  fileExtension(const String& path)
    {
        const size_t    dot =   path.find_last_of('.');
        if (dot == String::npos)
            return  String();
        return  toLower(path.substr(dot));
    }

    bool    fileExists(const String& path)
    {
        FILE*   fp  =   fopen(path.c_str(), "rb");
        if (fp == nullptr)
            return  false;
        fclose(fp);
        return  true;
    }

    /// 加载 HDR 并更新全局内建环境(镜面预滤波 cubemap + 辐照度 cubemap + BRDF LUT)。
    /// 材质默认引用内建环境,更新后由通知机制自动重绑,无需遍历节点树逐材质注入
    bool    applyEnvironment(FEContext& ctx, const String& hdrFile)
    {
        ImagePtr    envImage    =   FEImageHelper::load(ctx, hdrFile.c_str());
        if (envImage == nullptr)
        {
            std::cerr << "load environment hdr failed: " << hdrFile << "\n";
            return  false;
        }
        TexPtr  envCube =   FETextureHelper::createCube(ctx, *envImage, 256);
        if (envCube == nullptr)
        {
            std::cerr << "create environment cube failed\n";
            return  false;
        }
        TexPtr  irrCube =   FETextureHelper::createIrradianceCube(ctx, *envImage, 32);
        if (irrCube == nullptr)
        {
            std::cerr << "create irradiance cube failed\n";
            return  false;
        }
        /// BRDF LUT 与环境无关,全局只生成一次
        TexPtr  brdfLUT =   ctx.environment().brdfLUT();
        if (brdfLUT == nullptr)
        {
            brdfLUT =   FETextureHelper::createBRDFLUT(ctx, 512);
            if (brdfLUT == nullptr)
            {
                std::cerr << "create brdf lut failed\n";
                return  false;
            }
        }
        /// 替换内建环境:广播后所有引用它的 PBR 材质自动重绑
        ctx.environment().set(envCube, irrCube, brdfLUT);
        return  true;
    }

    aabb3dr computeAabb(const Nodes& rootNodes)
    {
        aabb3dr box;
        for (auto& node : rootNodes)
        {
            if (node == nullptr)
                continue;
            box.merge(node->globalAabb());
        }
        return  box;
    }

    /// FBX 读取器统一转换为 Z-up;glTF 等场景仍使用 Y-up。
    /// 不能只按包围盒最长边猜测,横躺或宽扁模型会得到错误朝向。
    bool    sceneIsZUp(const Nodes& rootNodes)
    {
        for (const auto& root : rootNodes)
        {
            if (root != nullptr && String(root->name()) == "FBX_Axis")
                return  true;
        }
        return  false;
    }

    /// 把相机对准给定世界空间包围盒,并把场景锚点放到包围盒中心。
    /// 整模型构图与模型树双击定位共用这一路径。
    void    frameBox(FEContext& ctx, FEScene* scene, const aabb3dr& box, bool zUp)
    {
        if (scene == nullptr || !box.isFinite())
            return;
        auto    cam =   scene->camera();
        if (cam == nullptr)
            return;
        const   real3   center  =   box.center();
        const   real    radius  =   (std::max)(length(box.getSize()) * real(0.5),real(0.001));
        const   real    dist    =   radius / sin((std::max)(cam->getFov(),real(0.1)) * real(0.5)) * real(1.15);
        const   real3   up      =   zUp ? real3(0.0f,0.0f,1.0f) : real3(0.0f,1.0f,0.0f);
        const   real3   viewDir =   zUp ? real3(0.0f,-1.0f,0.0f) : real3(0.0f,0.0f,1.0f);
        cam->setEye(center + viewDir * dist);
        cam->setTarget(center);
        cam->setUp(up);
        cam->update();

        real3   size    =   box.getSize();
        real    maxDim  =   size.x > size.y ? size.x : size.y;
        if (size.z > maxDim)
            maxDim  =   size.z;
        if (maxDim <= real(0))
            maxDim  =   real(1);
        cam->setNear(maxDim * real(0.001));
        cam->setFar (maxDim * real(100));
        cam->updatePerspective();

        FEPickup    pick;
        pick.point  =   center;
        ctx.anchor().setPickup(pick);
        ctx.anchor().fireNotify();
    }

    /// 按当前模型包围盒重新构图相机。
    /// overrideBox 非空时优先使用(倾斜摄影瓦片按需加载,不能按当前已加载内容取景)
    void    frameCamera(FEContext& ctx, FEScene* scene, const Nodes& rootNodes,
                        const aabb3dr* overrideBox = nullptr)
    {
        if (scene == nullptr || rootNodes.empty())
            return;
        aabb3dr box;
        if (overrideBox != nullptr && overrideBox->isFinite())
            box =   *overrideBox;
        else
            box =   computeAabb(rootNodes);
        if (!box.isFinite())
            return;
        const   bool    zUp =   (overrideBox == nullptr) && sceneIsZUp(rootNodes);
        frameBox(ctx,scene,box,zUp);
    }

    /// <summary>
    /// 按动画片段(clip 对象)给节点上的 FEAnimation 命名, 使场景分发时按片段分组。
    /// glTF/mxml 只产出组件而没有 FEPlayback 入口对象, 组件名默认全为空,
    /// 分发后所有片段会堆进同一个播放器, 同一根骨骼被多条轨道在同一帧互相覆盖;
    /// 这里以 clip 指针为键统一命名, 分发路径会据此建立每个片段独立播放器。
    /// </summary>
    /// <param name="roots">入口节点列表</param>
    /// <returns>第一个片段的名称, 没有可分组片段时返回空串</returns>
    String  assignAnimationClipNames(const Nodes& roots)
    {
        String  firstName;
        std::unordered_map<const FEAnimClip*,String>    names;
        size_t  clipIndex   =   0;
        Nodes   stack(roots);
        while (!stack.empty())
        {
            Node    node    =   stack.back();
            stack.pop_back();
            if (node == nullptr)
                continue;
            for (auto& child : node->children())
                stack.push_back(child);
            for (auto com : node->components())
            {
                FEAnimation*    anim    =   (com == nullptr) ? nullptr : com->cast<FEAnimation>();
                if (anim == nullptr)
                    continue;
                const   AnimClip    clip    =   anim->clip();
                if (clip == nullptr)
                    continue;
                auto    itr =   names.find(clip.get());
                if (itr == names.end())
                {
                    /// 读取器已给出片段名(glTF 为"模型名_动画名")时直接沿用, 避免覆盖
                    const   String  name    =   anim->name().empty()
                                            ?   String("clip") + std::to_string(clipIndex++)
                                            :   anim->name();
                    itr =   names.emplace(clip.get(),name).first;
                }
                if (anim->name().empty())
                    anim->setName(itr->second);
                if (firstName.empty())
                    firstName   =   itr->second;
            }
        }
        return  firstName;
    }

    /// <summary>
    /// 轨道巡检驱动器(缓存复用验收用):绕数据集包围盒中心左右来回扫。
    /// 每次扫回同一视角都会重新请求同一批瓦片,从而产生缓存命中;
    /// 配合调度器定期输出的 tiles cache 指标即可验收命中率与内存上限。
    /// </summary>
    class   FECameraOrbit :public FEObject
    {
    public:
        /// <summary>
        /// 构造巡检驱动器
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="scene">所属场景</param>
        /// <param name="box">数据集包围盒</param>
        /// <param name="speed">绕行角速度(弧度/秒)</param>
        FECameraOrbit(FEContext& ctx,FEScene& scene,const aabb3dr& box,real speed)
            :FEObject(ctx),_scene(scene),_box(box),_speed(speed)  {}
        /// <summary>
        /// 每帧推进:以包围盒中心为锚点做定半径 yaw 环绕,俯角固定,
        /// 视线始终锁定锚点。绕行一周后瓦片会重新进入视锥,
        /// 从而命中"离开视野满 8 秒被卸载进缓存"的内容。
        /// </summary>
        void    tick()
        {
            auto    cam =   _scene.camera();
            if  (cam == nullptr || !_box.isFinite())
                return;
            if  (!_inited)
            {
                /// 环绕锚点取包围盒中心;半径只取包围球的一小部分,
                /// 否则远景会把整份数据一次性加载,缓存无从复用
                _anchor =   _box.center();
                const   real    radius  =   length(_box.getSize()) * real(0.5);
                _radius =   (std::max)(radius * kCloseRatio,real(1.0));
                _inited =   true;
                std::cout << "orbit anchor=" << _anchor.x << "," << _anchor.y << "," << _anchor.z
                          << " radius=" << _radius << std::endl;
            }
            _time   +=  real(_ctx.deltaTime()) * _speed;
            /// 眼点 = 锚点 + (sin·R, R·tan(俯角), cos·R):绕锚点竖直轴旋转
            cam->setEye(_anchor + real3(std::sin(_time) * _radius,
                                        _radius * kPitch,
                                        std::cos(_time) * _radius));
            cam->setTarget(_anchor);
            cam->setUp(real3(0.0,1.0,0.0));
            cam->update();
        }
    protected:
        /// <summary>
        /// 环绕半径相对包围球半径的比例(拉近到局部区域)
        /// </summary>
        static  constexpr   real    kCloseRatio    =   real(0.30);
        /// <summary>
        /// 相机俯角正切(眼点抬高量 / 环绕半径)
        /// </summary>
        static  constexpr   real    kPitch  =   real(0.35);
    protected:
        /// <summary>
        /// 绕行角速度(弧度/秒),由命令行 --orbit-speed 指定
        /// </summary>
        real        _speed  =   real(0.40);
    protected:
        /// <summary>
        /// 所属场景(相机来源)
        /// </summary>
        FEScene&    _scene;
        /// <summary>
        /// 数据集包围盒
        /// </summary>
        aabb3dr     _box;
        /// <summary>
        /// 环绕锚点(包围盒中心)
        /// </summary>
        real3       _anchor =   real3(0.0);
        /// <summary>
        /// 环绕半径
        /// </summary>
        real        _radius =   real(1.0);
        /// <summary>
        /// 累计绕行时间
        /// </summary>
        real        _time   =   real(0.0);
        /// <summary>
        /// 是否已按包围盒初始化
        /// </summary>
        bool        _inited =   false;
    };

    void    printUsage()
    {
        std::cout
            << "tool.viewer - miniSoftRender model/scene viewer\n"
            << "\n"
            << "Usage:\n"
            << "  tool.viewer.exe [model.gltf|model.glb|model.fbx|scene.fepj] [action1.fbx ...] [options]\n"
            << "                         with no file, starts an empty scene (grid/env/model tree)\n"
            << "  tool.viewer.exe --3dtile <tileset.json|dir>   view oblique-photogrammetry 3D Tiles\n"
            << "  tool.viewer.exe --register      associate .fepj with tool.viewer (current user)\n"
            << "  tool.viewer.exe --unregister    remove the .fepj association\n"
            << "\n"
            << "Options:\n"
            << "  --vulkan | --webgpu    render backend (default: vulkan)\n"
            << "  --msaa <1|2|4|8>       MSAA sample count (default: 4)\n"
            << "  --env <name|path>      HDR environment: pisa / Cannon_Exterior /\n"
            << "                         Colorful_Studio, or a .hdr file path\n"
            << "  --bg <r,g,b>           clear color in 0..1 (default: 0.22,0.22,0.22)\n"
            << "  --grid                 show the editor grid (default: shown)\n"
            << "  --keep-camera          keep the restored camera instead of framing\n"
            << "                         the model bounding box after loading\n"
            << "  --model-tree <0|1>     read-only left-docked model tree (default: 1)\n"
            << "                         browse / search / double-click to locate node\n"
            << "  --tiles-format <fmt>   3D Tiles target texture format (e.g. BC7_UNORM)\n"
            << "  --tiles-mip <0|1>      3D Tiles mipmap: 1 CPU-generate / 0 disable\n"
            << "  --tiles-fingerprint <0|1>  3D Tiles mesh fingerprint + dedup cache\n"
            << "  --orbit                orbit the camera back and forth after load\n"
            << "                         (cache reuse / hit-rate benchmark)\n"
            << "\n"
            << "Keys:\n"
            << "  F / R  frame model        E  cycle HDR environment\n"
            << "  G      toggle grid        M  show/hide model tree dock\n"
            << "  Model tree: click select, double-click locate node\n";
    }

    /// <summary>
    /// 解析命令行(FECmdLine.hpp):第一个位置参数是要打开的文件,
    /// 其余为 --vulkan/--webgpu/--msaa/--env/--bg/--grid/--keep-camera/
    /// --model-tree/--register/--unregister 等选项
    /// </summary>
    bool    parseOptions(const Strings& args, ViewerOptions& options)
    {
        CMDLine::Parser  parser;
        parser.add("help",      'h', "print this message");
        parser.add("vulkan",     0,  "use Vulkan backend (default)");
        parser.add("webgpu",     0,  "use WebGPU backend");
        parser.add("msaa",       0,  "MSAA sample count: 1|2|4|8", false, uint(4),
                   CMDLine::oneof<uint>(1, 2, 4, 8));
        parser.add("env",        0,  "HDR environment: pisa / Cannon_Exterior / Colorful_Studio / .hdr path",
                   false, String("Cannon_Exterior"));
        parser.add("bg",         0,  "clear color as r,g,b in 0..1", false, String("0.22,0.22,0.22"));
        parser.add("grid",       0,  "show the editor grid (default)");
        parser.add("keep-camera", 0, "keep the restored camera instead of framing the model bounds after loading");
        parser.add("model-tree",  0,  "show read-only model tree: 1 on / 0 off (default 1)",
                   false, int(1), CMDLine::oneof<int>(0, 1));
        parser.add("register",   0,  "associate .fepj with tool.viewer (current user)");
        parser.add("unregister", 0,  "remove the .fepj association");
        parser.add("3dtile",     0,  "view a 3D Tiles dataset (tileset.json or dataset directory)",
                   false, String());
        parser.add("tiles-format", 0, "3D Tiles target texture format, e.g. BC7_UNORM",
                   false, String());
        parser.add("tiles-mip",  0,  "3D Tiles mipmap: 1 generate on CPU / 0 disable",
                   false, int(-1), CMDLine::oneof<int>(-1, 0, 1));
        parser.add("tiles-fingerprint", 0, "3D Tiles mesh fingerprint: 1 on / 0 off",
                   false, int(1), CMDLine::oneof<int>(0, 1));
        parser.add("orbit",      0,  "orbit the camera back and forth after load (cache reuse benchmark)");
        parser.add("orbit-speed",0,  "orbit angular speed in rad/s (default 0.40)",
                   false, float(0.40));
        parser.add("tiles-unload",0, "seconds a tile survives after leaving view, 0 = unload immediately (default 0)",
                   false, float(0.0));
        /// 解析器约定第 0 个参数是程序名,这里补上
        CMDLine::Strings    cli;
        cli.reserve(args.size() + 1);
        cli.push_back("tool.viewer");
        cli.insert(cli.end(), args.begin(), args.end());
        if (!parser.parse(cli))
        {
            std::cerr << parser.error() << std::endl;
            return  false;
        }

        options._help           =   parser.exist("help");
        options._rendererId     =   parser.exist("webgpu") ? RS_WEBGPU : RS_VULKAN;
        options._sampleCount    =   parser.get<uint>("msaa");
        options._env            =   parser.get<String>("env");
        options._showGrid       =   true;
        options._autoFrame      =   !parser.exist("keep-camera");
        options._showModelTree  =   parser.get<int>("model-tree") != 0;
        options._regAssociation =   parser.exist("register");
        options._unregAssociation   =   parser.exist("unregister");
        options._tilesMode      =   parser.exist("3dtile");
        options._orbit          =   parser.exist("orbit");
        options._orbitSpeed     =   real(parser.get<float>("orbit-speed"));
        options._tilesUnload    =   real(parser.get<float>("tiles-unload"));
        if (options._tilesMode)
        {
            options._tilesPath      =   parser.get<String>("3dtile");
            options._tilesFormat    =   parser.get<String>("tiles-format");
            options._tilesMip       =   parser.get<int>("tiles-mip");
            options._tilesFingerprint   =   parser.get<int>("tiles-fingerprint") != 0;
        }

        /// 背景色:文本 r,g,b 转换失败时沿用默认值
        float   r =   0.22f, g =   0.22f, b =   0.22f;
        if (sscanf_s(parser.get<String>("bg").c_str(), "%f,%f,%f", &r, &g, &b) == 3)
            options._clearColor =   float4(r, g, b, 1.0f);

        /// 第一个位置参数是主模型,其余位置参数作为同格式动作文件
        const   auto&   rest    =   parser.rest();
        if (!rest.empty())
        {
            options._file   =   rest.front();
            options._actionFiles.assign(rest.begin() + 1,rest.end());
        }

        /// 解析成功即可继续:主模型文件可省略,省略时启动空场景浏览
        return  true;
    }
}

int main(int argc, char** argv)
{
    /// 命令行参数:Windows 下由平台服务用宽字符命令行转换,避免中文路径丢失
    Strings args    =   FE::FEViewerPlatform::commandLineArgs(argc,argv);

    ViewerOptions   options;
    if (!parseOptions(args, options))
    {
        printUsage();
        return  1;
    }
    if (options._help)
    {
        printUsage();
        return  0;
    }
    if (options._regAssociation || options._unregAssociation)
    {
        const   bool    install =   options._regAssociation;
        if (!FE::FEViewerPlatform::setFepjAssociation(install))
        {
            std::cerr << "file association is only supported on Windows\n";
            return  1;
        }
        if (install)
            std::cout << ".fepj association registered for tool.viewer\n";
        else
            std::cout << ".fepj association removed\n";
        return  0;
    }
    if (options._tilesMode && options._tilesPath.empty())
    {
        std::cerr << "--3dtile requires a tileset.json path or dataset directory\n";
        printUsage();
        return  1;
    }

    /// 命令行参数是 UTF-8(来自 CommandLineToArgvW),转成本机窄编码后统一使用
    options._file   =   std::filesystem::u8path(options._file).string();
    for (auto& actionFile : options._actionFiles)
        actionFile  =   std::filesystem::u8path(actionFile).string();
    if (options._tilesMode)
    {
        /// 倾斜摄影命令:既支持直接给 tileset.json, 也支持给数据集目录
        options._file   =   std::filesystem::u8path(options._tilesPath).string();
        std::error_code ec;
        if (std::filesystem::is_directory(options._file,ec))
            options._file   +=  "/tileset.json";
    }

    String      extension   =   fileExtension(options._file);
    /// 支持哪些格式由注册表决定,不在调用方写死扩展名
    FEContext&  ctx         =   FEContext::instance();
    FEFileFormatRegistry    formats(ctx);
    const   FEFileFormat*   fmt =   nullptr;
    /// 文件为空时启动空场景浏览,只校验非空文件
    if (!options._file.empty())
    {
        if (!options._tilesMode)
        {
            fmt =   formats.reader(extension);
            if (fmt == nullptr)
            {
                std::cerr << "unsupported file type: " << options._file << "\n"
                          << "supported: " << formats.readerExtensionsText() << "\n";
                return  1;
            }
        }
        if (!fileExists(options._file))
        {
            std::cerr << "file not found: " << options._file << "\n";
            return  1;
        }
    }

    Scene       scene      =   nullptr;
    Nodes       rootNodes;
    /// 倾斜摄影数据集整体包围盒:瓦片按需加载,取景不能只依赖当前已加载内容
    aabb3dr     tilesBounds;
    bool        tilesBoundsValid    =   false;
    PrgBar      loadBar     =   nullptr;
    String      envFile;
    int         envIndex    =   -1;
    for (int i = 0; i < kEnvCount; ++i)
    {
        if (_stricmp(options._env.c_str(), kEnvs[i].name) == 0)
        {
            envIndex    =   i;
            break;
        }
    }

    /// ---- 视口左键拾取:单击(不拖动)选中最近节点,点空白处取消选中 ----
    /// 选中标记走引擎约定:FLAG_SELECTED 决定描边/高亮,
    /// FLAG_PROP_STATE + fireChanged 通知渲染工厂刷新实例数据
    Node    selectedNode;
    bool    clickPending    =   false;
    real2   clickStart      =   real2(0.0);
    real    clickMoveSq     =   0.0;
    /// 只读模型树界面(ImGui):消息被 GUI 消费时不再转发给场景浏览
    FEViewerUi  viewerUi;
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
        if (scene == nullptr)
            return  nullptr;
        /// 消息坐标为左上原点客户区像素,与 createRayFromScreen 的约定一致
        Ray     ray =   scene->camera()->createRayFromScreen(int(mx),int(my));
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
    info._notify    =   [&](const FEMessage& msg)
    {
        /// GUI 输入优先:模型树/搜索框捕获的鼠标与键盘不再交给场景浏览
        const   bool    guiBlocked  =   viewerUi.onMessage(msg);
        if (!guiBlocked && scene != nullptr)
            scene->onMessage(msg);
        /// 左键单击拾取:按下记录起点,抬起时位移小于 4 像素才视为点击
        const   auto    msgId   =   msg.msgId();
        if (msgId == MSG_LBUTTON_DOWN)
        {
            if (!guiBlocked)
            {
                const   auto&   m   =   static_cast<const MsgLButtonDown&>(msg)._info;
                clickPending    =   true;
                clickStart      =   real2(m._mouse.x,m._mouse.y);
                clickMoveSq     =   0.0;
            }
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
            if (clickMoveSq <= 16.0 && !guiBlocked)
            {
                applySelection(pickNodeAt(m._mouse.x,m._mouse.y));
                /// 视口拾取同步回模型树,保持两侧选中状态一致
                if (viewerUi.attached())
                    viewerUi.modelTree().select(selectedNode ? Object(selectedNode.get()) : Object());
            }
        }
        if (msgId != MSG_KEYDOWN || scene == nullptr || guiBlocked)
            return;
        const   auto&   key =   static_cast<const MsgKeyDown&>(msg)._info._key;
        if (key == 'F' || key == 'R')
        {
            frameCamera(ctx, scene, rootNodes,tilesBoundsValid ? &tilesBounds : nullptr);
        }
        else if (key == 'E')
        {
            envIndex    =   (envIndex + 1) % kEnvCount;
            envFile     =   ctx.resourcePath() + kEnvs[envIndex].file;
            /// IBL 生成/旧纹理释放与后台加载线程的纹理上传互斥
            FEMutex::ScopeLock  lock(ctx.device().gpuMutex());
            if (applyEnvironment(ctx, envFile))
            {
                std::cout << "environment: " << kEnvs[envIndex].name << "\n";
            }
        }
        else if (key == 'G' && scene != nullptr)
        {
            options._showGrid   =   !options._showGrid;
            scene->showGrid(options._showGrid);
        }
        else if ((key == 'M' || key == 'm') && viewerUi.attached())
        {
            viewerUi.toggleDock();
        }
    };

    App app =   FEAppHelper::create(ctx, info);
    if (!app)
    {
        std::cerr << "create app failed\n";
        return  1;
    }
    ctx.setWindow(app.get());
    ctx.setWorkPath(app->path());
    ctx.setResourcePath(app->path() + "/../");
    /// 传入命令行参数:引擎据此按应用同名规则加载/保存配置(如 tool.viewer.cfg);
    /// 缺了这一步 _settingPath 为空,退出时 FEContext::destroy 不会落盘
    ctx.setArg(argc, argv);

    scene   =   new FEScene(ctx);
    scene->setSampleCount(options._sampleCount);
    if (!scene->setup(app, options._rendererId))
    {
        std::cerr << "scene setup failed\n";
        scene   =   nullptr;
        app->destroy();
        return  1;
    }

    /// 查看器不需要天空参数面板
    if (scene->sky() != nullptr)
        scene->sky()->setPanelVisible(false);
    scene->showGrid(options._showGrid);
    scene->setClearColor(options._clearColor);

    /// 只读模型树:仅浏览/查找/双击定位;双击按节点包围盒构图,
    /// 树内选中同步回视口描边
    if (options._showModelTree && viewerUi.attach(ctx,scene.get()))
    {
        viewerUi._onTreeSelection = [&](Node node) {   applySelection(node);   };
        viewerUi.modelTree().onLocate = [&](Node node)
        {
            if (node == nullptr || scene == nullptr)
                return;
            aabb3dr box =   node->updateAabb(true);
            if (!box.isFinite())
                return;
            frameBox(ctx,scene.get(),box,sceneIsZUp(rootNodes));
            std::cout << "locate: " << (node->name() ? node->name() : "") << "\n";
        };
    }

    /// 调亮默认平行光,保证没有 IBL 的材质也可见
    {
        Light   mainLight;
        if (ctx.device().lights().query("main", mainLight) && mainLight)
        {
            auto    dir =   mainLight->as<FELightDir>();
            if (dir != nullptr)
            {
                dir->_color =   float3(2.0f, 2.0f, 2.0f);
                dir->_dir   =   float3(0.4f, 0.7f, 0.8f);
            }
        }
    }
    /// ---- 环境 HDR 路径(加载任务完成时也要用,先算好) ----
    if (envIndex >= 0)
        envFile =   ctx.resourcePath() + kEnvs[envIndex].file;
    else if (options._env.size() > 1 && (options._env[0] == '/' || options._env[1] == ':'))
        envFile =   options._env;
    else
        envFile =   ctx.resourcePath() + options._env;
    TaskMgr taskMgr =   scene->taskMgr();
    /// 释放顺序:先停工作线程(等待正在执行或等待主线程派发的任务返回),再释放 main 持有的 GPU
    /// 资源,最后场景销毁 device。stop() 之前必须关闭场景的可执行队列:完成回调可能正阻塞在
    /// sendRunable 里等主线程执行,不丢弃挂起项的话 join 会互相等待
    app->messageBus().subscribe(MSG_CLOSE, [&](const FEMessage&)
    {
        /// ImGui 后端持有 device 引用,必须先于场景释放 device 销毁
        viewerUi.detach();
        scene->closeRunables();
        taskMgr->stop();
        if (loadBar != nullptr)
        {
            loadBar->bindProgress(nullptr);
            loadBar->setVisible(false);
            /// 必须在这里释放:进度条的字体图集纹理由本引用最后持有,
            /// 若拖到 main 结束才释放,设备已销毁,纹理析构会访问空设备
            loadBar =   nullptr;
        }
        rootNodes.clear();
    });

    /// ---- 空场景启动:没有加载回调,环境在这里直接应用一次 ----
    if (options._file.empty())
    {
        FEMutex::ScopeLock  lock(ctx.device().gpuMutex());
        applyEnvironment(ctx,envFile);
        std::cout << "tool.viewer ready: (empty scene)\n"
                  << "LButton orbit / RButton pan / Wheel zoom, E environment, G grid\n"
                  << (viewerUi.attached()
                      ? "model tree dock: M or « to hide/show, click select, double-click locate\n"
                      : "");
        FEContext::instance().log().infor("viewer: ready (empty scene)");
    }

    /// ---- 打开模型或工程:格式由注册表按扩展名提供,统一走读取器加载 ----
    if (!options._file.empty())
    {
        /// 引擎文件接口按本机窄编码解释文件名(已在上方统一转换)
        Strings files       =   { options._file };
        files.insert(files.end(),options._actionFiles.begin(),options._actionFiles.end());
        /// 主线程先取好 reader:倾斜摄影命令直接实例化专属读取器,其余按扩展名查询
        FEFileFormatHelper::Reader  reader;
        if (options._tilesMode)
        {
            /// 倾斜摄影加载选项:默认值与旧流程一致,仅显式传参时改变行为
            auto*   tilesReader =   new FEFormatTilesReader(ctx);
            FEFormatTilesReader::LoadOptions    loadOptions;
            loadOptions._targetFormat       =   options._tilesFormat;
            loadOptions._generateMipmaps    =   options._tilesMip;
            loadOptions._meshFingerprint    =   options._tilesFingerprint;
            tilesReader->setLoadOptions(loadOptions);
            reader  =   tilesReader;
        }
        else
            reader  =   FEFileFormatHelper::queryReader(ctx, *fmt);
        /// reader 本身就是任务(FEStreamReader:FETask):直接提交,
        /// 取消标志与读取循环在同一对象上,任务取消后读取循环立即停止;
        /// 进度条直接轮询 reader 的进度(reader 每阶段上报)
        if (reader == nullptr)
        {
            std::cerr << "no reader for: " << options._file << "\n";
        }
        else
        {
        Task    loadTask    =   reader.get();
        loadTask->reset();

        loadTask->setName("LoadModel");
        loadTask->setParam(TBReadFiles,files);
        /// 进度条:场景创建时已建好(常驻、默认隐藏),这里按接口取回后启用
        loadBar =   scene->progressBar();
        if (loadBar != nullptr)
        {
            loadBar->setVisible(true);
            loadBar->bindProgress(reader.get());
        }
        /// 工作线程:完成回调只做投递,真正的落地动作在主线程执行
        loadTask->setFinish([&](FETask& task)
        {
            QueueItems  items;
            QueueItem   item    =   new FEQueueItem();
            item->_runable  +=  [&]
            {
                /// 加载结束(成功或失败)立即隐藏进度条并解除引用
                if (loadBar != nullptr)
                {
                    loadBar->bindProgress(nullptr);
                    loadBar->setVisible(false);
                }
                if (task.code() < 0 || task.objects().empty())
                {
                    std::cerr << "load model failed: " << options._file << "\n";
                    return;
                }
                /// 读取器返回的根对象:节点进场景,播放器(fepj)登记回动画系统
                Playback    firstPlayback;
                if (auto fbxReader = task.cast<FEFormatFBXReader>())
                {
                    for (const auto& playback : fbxReader->playbacks())
                    {
                        if (playback == nullptr)
                            continue;
                        if (auto sys = scene->animationSystem())
                            sys->addPlayback(playback);
                        if (firstPlayback == nullptr)
                            firstPlayback  =   playback;
                    }
                }
                for (auto var : task.objects())
                {
                    Node    node        =   var->cast<FENode>();
                    if (node != nullptr)
                    {
                        node->flags().addFlag(FE::FLAG_NEEDS_UPDATE);
                        node->update();
                        rootNodes.push_back(node);
                        continue;
                    }
                    auto    playback    =   var->cast<FEPlayback>();
                    if (playback != nullptr)
                    {
                        if (auto sys = scene->animationSystem())
                            sys->addPlayback(playback);
                        if (firstPlayback == nullptr)
                            firstPlayback  =   playback;
                    }
                }
                if (rootNodes.empty())
                {
                    std::cerr << "load model failed: " << options._file << "\n";
                    return;
                }
                /// 无入口播放器(glTF/mxml):给组件按片段命名, 分发时自然分组;
                /// 有入口播放器(fepj/fbx)时动画已归组, 不能再重命名打散
                String  firstClipName;
                if (firstPlayback == nullptr)
                    firstClipName   =   assignAnimationClipNames(rootNodes);
                /// 倾斜摄影:取读取器持有的逐节点工厂与 tileset 整体包围盒
                RFactory    tilesFactory;
                auto        tilesReader =   task.cast<FEFormatTilesReader>();
                if (tilesReader != nullptr)
                {
                    tilesFactory    =   tilesReader->tilesFactory();
                    aabb3dr box     =   tilesReader->bounds();
                    if (box.isFinite())
                    {
                        tilesBounds         =   box;
                        tilesBoundsValid    =   true;
                    }
                }
                if (tilesReader != nullptr)
                {
                    /// 卸载策略可由命令行覆盖,用于 A/B 对比帧耗时
                    if (TilesLod lod = tilesReader->lod())
                        lod->setUnloadSeconds(options._tilesUnload);
                    /// 瓦片内容差异大且运行期频繁增删:交给专属逐节点工厂,
                    /// 不做全量网格去重(避免打散瓦片间共享的缓冲)
                    DispatchOption  opt;
                    opt._reuseExisting  =   true;
                    if (tilesFactory != nullptr)
                        opt._factorys.emplace_back(tilesFactory);
                    scene->dispatchNodesToSystem(rootNodes,nullptr,opt);
                }
                else
                {
                    /// 去重必须在提交渲染工厂之前:重复网格共享同一份顶点/索引数据
                    /// 模型导入时开启变换匹配,识别顶点已被烘焙变换的副本
                    /// MeshDedupOption opt;
                    /// opt._matchTransform =   true;
                    /// FEMeshOptimizer::dedup(rootNodes,opt);
                    scene->dispatchNodesToSystem(rootNodes);
                }
                scene->addNodesToTree(rootNodes);
                /// 分组后的首个片段:按名字取回播放器, 复用下面统一的循环播放分支
                if (firstPlayback == nullptr && !firstClipName.empty() && scene != nullptr)
                {
                    if (auto sys = scene->animationSystem())
                    {
                        auto&   playbacks   =   sys->playbacks();
                        auto    itr         =   playbacks.find(firstClipName);
                        if (itr != playbacks.end())
                            firstPlayback   =   itr->second;
                    }
                }
                /// 自带动画或合并后的动作默认循环播放;多片段只启动第一个,
                /// 避免多个播放器在同一帧覆盖相同骨骼的变换。
                if (firstPlayback != nullptr && !firstPlayback->objects().empty())
                {
                    firstPlayback->setMode(FEPlayback::PT_Loop);
                    firstPlayback->play();
                    std::cout << "animation playing: " << firstPlayback->name()
                              << " tracks=" << firstPlayback->objects().size() << "\n";
                }
                /// 环境走全局内建服务:更新后由通知机制自动重绑,不遍历节点树
                applyEnvironment(ctx, envFile);
                /// --keep-camera 时保留从配置恢复的相机,不按包围盒重新构图
                if (options._autoFrame)
                    frameCamera(ctx, scene.get(), rootNodes,tilesBoundsValid ? &tilesBounds : nullptr);
                /// --orbit:加载完成后挂轨道巡检驱动器,往返经过同一批瓦片以产生缓存命中
                if (options._orbit && tilesBoundsValid && scene != nullptr)
                {
                    Object          orbit   =   new FECameraOrbit(ctx,*scene,tilesBounds,options._orbitSpeed);
                    FECameraOrbit*  driver  =   static_cast<FECameraOrbit*>(orbit.get());
                    scene->updateQueue().addObject(orbit,[driver](CMDPtr,FEUpdateObject&)
                    {
                        driver->tick();
                    });
                    std::cout << "orbit benchmark: sweep " << 2.0 * 0.55 * 57.29578 << " deg around dataset center\n";
                }

                std::cout << "tool.viewer ready: " << options._file << "\n"
                          << "LButton orbit / RButton pan / Wheel zoom, F frame, E environment, G grid\n"
                          << (viewerUi.attached()
                              ? "model tree dock: M or « to hide/show, click select, double-click locate\n"
                              : "");
                FEContext::instance().log().infor("viewer: ready");
            };
            items.emplace_back(item);
            /// 主线程执行并等待完成:投递项在场景帧首、设备锁内执行,可直接操作场景与 GPU
            scene->sendRunable(std::move(items));
        });
        /// 执行体抛异常:与失败结果走同样的收尾,避免进度条永远停在加载状态
        loadTask->setFail([&](FETask&)
        {
            QueueItems  items;
            QueueItem   item    =   new FEQueueItem();
            item->_runable  +=  [&]
            {
                if (loadBar != nullptr)
                {
                    loadBar->bindProgress(nullptr);
                    loadBar->setVisible(false);
                }
                std::cerr << "load model failed(exception): " << options._file << "\n";
            };
            items.emplace_back(item);
            scene->sendRunable(std::move(items));
        });
        if (!taskMgr->addTask(loadTask))
            std::cout << "submit failed: task manager stopped or queue full\n";
        else
            std::cout << "loading: " << options._file << "\n";
        }
    }

    app->run();
    /// 兜底:未走 MSG_CLOSE 时也先释放 ImGui 后端,再停工作线程与场景
    viewerUi.detach();
    if (scene != nullptr)
        scene->closeRunables();
    taskMgr->stop();

    scene   =   nullptr;
    app->destroy();
    return  0;
}
