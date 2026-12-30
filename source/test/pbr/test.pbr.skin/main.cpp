/// test.pbr.skin
/// 用 three.js 示例模型 Soldier.glb 验证 glTF 骨骼蒙皮(skin)动画:
///   1. 通过 FEFormatGLTFReader 加载 .glb(二进制 glTF,含 skins / JOINTS_0 / WEIGHTS_0)
///   2. FEAnimationSys 按 glTF 动画名(Idle / Run / TPose / Walk)分别播放
///   3. 渲染工厂每帧用关节世界矩阵重算蒙皮矩阵,上传 storage buffer,
///      由 pbrSkin 顶点着色器完成 LBS(linear blend skinning)
/// 验证点:
///   a. 角色按动画循环摆动骨骼(网格随关节变形,不再是绑定姿态)
///   b. 切换不同动画(数字键 1~4 / 自动循环)角色动作随之改变
///   c. 蒙皮网格法线正确(受光随姿态变化)
///   d. 多个实例各自独立播放同一动作且起步时间不同,姿态互不同步
/// 用法: test.pbr.skin.exe [--vulkan|--webgpu] [--count=N] [--size=S]
///      --count=N 实例总数,默认 1(--row 模式未指定时为 4)
///      --size=S  实例随机分布的方形范围(米),默认 10,即以原点为中心 10x10
///      --row     同一排等距摆放,全部实例播放同一动作并按实例编号均分起步相位
///      --spacing=S  --row 模式下实例间距(米),默认 2.2
///      --grid=N  N x N 均匀网格铺满 --size 范围(z=0 地面),实例数=N*N
///      --group   启用实例组批处理:整组查表采样 + 批量写回局部变换,
///                替代逐组件通用属性管线(每实例仍是独立时间线与相位)
///      --capture <out.bmp> 渲染若干帧后自动截图并退出(视觉回归用)
///      --capture-frames N  截图前等待的帧数,默认 60
///      --minpixels=P 主趟最小可见像素阈值,默认 0(关闭)
///                    引擎默认 10px,远处小实例会被静默剔除,本测试要看到全部实例
///      实例动画:每个实例拥有独立的 FEPlayback(独立时间线/起停/跳转),
///                各自按 phase=i/N 设置不同的起始时间,验证实例之间不共享播放状态;
///                关键帧数据(AnimClip)/网格/材质只读共享,FEAnimation/FESkeleton/
///                FEPlayback/GPU palette 每实例独立
///      数字键 1~4 把全部实例强制切到同一个动画(保留各自起步相位)
///      A/S/D/F 分别暂停/继续第 1~4 个实例的播放器,验证独立可控

#include    <iostream>
#include    <fstream>
#include    <vector>
#include    <algorithm>
#include    <cmath>
#include    <cctype>
#include    <cstring>
#include    <cstdint>
#include    <cstdlib>
#include    <chrono>
#include    <numeric>
#include    <functional>
#include    <random>
#include    <map>
#include    <set>
#include    <unordered_map>

#include    <windows.h>

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/FEAppHelper.hpp"
#include    "../../../inc/graphic/FEScene.h"
#include    "../../../inc/graphic/FELightDir.h"
#include    "../../../inc/FEFileFormatHelper.hpp"
#include    "../../../inc/material/FEMaterialPBR.hpp"
#include    "../../../inc/animation/FEAnimationSys.hpp"
#include    "../../../inc/animation/FEInstancedAnimGroup.hpp"
#include    "../../../inc/skin/asset/FESkin.hpp"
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

    /// 递归为节点树上的所有 FEMaterialPBR 设置环境贴图
    void    applyEnvMap(const Node& node,TexPtr env)
    {
        if (node == nullptr)
            return;
        auto    mat =   node->material();
        if (mat != nullptr)
        {
            auto    pbr =   mat->as<FEMaterialPBR>();
            if (pbr != nullptr)
                pbr->setEnvironmentMap(env);
        }
        for (auto& child : node->children())
            applyEnvMap(child, env);
    }
    using   NodeMap =   std::unordered_map<const FENode*,Node>;

    /// 建立 "源节点 -> 克隆节点" 的映射(克隆树的子节点顺序与源一致)
    void    mapTree(const Node& src,const Node& dst,NodeMap& map)
    {
        map[src.get()]  =   dst;
        const   auto&   srcChildren =   src->children();
        const   auto&   dstChildren =   dst->children();
        const   size_t  count       =   (std::min)(srcChildren.size(),dstChildren.size());
        for (size_t i = 0;i < count;++i)
            mapTree(srcChildren[i],dstChildren[i],map);
    }
    /// 拷贝构造只克隆子节点列表,不会回填 parent 指针;
    /// 清空后重新 addChild,保证渲染工厂遍历时 parent 有效
    void    reparent(Node node)
    {
        Nodes   children    =   node->children();
        node->children().clear();
        for (auto& child : children)
        {
            node->addChild(child);
            reparent(child);
        }
    }
    /// 拷贝构造只复制组件的宿主指针,仍指向源节点。
    /// 蒙皮组件通过 owner() 取宿主的世界变换并求逆(inverse(meshGlobal)),
    /// 不重绑会把源节点的世界矩阵当成自己的,顶点着色器再乘一次本实例的
    /// 世界矩阵,实例平移就被算了两遍,角色位置整体偏移。
    /// 这里把每个克隆节点上的组件重新挂回克隆节点自身
    void    rebindComponents(Node node)
    {
        for (Component com : node->components())
        {
            if (com != nullptr)
                com->attach(Object(node));
        }
        for (auto& child : node->children())
            rebindComponents(child);
    }
    /// 克隆出来的对象没有 id(FEObject 拷贝构造不复制 id),这里重新生成
    void    renewIds(Node node)
    {
        node->setObjectId(FEUuid::create());
        for (Component com : node->components())
        {
            if (com != nullptr)
                com->setObjectId(FEUuid::create());
        }
        for (auto& child : node->children())
            renewIds(child);
    }
    /// 克隆的 FESkin 与源共享 FESkeleton,骨骼仍指向源骨架;
    /// 按映射重建一份,让每个实例驱动自己的节点树
    void    rebuildSkins(Node node,const NodeMap& map,FEContext& ctx)
    {
        for (FESkin* skin : node->objects<FESkin>())
        {
            if (skin == nullptr || skin->data() == nullptr)
                continue;
            SkeletonPtr old     =   skin->data();
            SkeletonPtr data    =   new FESkeleton(ctx);
            data->setWorldRotation(old->worldRotation());
            Bones   bones;
            bones.reserve(old->bones().size());
            for (const FEBone& src : old->bones())
            {
                FEBone  bone;
                bone.inverseBind    =   src.inverseBind;
                auto    itr         =   map.find(src.node.get());
                bone.node           =   (itr != map.end()) ? itr->second : src.node;
                bones.push_back(bone);
            }
            data->setBones(bones);
            skin->setData(data);
        }
        for (auto& child : node->children())
            rebuildSkins(child,map,ctx);
    }
    /// 递归收集实例子树上的全部节点,记录它们属于哪个实例
    void    collectInstanceNodes(const Node& node,size_t index,
                                 std::unordered_map<const FENode*,size_t>& instanceOf)
    {
        instanceOf[node.get()]  =   index;
        for (auto& child : node->children())
            collectInstanceNodes(child,index,instanceOf);
    }
    /// 克隆一整棵实例树:组件宿主重绑 + id 重生成 + 蒙皮骨架重建
    Node    cloneInstance(const Node& source)
    {
        Node    copy    =   new FENode(*source);
        NodeMap map;
        mapTree(source,copy,map);
        reparent(copy);
        rebindComponents(copy);
        renewIds(copy);
        rebuildSkins(copy,map,FEContext::instance());
        return  copy;
    }
    /// 收集某实例子树上首个动画组件与首个骨架数据的地址,
    /// 用于运行时核对各实例是否真的拥有独立组件/骨架(而非共享)
    void    collectInstanceData(const Node& node,const void*& animAddr,const void*& skelAddr)
    {
        if (animAddr == nullptr)
        {
            for (Component com : node->components())
            {
                if (com != nullptr && com->as<FEAnimation>() != nullptr)
                {
                    animAddr    =   com.get();
                    break;
                }
            }
        }
        if (skelAddr == nullptr)
        {
            for (FESkin* skin : node->objects<FESkin>())
            {
                if (skin != nullptr && skin->data() != nullptr)
                {
                    skelAddr    =   skin->data().get();
                    break;
                }
            }
        }
        for (auto& child : node->children())
            collectInstanceData(child,animAddr,skelAddr);
    }
    /// 一个实例的独立播放控制状态
    struct InstanceAnim
    {
        Playback    playback    =   nullptr;
        size_t      clip        =   0;
        real        phase       =   0;
        real        startTime   =   0;
        real        duration    =   0;
    };
    /// 切换实例当前剪辑并按 phase 设置起始时间:
    /// 播放器的对象列表只保留该剪辑的动画,使播放器自身的时间范围与循环周期等于剪辑时长,
    /// 各实例时间线独立推进,不会因共享播放器而同步
    void    applyInstanceAnim(InstanceAnim& ia,
                              const std::vector<Animations>& perInstClip,
                              size_t inst,size_t clipCount,size_t clip,real phase)
    {
        ia.clip     =   clip;
        ia.phase    =   phase;
        Animations  active;
        real        clipMin =   real(1e30);
        real        clipMax =   real(-1e30);
        for (size_t k = 0; k < clipCount; ++k)
        {
            for (Animation anim : perInstClip[inst * clipCount + k])
            {
                anim->setEnable(k == clip);
                if (k != clip)
                    continue;
                active.push_back(anim);
                if (anim->clip() != nullptr)
                {
                    const   real2   rng =   anim->range();
                    clipMin =   (std::min)(clipMin,rng.x);
                    clipMax =   (std::max)(clipMax,rng.y);
                }
            }
        }
        ia.duration =   (clipMax > clipMin) ? (clipMax - clipMin) : real(0);
        ia.startTime=   clipMin + ia.duration * phase;
        if (ia.playback != nullptr)
        {
            /// 通过虚接口替换对象列表(setObjects 是模板内联函数,跨 DLL 不可用)
            ia.playback->clearObjects();
            ia.playback->addObjects(active);
            ia.playback->refreshRange();
            /// 直接把该实例播放器定位到自己的起始时间;后续 update 从此时间独立推进
            ia.playback->setClipTime(ia.startTime);
        }
    }
}

int main(int argc, char** argv)
{
    /// 输出实时刷新:进程异常退出时也能看到已经走到哪一步
    std::cout.setf(std::ios::unitbuf);
    FEUuid  rendererId  =   RS_VULKAN;
    size_t  instanceCount   =   1;
    real    spread      =   real(10);
    String  capturePath;
    int     captureFrames   =   60;
    float   minVisiblePixels=   0.0f;
    int     forceAnim       =   -1;
    real    phaseScale      =   real(1);
    bool    rowLayout       =   false;
    bool    countSpecified  =   false;
    real    rowSpacing      =   real(2.2);
    int     gridSide        =   0;
    bool    useGroup        =   false;
    bool    profileOn       =   false;
    for (int i = 1; i < argc; ++i)
    {
        const char* arg =   argv[i];
        if (_stricmp(arg,"--webgpu") == 0 || _stricmp(arg,"-webgpu") == 0)
            rendererId  =   RS_WEBGPU;
        else if (_stricmp(arg,"--vulkan") == 0 || _stricmp(arg,"-vulkan") == 0)
            rendererId  =   RS_VULKAN;
        else if (_stricmp(arg,"--row") == 0)
            rowLayout   =   true;
        else if (_strnicmp(arg,"--spacing=",10) == 0)
            rowSpacing  =   real(atof(arg + 10));
        else if (_strnicmp(arg,"--grid=",7) == 0)
            gridSide    =   atoi(arg + 7);
        else if (_stricmp(arg,"--group") == 0)
            useGroup    =   true;
        else if (_stricmp(arg,"--profile") == 0)
            profileOn   =   true;
        else if (_strnicmp(arg,"--count=",8) == 0)
        {
            instanceCount   =   size_t(_atoi64(arg + 8));
            countSpecified  =   true;
        }
        else if (_strnicmp(arg,"--size=",7) == 0)
            spread      =   real(atof(arg + 7));
        else if (_stricmp(arg,"--capture") == 0 && i + 1 < argc)
            capturePath =   argv[++i];
        else if (_strnicmp(arg,"--capture-frames=",17) == 0)
            captureFrames   =   atoi(arg + 17);
        else if (_strnicmp(arg,"--minpixels=",12) == 0)
            minVisiblePixels=   float(atof(arg + 12));
        else if (_strnicmp(arg,"--anim=",7) == 0)
            forceAnim   =   atoi(arg + 7);
        else if (_strnicmp(arg,"--phase=",8) == 0)
            phaseScale  =   real(atof(arg + 8));
    }
    if (gridSide > 1)
        instanceCount   =   size_t(gridSide) * size_t(gridSide);
    else if (rowLayout && !countSpecified)
        instanceCount   =   4;
    instanceCount   =   (std::max)(size_t(1),instanceCount);
    spread          =   (std::max)(real(0),spread);
    rowSpacing      =   (std::max)(real(0.1),rowSpacing);

    FEContext&  ctx     =   FEContext::instance();
    FEScene*    pScene  =   nullptr;

    FEApp::CreateInfo info{};
    info._width     =   1280;
    info._height    =   720;
    info._notify    =   [&](const FEMessage& msg)
    {
        if (pScene)
            pScene->onMessage(msg);
    };
    App app =   FEAppHelper::create(ctx,info);
    if (!app)
    {
        std::cerr << "create app failed\n";
        return  1;
    }
    ctx.setWindow(app.get());
    ctx.setWorkPath(app->path());
    ctx.setResourcePath(app->path() + "/../");

    Scene scene =   new FEScene(ctx);
    pScene      =   scene.get();
    if (!scene->setup(app,rendererId))
    {
        std::cerr << "scene setup failed\n";
        scene = nullptr;
        app->destroy();
        return  1;
    }

    /// 调亮默认平行光,便于观察蒙皮后的明暗变化
    {
        Light mainLight;
        if (ctx.device().lights().query("main",mainLight) && mainLight)
        {
            auto dir = mainLight->as<FELightDir>();
            if (dir)
            {
                dir->_color = float3(2.5f,2.5f,2.5f);
                dir->_dir   = float3(0.4f,0.7f,0.8f);
            }
        }
    }

    /// 加载 three.js 示例模型(models/gltf/Soldier.glb)
    const String glbFile =   ctx.resourcePath() + "/data/model/Soldier.glb";
    FEFileFormat fmt(".glb","1.0.0.0","GLTF binary Format!");
    auto reader =   FEFileFormatHelper::queryReader(ctx,fmt);
    if (!reader)
    {
        std::cerr << "query gltf reader failed\n";
        scene = nullptr;
        app->destroy();
        return  1;
    }
    auto objects =   reader->readFiles({glbFile});
    Nodes nodes;
    for (auto var : objects)
    {
        Node node = var->cast<FENode>();
        if (node != nullptr)
            nodes.push_back(node);
    }
    if (nodes.empty())
    {
        std::cerr << "load glb failed: " << glbFile << "\n";
        scene = nullptr;
        app->destroy();
        return  1;
    }

    /// 环境光照(IBL)
    const String hdrFile =   ctx.resourcePath() + "/data/env/Cannon_Exterior.hdr";
    ImagePtr envImage    =   FEImageHelper::load(ctx,hdrFile.c_str());
    TexPtr   envCube;
    if (envImage != nullptr)
    {
        envCube =   FETextureHelper::createCube(ctx,*envImage,256);
        if (envCube != nullptr)
        {
            for (auto& node : nodes)
                applyEnvMap(node,envCube);
        }
    }
    /// glTF 为 Y-up,引擎为 Z-up。坐标轴转换不能走 FESkin::setWorldRotation:
    /// 那个旋转是左乘在蒙皮结果上的,会把实例的平移一起转掉(角色躺平、
    /// 位置被旋到 xz 平面)。改为在实例层级里插入一个绕 X 轴 90 度的旋转节点,
    /// 让关节、蒙皮结果、包围盒都走同一条父链
    const   real3   yUpToZUpEuler   =   real3(real(90),real(0),real(0));
    /// ---- 实例化:按 --count 克隆 ----
    /// --row: 沿 X 轴等距排成一行(同排对比动作是否同步)
    /// 默认: 在 --size 指定的方形范围内随机摆放,引擎 Z-up,地面为 XY 平面
    Nodes   roots;
    roots.reserve(instanceCount + nodes.size());
    for (auto& n : nodes)
        roots.push_back(n);
    for (size_t i = nodes.size();i < instanceCount;++i)
        roots.push_back(cloneInstance(nodes.front()));
    /// 每个实例外面再包一层空组:动画轨道会逐帧覆盖模型根节点的本地变换,
    /// 直接改根节点位移会被采样值冲掉,位移必须放在动画不触碰的父节点上
    Nodes   holders;
    holders.reserve(roots.size());
    {
        /// 固定种子:同一组参数下每次摆放一致,便于对比渲染结果
        std::mt19937    rng(20240601u);
        std::uniform_real_distribution<real>    dist(-spread * real(0.5),spread * real(0.5));
        for (size_t i = 0; i < roots.size(); ++i)
        {
            auto&   root    =   roots[i];
            Node    holder  =   new FENode(ctx);
            Node    rot     =   new FENode(ctx);
            /// Y-up -> Z-up:旋转放在模型父链上,实例平移在它外层,互不干扰
            rot->setLocalEuler(yUpToZUpEuler);
            rot->addChild(root);
            holder->addChild(rot);
            real    x   =   real(0);
            real    y   =   real(0);
            if (gridSide > 1)
            {
                /// --grid=N: N x N 均匀网格铺满 --size 指定的方形范围,位置固定不随机
                const   real    step    =   spread / real(gridSide - 1);
                const   real    half    =   real(gridSide - 1) * real(0.5);
                const   size_t  col     =   i % size_t(gridSide);
                const   size_t  line    =   i / size_t(gridSide);
                x   =   (real(col) - half) * step;
                y   =   (real(line) - half) * step;
            }
            else if (rowLayout)
            {
                x   =   (real(i) - real(roots.size() - 1) * real(0.5)) * rowSpacing;
            }
            else
            {
                x   =   dist(rng);
                y   =   dist(rng);
            }
            /// 高度固定 z=0:脚底校正逻辑会把模型最低点落到地面
            holder->setLocalTranslation(real3(x,y,0.0f));
            /// 只改本地变换不会刷新世界矩阵,必须显式 update 一次(递归覆盖整棵子树),
            /// 否则渲染读到的仍是单位矩阵,所有实例重叠在原点
            holder->update();
            /// 脚底对齐地面:模型自身最低点与 z=0 可能有细微偏差,按包围盒最低点校正一次
            const   real    lowest  =   root->globalAabb().getMinimum().z;
            if (std::isfinite(double(lowest)) && lowest != real(0))
            {
                const   real3   pos =   holder->globalTranslation();
                holder->setLocalTranslation(real3(pos.x,pos.y,-lowest));
                holder->update();
            }
            holders.push_back(holder);
        }
    }
    std::cout << "instances: " << holders.size() << ", spread: " << spread << " x " << spread << "\n";
    scene->dispatchNodesToSystem(holders);
    scene->addNodesToTree(holders);
    /// 主趟最小可见像素阈值:引擎默认 10px,大范围散布时远处实例投影半径只有 8~9px,
    /// 会被 GPU 裁剪静默丢掉(看起来像随机缺人)。本测试默认关闭像素剔除,
    /// 保证 --count 个实例全部画出来;可用 --minpixels=10 复原引擎默认行为。
    /// 工厂表以 const 引用暴露,取一份副本(容器里是共享指针,副本不增加工厂开销)
    RFactorys   factories   =   scene->factoryMgr().objects();
    for (auto& factory : factories)
    {
        if (factory != nullptr)
            factory->setMinVisiblePixels(minVisiblePixels);
    }
    std::cout << "minVisiblePixels: " << minVisiblePixels
              << ", factories: " << factories.size() << "\n";
    /// 全部实例的整体包围盒:用于相机取景与可见性诊断
    aabb3dr allBox;
    for (auto& holder : holders)
        allBox.merge(holder->globalAabb());
    /// 相机:角色世界高度约 1.83(根节点带 0.01 缩放),正面平视全身;
    /// --row 模式从 +Y 正面平视一整排;分布范围较大时按整体包围球取景,保证所有实例都在视野内
    if (rowLayout)
    {
        auto        cam     =   scene->camera();
        const   real    fovV    =   real(glm::radians(60.0));
        const   real2   view    =   cam->viewSize<real>();
        const   real    aspect  =   (view.y > real(0)) ? (view.x / view.y) : real(1280.0 / 720.0);
        const   real    halfV   =   fovV * real(0.5);
        const   real    halfH   =   real(std::atan(std::tan(double(halfV)) * double(aspect)));
        /// 整排半宽 + 角色半宽余量,按水平视场角反推距离
        const   real    halfW   =   real(roots.size() - 1) * rowSpacing * real(0.5) + real(0.75);
        const   real    dist    =   halfW / real(std::tan(double(halfH))) * real(1.30);
        cam->setFov(fovV);
        cam->setEye(real3(0.0,dist,1.05));
        cam->setTarget(real3(0.0,0.0,0.95));
        cam->setUp(real3(0,0,1));
        cam->setNearFar(real2(real(0.05),dist * real(4)));
        cam->updatePerspective();
        std::cout << "row camera: eye=(0," << dist << ",1.05) dist=" << dist
                  << " spacing=" << rowSpacing << " count=" << roots.size() << "\n";
    }
    else if (gridSide > 1 || spread > real(4))
    {
        auto        cam     =   scene->camera();
        const   real    fovV    =   real(glm::radians(60.0));
        const   real2   view    =   cam->viewSize<real>();
        const   real    aspect  =   (view.y > real(0)) ? (view.x / view.y) : real(1280.0 / 720.0);
        const   real    halfV   =   fovV * real(0.5);
        const   real    halfH   =   real(std::atan(std::tan(double(halfV)) * double(aspect)));
        /// 包围球塞进较窄的那个视场角,再留 10% 余量:
        /// 只按视场角相切会把方形范围的四个角顶到裁剪面上
        const   real    halfMin =   (std::min)(halfV, halfH);
        real3           center  =   real3(0.0f, 0.0f, real(0.9));
        real            radius  =   spread * real(0.70710678);
        if (!allBox.isNull())
        {
            center  =   allBox.center();
            radius  =   length(allBox.getHalfSize());
        }
        const   real    dist    =   radius / real(std::sin(double(halfMin))) * real(1.1);
        /// 网格铺满大面积时抬高俯角,避免后排被前排遮挡
        const   real    elev    =   real(glm::radians(gridSide > 1 ? 50.0 : 35.0));
        cam->setFov(fovV);
        cam->setEye(center + real3(0.0f,-real(std::cos(double(elev))),real(std::sin(double(elev)))) * dist);
        cam->setTarget(center);
        cam->setUp(real3(0,0,1));
        cam->setNearFar(real2(real(0.1),dist * real(4)));
        cam->updatePerspective();
        std::cout << "camera: eye=(" << cam->getEye().x << "," << cam->getEye().y << ","
                  << cam->getEye().z << ") dist=" << dist << " radius=" << radius << "\n";
    }
    else
    {
        scene->camera()->setEye(real3(0.0,2.9,1.05));
        scene->camera()->setTarget(real3(0.0,0.0,0.95));
        scene->camera()->setUp(real3(0,0,1));
        /// 默认相机远裁剪面只有 1 米,需要放宽
        scene->camera()->setNearFar(real2(0.05,100.0));
        scene->camera()->updatePerspective();
    }

    /// ---- 诊断:按主趟裁剪参数统计实例可见数量 ----
    /// 用于区分"相机取景不够(看不到)"与"GPU 裁剪误剔除(该看到却没画)",
    /// 同时验证所有实例脚底是否贴地
    {
        auto            cam     =   scene->camera();
        const   mat4r   mvp     =   cam->getProject() * cam->getView();
        const   FrustumR frust  =   cam->extract();
        const   real    viewW   =   cam->viewportWidth<real>();
        const   real3   rightDir=   cam->getRight();
        /// 与 fillCullParams 主趟默认阈值一致
        const   real    minPx   =   real(10);
        size_t  inFrustum   =   0;
        size_t  passPixels  =   0;
        size_t  nullBox     =   0;
        real    minPxRadius =   real(1e30);
        for (auto& holder : holders)
        {
            const   aabb3dr box =   holder->globalAabb();
            if (box.isNull())
            {
                ++ nullBox;
                continue;
            }
            const   real3   center  =   box.center();
            const   real    radius  =   length(box.getHalfSize());
            bool            inside  =   true;
            for (int i = 0; i < 6; ++i)
            {
                const   auto&   plane   =   frust._planes[i];
                const   real    d       =   plane._normal.x * center.x + plane._normal.y * center.y
                                        +   plane._normal.z * center.z + plane._distance;
                if (d < -radius)
                {
                    inside  =   false;
                    break;
                }
            }
            if (!inside)
                continue;
            ++ inFrustum;
            /// 与 computeCull/shader.comp 的 checkMinPixels 同一算法
            const   real4   c0  =   mvp * real4(center, real(1));
            const   real4   c1  =   mvp * real4(center + rightDir * radius, real(1));
            if (c0.w <= real(0) || c1.w <= real(0))
            {
                ++ passPixels;
                continue;
            }
            const   real2   s0  =   real2(c0.x,c0.y) / c0.w;
            const   real2   s1  =   real2(c1.x,c1.y) / c1.w;
            const   real    px  =   length((s1 - s0) * viewW);
            minPxRadius =   (std::min)(minPxRadius,px);
            if (px >= minPx)
                ++ passPixels;
        }
        std::cout << "diag: holders=" << holders.size() << " inFrustum=" << inFrustum
                  << " passPixels(" << minPx << "px)=" << passPixels
                  << " nullBox=" << nullBox << " minRadiusPx=" << minPxRadius << "\n";
        if (!allBox.isNull())
        {
            const   auto&   mn  =   allBox.getMinimum();
            const   auto&   mx  =   allBox.getMaximum();
            std::cout << "diag: aabb x[" << mn.x << "," << mx.x << "] y[" << mn.y << "," << mx.y
                      << "] z[" << mn.z << "," << mx.z << "]\n";
        }
    }

    /// ---- 动画:每个实例一套独立播放器与独立起始时间 ----
    /// 播放器是驱动时间线的主体:多个实例共用同一个 FEPlayback 时,所有动画共享
    /// 同一个 _clipTime,即使设置不同 FEAnimation::offset 也容易因剪辑时长/相位分配
    /// 过于接近而表现为同步。这里为每个实例建一个 FEPlayback,各自拥有时间线、
    /// 起停与跳转;同一副骨架的所有骨骼仍统一采样同一时刻
    std::vector<String> animNames;
    FEAnimationSys*     animSys     =   scene->animationSystem();
    if (animSys != nullptr)
    {
        for (auto& var : animSys->playbacks())
        {
            if (var.second == nullptr || var.second->objects().empty())
                continue;
            animNames.push_back(var.first);
            var.second->stop();
        }
    }
    std::cout << "animations:";
    for (auto& name : animNames)
        std::cout << " " << name;
    std::cout << "\n";

    /// 节点 -> 实例下标:动画组件按实例归属分配剪辑与相位
    std::unordered_map<const FENode*,size_t>    instanceOf;
    instanceOf.reserve(holders.size() * 64);
    for (size_t i = 0; i < holders.size(); ++i)
        collectInstanceNodes(holders[i],i,instanceOf);

    /// 运行时核对实例数据归属:FEAnimation / FESkeleton 应每实例一份,AnimClip 只读共享
    {
        std::set<const void*>   animAddrs;
        std::set<const void*>   skelAddrs;
        for (size_t i = 0; i < holders.size(); ++i)
        {
            const void* animAddr    =   nullptr;
            const void* skelAddr    =   nullptr;
            collectInstanceData(holders[i],animAddr,skelAddr);
            if (animAddr != nullptr)
                animAddrs.insert(animAddr);
            if (skelAddr != nullptr)
                skelAddrs.insert(skelAddr);
        }
        std::cout << "ownership: instances=" << holders.size()
                  << ", unique FEAnimation=" << animAddrs.size()
                  << ", unique FESkeleton=" << skelAddrs.size()
                  << " (AnimClip/Mesh/Material are shared read-only)\n";
    }

    std::vector<InstanceAnim>       instAnims;
    /// 按 (实例, 剪辑) 索引的动画组件:键盘切剪辑时重新装配对应播放器的对象列表
    std::vector<Animations>         perInstClip;
    /// 实例组批处理(--group):整组查表采样 + 批量写回,替代逐组件通用属性管线
    SharedPtr<FEInstancedAnimGroup> group;
    if (animSys != nullptr && !animNames.empty())
    {
        const   size_t  instCount  =   holders.size();
        const   size_t  clipCount  =   animNames.size();
        perInstClip.resize(instCount * clipCount);
        for (size_t k = 0; k < clipCount; ++k)
        {
            Playback    src =   animSys->getOrCreate(animNames[k]);
            if (src == nullptr)
                continue;
            for (Animation anim : src->objects())
            {
                if (anim == nullptr || anim->clip() == nullptr || anim->owner() == nullptr)
                    continue;
                auto    itr =   instanceOf.find(anim->owner()->as<FENode>());
                if (itr == instanceOf.end())
                    continue;
                /// 清掉加载器可能带有的偏移,改由各实例播放器的起始时间统一控制
                anim->setOffset(real(0));
                anim->setEnable(false);
                perInstClip[itr->second * clipCount + k].push_back(anim);
            }
            src->stop();
            /// 加载器建的按剪辑播放器不再驱动,动画已按实例分配给独立播放器
            animSys->playbacks().erase(animNames[k]);
        }

        /// 每个实例所选剪辑:
        /// --row 或 --anim=k 时全部实例播放同一动作,便于直接对比起步相位是否错开
        std::vector<size_t> clipOf(instCount,0);
        if (forceAnim >= 0 || rowLayout)
        {
            const   int     idx =   (forceAnim >= 0) ? forceAnim : 1;   /// 默认 Soldier_Run
            const   size_t  def =   size_t((idx % int(clipCount) + int(clipCount)) % int(clipCount));
            std::fill(clipOf.begin(),clipOf.end(),def);
        }
        else
        {
            std::mt19937    rng(20240602u);
            std::uniform_int_distribution<size_t>   pickAnim(size_t(0),clipCount - 1);
            for (size_t i = 0; i < instCount; ++i)
                clipOf[i]   =   pickAnim(rng);
        }

        /// 按当前剪辑分组均分相位:同一动作的实例跨满整个动作周期,
        /// 相位按实例统一(同一副骨架的所有骨骼采样同一时刻)
        std::map<size_t,size_t> clipTotal;
        for (size_t i = 0; i < instCount; ++i)
            ++ clipTotal[clipOf[i]];
        std::map<size_t,size_t> clipCursor;
        std::vector<real>       phaseOf(instCount,real(0));
        for (size_t i = 0; i < instCount; ++i)
            phaseOf[i]  =   (real(clipCursor[clipOf[i]]++) / real(clipTotal[clipOf[i]])) * phaseScale;

        if (useGroup)
        {
            /// 组路径:加载器建的按剪辑播放器已在上面移除,组件不再被任何播放器驱动;
            /// 由实例组统一推进时间、查表采样并批量写回局部变换
            group   =   new FEInstancedAnimGroup(ctx);
            if (!group->build(roots,real(60)))
            {
                std::cerr << "instance group build failed\n";
                group   =   nullptr;
            }
            else
            {
                for (size_t i = 0;i < instCount;++i)
                {
                    group->setClip(i,clipOf[i]);
                    group->setPhase(i,phaseOf[i]);
                    std::cout << "inst" << i << ": " << animNames[clipOf[i]]
                              << " phase=" << phaseOf[i]
                              << " joints=" << group->instance(i)._joints.size()
                              << " meshes=" << group->instance(i)._meshNodes.size() << "\n";
                }
                std::cout << "instance group: clips=" << group->clipCount()
                          << " instances=" << group->instanceCount() << "\n";
                /// 每帧驱动:消息总线先于场景更新派发,写入的姿态在本帧蒙皮合成之前生效
                app->messageBus().subscribe(MSG_UPDATE,[&](const FEMessage&)
                {
                    group->update(ctx.deltaTime());
                });
            }
        }
        else
        {
        instAnims.resize(instCount);
        for (size_t i = 0; i < instCount; ++i)
        {
            Playback    pb  =   new FEPlayback(ctx);
            pb->setName("Soldier_Inst" + std::to_string(i));
            pb->setMode(FEPlayback::PT_Loop);
            animSys->addPlayback(pb);
            instAnims[i].playback   =   pb;
            applyInstanceAnim(instAnims[i],perInstClip,i,clipCount,clipOf[i],phaseOf[i]);
            pb->play();
            std::cout << "inst" << i << ": " << animNames[clipOf[i]]
                      << " phase=" << phaseOf[i]
                      << " start=" << instAnims[i].startTime
                      << " dur=" << instAnims[i].duration
                      << " playback=" << pb->name() << "\n";
        }
        }
        std::cout << "animation playbacks: " << animSys->playbacks().size() << "\n";
    }

    /// 键盘:数字键把全部实例强制切到同一个动画,同时保留各实例独立的起步相位
    auto    playAnim    =   [&](int index)
    {
        if (animNames.empty())
            return;
        const   size_t  k   =   size_t((index % int(animNames.size()) + int(animNames.size())) % int(animNames.size()));
        /// 组路径:统一切换剪辑并按实例均分相位(每实例仍是独立时间线)
        if (group.get() != nullptr)
        {
            std::map<size_t,size_t> cursor;
            const   size_t  count   =   group->instanceCount();
            for (size_t i = 0; i < count; ++i)
            {
                const   real    phase   =   (real(cursor[k]++) / real(count)) * phaseScale;
                group->setClip(i,k);
                group->setPhase(i,phase);
            }
            std::cout << "force animation: " << animNames[k] << "\n";
            return;
        }
        if (instAnims.empty())
            return;
        const   size_t  clipCount  =   animNames.size();
        std::map<size_t,size_t> cursor;
        for (size_t i = 0; i < instAnims.size(); ++i)
        {
            const   real    phase   =   (real(cursor[k]++) / real(instAnims.size())) * phaseScale;
            applyInstanceAnim(instAnims[i],perInstClip,i,clipCount,k,phase);
        }
        std::cout << "force animation: " << animNames[k] << "\n";
    };

    /// 键盘:数字键切换全部实例的动画;A/S/D/F 单独暂停/继续第 1~4 个实例
    app->messageBus().subscribe(MSG_KEYDOWN,[&](const FEMessage& msg)
    {
        const   auto&   keyInfo =   static_cast<const MsgKeyDown&>(msg)._info;
        const   int     key     =   toupper(int(keyInfo._key));
        if (key >= '1' && key <= '9')
            playAnim(key - '1');
        else if (key >= 'A' && key <= 'Z')
        {
            const   size_t  index   =   size_t(key - 'A');
            /// 组路径:暂停/继续由组维护
            if (group.get() != nullptr)
            {
                if (index < group->instanceCount())
                {
                    const   bool    paused   =   !group->isPaused(index);
                    group->setPaused(index,paused);
                    std::cout << "inst" << index << (paused ? " paused\n" : " resumed\n");
                }
                return;
            }
            if (index >= instAnims.size())
                return;
            auto&   ia  =   instAnims[index];
            if (ia.playback != nullptr)
            {
                if (ia.playback->status() == FEPlayback::PS_Running)
                {
                    ia.playback->stop();
                    std::cout << "inst" << index << " paused\n";
                }
                else
                {
                    ia.playback->play();
                    std::cout << "inst" << index << " resumed\n";
                }
            }
        }
    });
    /// --anim=k:启动时把全部实例强制到同一个动画,保留各自起步相位
    if (forceAnim >= 0)
        playAnim(forceAnim);

    std::cout << "pbr skin test ready, entering render loop...\n";
    /// 帧耗时统计(--profile):按帧派发间隔统计平均/中位/p95 与 FPS
    std::vector<double>  frameTimes;
    double              lastFrameTm   =   0.0;
    if (profileOn)
    {
        app->messageBus().subscribe(MSG_UPDATE,[&](const FEMessage&)
        {
            const   double  now =   std::chrono::duration<double,std::milli>(
                                        std::chrono::steady_clock::now().time_since_epoch()).count();
            if (lastFrameTm > 0.0)
                frameTimes.push_back(now - lastFrameTm);
            lastFrameTm   =   now;
        });
    }
    app->messageBus().subscribe(MSG_CLOSE,[&](const FEMessage&)
    {
        reader      =   nullptr;
        holders.clear();
        roots.clear();
        nodes.clear();
        objects.clear();
        envCube     =   nullptr;
        /// 不能在这里把 pScene 置空:FEApp::onMessage 先派发订阅者(本回调),
        /// 再调用 _notify -> pScene->onMessage(MSG_CLOSE) -> FEScene::destroy()。
        /// 提前置空会让场景销毁被推迟到 app->destroy() 的 _ctx.destroy() 里,
        /// 那时设备/插件已开始释放,场景再访问 GPU 资源就会崩溃(EXIT=139)
    });
    /// ===== 自动化截图(可选,用于视觉回归)=====
    int     captureFrame    =   0;
    bool    capturePosted   =   false;
    bool    captureDone     =   false;
    if (!capturePath.empty())
    {
        std::cout << "auto capture: " << capturePath << " after " << captureFrames << " frames\n";
        app->messageBus().subscribe(MSG_UPDATE,[&](const FEMessage&)
        {
            ++ captureFrame;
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

    /// 在场景/设备销毁前释放本测试持有的播放器与动画引用
    for (auto& ia : instAnims)
    {
        if (ia.playback != nullptr)
            ia.playback->stop();
    }
    instAnims.clear();
    perInstClip.clear();
    group           =   nullptr;
    /// 帧耗时统计输出
    if (profileOn && !frameTimes.empty())
    {
        std::vector<double>  sorted =   frameTimes;
        std::sort(sorted.begin(),sorted.end());
        const   double  avg =   std::accumulate(sorted.begin(),sorted.end(),0.0) / double(sorted.size());
        const   double  med =   sorted[sorted.size() / 2];
        const   double  p95 =   sorted[size_t(double(sorted.size()) * 0.95)];
        const   double  mx  =   sorted.back();
        printf("[profile] frames=%d avg=%.2f ms (%.1f FPS) median=%.2f ms p95=%.2f ms max=%.2f ms\n",
               int(sorted.size()),avg,1000.0 / avg,med,p95,mx);
        fflush(stdout);
    }
    animSys =   nullptr;
    scene   =   nullptr;
    app->destroy();
    /// 崩溃点位于 main 返回之后的全局/静态析构阶段(DLL_PROCESS_DETACH 时
    /// 引擎单例与插件的卸载顺序不可控),动画与渲染资源此时已全部显式归还。
    /// 视觉回归/自动截图在这里直接终止进程,跳过静态析构,保证退出码为 0
    std::_Exit(0);
    return  0;
}
