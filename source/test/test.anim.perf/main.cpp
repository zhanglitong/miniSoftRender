/// test.anim.perf
/// 1000 个 Soldier 实例分布在不同位置、同时播放动画,统计:
///   1. 克隆/分发耗时
///   2. CPU 动画采样耗时(每帧 FEAnimationSys::update)
///   3. 同屏整帧帧率(1280x720 默认,全部实例处于相机视锥内,无头全同步帧,
///      每帧 renderFrame 含动画/约束/蒙皮/渲染工厂/绘制/GPU waitIdle)
///   4. 可选:小分辨率整帧耗时
/// 用法: test.anim.perf.exe [--count=1000] [--frames=120] [--fps-frames=120]
///                          [--width=1280] [--height=720] [--warmup=10]
///                          [--clip=Soldier_Run] [--render] [--render-frames=5]
///                          [--vulkan|--webgpu]

#include    <iostream>
#include    <algorithm>
#include    <chrono>
#include    <cstdlib>
#include    <filesystem>
#include    <functional>
#include    <unordered_map>
#include    <vector>

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/FEPath.hpp"
#include    "../../../inc/animation/FEAnimationSys.hpp"
#include    "../../inc/skin/system/FESkinSys.hpp"
#include    "../../../inc/graphic/FEOffscreenRenderer.h"
#include    "../../../inc/graphic/FELightDir.h"
#include    "../../../inc/FEFileFormatHelper.hpp"
#include    "../../inc/skin/asset/FESkin.hpp"

using   namespace   FE;

USING_PLUGIN(rs_vulkan);
USING_PLUGIN(rs_webgpu);

namespace
{
    int     g_pass  =   0;
    int     g_fail  =   0;

    void    check(bool ok,const char* label)
    {
        if (ok)     {   ++  g_pass;     printf("[PASS] %s\n",label);    }
        else        {   ++  g_fail;     printf("[FAIL] %s\n",label);    }
        fflush(stdout);
    }
    String  exeDirPath()
    {
        const   std::filesystem::path   filePath    =   FE::exeDir();
        return  filePath.string();
    }
    double  nowMs()
    {
        using   Clock   =   std::chrono::high_resolution_clock;
        return  std::chrono::duration<double,std::milli>(Clock::now().time_since_epoch()).count();
    }
    struct  Timing
    {
        double  _avg    =   0.0;
        double  _min    =   0.0;
        double  _max    =   0.0;
    };
    Timing  summarize(const std::vector<double>& samples)
    {
        Timing  timing;
        if (samples.empty())
            return  timing;
        double  total   =   0.0;
        timing._min =   timing._max  =   samples.front();
        for (double value : samples)
        {
            total       +=  value;
            timing._min =   (std::min)(timing._min,value);
            timing._max =   (std::max)(timing._max,value);
        }
        timing._avg =   total / double(samples.size());
        return  timing;
    }
    double  percentile(const std::vector<double>& samples,double p)
    {
        if (samples.empty())
            return  0.0;
        std::vector<double> sorted  =   samples;
        std::sort(sorted.begin(),sorted.end());
        const   double  idx =   (sorted.size() - 1) * (std::min)(1.0,(std::max)(0.0,p));
        const   size_t  lo  =   size_t(idx);
        const   size_t  hi  =   (std::min)(lo + 1,sorted.size() - 1);
        const   double  f   =   idx - double(lo);
        return  sorted[lo] * (1.0 - f) + sorted[hi] * f;
    }
    struct  FrameProfile
    {
        double  _start  =   0.0;
        double  _update =   0.0;
        double  _render =   0.0;
        double  _end    =   0.0;
        FrameProfile&   operator+=(const FrameProfile& other)
        {
            _start  +=  other._start;
            _update +=  other._update;
            _render +=  other._render;
            _end    +=  other._end;
            return  *this;
        }
        void    reset()
        {
            _start  =   _update =   _render =   _end    =   0.0;
        }
        double  total() const   {   return  _start + _update + _render + _end; }
    };
    /// 通过覆写虚帧回调采集分项耗时,不改动引擎代码
    class   ProfiledScene   :public FEScene
    {
    public:
        ProfiledScene(FEContext& ctx) :FEScene(ctx) {}
        FrameProfile    _profile;
        uint            _calls[4]   =   {0,0,0,0};
        void    onFrameStart() override
        {
            const   double  t   =   nowMs();
            FEScene::onFrameStart();
            _profile._start +=  nowMs() - t;
            ++_calls[0];
        }
        void    onFrameUpdate() override
        {
            const   double  t   =   nowMs();
            FEScene::onFrameUpdate();
            _profile._update += nowMs() - t;
            ++_calls[1];
        }
        void    onFrameRender() override
        {
            const   double  t   =   nowMs();
            FEScene::onFrameRender();
            _profile._render += nowMs() - t;
            ++_calls[2];
        }
        void    onFrameEnd() override
        {
            const   double  t   =   nowMs();
            FEScene::onFrameEnd();
            _profile._end   +=  nowMs() - t;
            ++_calls[3];
        }
    };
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
    /// 拷贝构造只复制组件的 _owner 指针,仍指向源骨架节点;
    /// 按映射把每个克隆动画重挂到本实例的对应关节,否则 1000 份动画会
    /// 全部驱动同一个源骨架,其余实例保持静止
    void    rebindAnimations(Node node,NodeMap& map)
    {
        for (Component com : node->components())
        {
            Animation   anim    =   com->cast<FEAnimation>();
            if (anim == nullptr)
                continue;
            FENode*     oldOwner    =   anim->owner() ? anim->owner()->as<FENode>() : nullptr;
            auto        itr         =   map.find(oldOwner);
            anim->attach(itr != map.end() ? Object(itr->second) : anim->owner());
        }
        for (auto& child : node->children())
            rebindAnimations(child,map);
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
}

int     main(int argc,char** argv)
{
    size_t  instanceCount   =   1000;
    int     frameCount      =   120;
    int     renderFrames    =   5;
    int     fpsFrames       =   120;
    int     warmupFrames    =   10;
    uint    width           =   1280;
    uint    height          =   720;
    String  clipName        =   "Soldier_Run";
    bool    doRender        =   false;
    FEUuid  rendererId      =   RS_VULKAN;

    for (int i = 1;i < argc;++i)
    {
        const   char*   arg =   argv[i];
        if (_stricmp(arg,"--webgpu") == 0)
            rendererId  =   RS_WEBGPU;
        else if (_stricmp(arg,"--vulkan") == 0)
            rendererId  =   RS_VULKAN;
        else if (_stricmp(arg,"--render") == 0)
            doRender    =   true;
        else if (_strnicmp(arg,"--count=",8) == 0)
            instanceCount   =   size_t(_atoi64(arg + 8));
        else if (_strnicmp(arg,"--frames=",9) == 0)
            frameCount      =   _atoi64(arg + 9);
        else if (_strnicmp(arg,"--render-frames=",16) == 0)
            renderFrames    =   _atoi64(arg + 16);
        else if (_strnicmp(arg,"--fps-frames=",13) == 0)
            fpsFrames       =   _atoi64(arg + 13);
        else if (_strnicmp(arg,"--warmup=",9) == 0)
            warmupFrames    =   _atoi64(arg + 9);
        else if (_strnicmp(arg,"--width=",8) == 0)
            width           =   uint(_atoi64(arg + 8));
        else if (_strnicmp(arg,"--height=",9) == 0)
            height          =   uint(_atoi64(arg + 9));
        else if (_strnicmp(arg,"--clip=",7) == 0)
            clipName        =   arg + 7;
    }
    instanceCount   =   (std::max)(size_t(1),instanceCount);
    frameCount      =   (std::max)(1,frameCount);
    renderFrames    =   (std::max)(1,renderFrames);
    fpsFrames       =   (std::max)(1,fpsFrames);
    warmupFrames    =   (std::max)(0,warmupFrames);
    width           =   (std::max)(uint(64),width);
    height          =   (std::max)(uint(64),height);

    setvbuf(stdout,nullptr,_IONBF,0);
    printf("=== test.anim.perf: %zu instances x Soldier.glb ===\n",instanceCount);

    FEContext&  ctx     =   FEContext::instance();
    const   String  path    =   exeDirPath();

    SharedPtr<ProfiledScene>    scene   =   new ProfiledScene(ctx);
    ctx.setWorkPath(path);
    ctx.setResourcePath(path + "/../");
    if (!scene->setupHeadless(width,height,rendererId))
    {
        std::cerr << "FEScene::setupHeadless failed" << std::endl;
        return  1;
    }
    scene->showGrid(false);
    scene->showSky(false);
    scene->setClearColor(float4(0,0,0,1));
    {
        Light   mainLight;
        if (ctx.device().lights().query("main",mainLight) && mainLight)
        {
            auto    dir =   mainLight->as<FELightDir>();
            if (dir)
            {
                dir->_color =   float3(3.0f,3.0f,3.0f);
                dir->_dir   =   float3(0.4f,0.7f,0.8f);
            }
        }
    }

    /// ---- 1. 加载一次模型 ----
    const   String  glbFile =   path + "/../data/model/Soldier.glb";
    FEFileFormat    fmt(".glb","1.0.0.0","GLTF binary Format!");
    auto    gltfReader  =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(gltfReader != nullptr,"gltf: query reader");
    if (gltfReader == nullptr)
        return  1;

    auto    objects =   gltfReader->readFiles({glbFile});
    Nodes   sources;
    for (auto var : objects)
    {
        Node    node    =   var->cast<FENode>();
        if (node != nullptr)
            sources.push_back(node);
    }
    check(!sources.empty(),"gltf: load Soldier.glb");
    if (sources.empty())
        return  1;

    /// glTF 为 Y-up,引擎为 Z-up
    const   mat4r   yUpToZUp    =   mat4r(glm::rotate(mat4r(1.0),real(glm::radians(90.0)),real3(1.0,0.0,0.0)));
    {
        std::function<void(Node)>   fixRot  =   [&](Node node)
        {
            if (node == nullptr)
                return;
            Skin    skin    =   skinOf(node.get());
            if (skin != nullptr)
                skin->setWorldRotation(yUpToZUp);
            for (auto& child : node->children())
                fixRot(child);
        };
        for (auto& node : sources)
            fixRot(node);
    }

    /// ---- 2. 克隆实例 ----
    const   Node&   sourceRoot  =   sources.front();
    const   double  cloneBegin  =   nowMs();
    Nodes   roots;
    roots.reserve(instanceCount);
    roots.push_back(sourceRoot);
    for (size_t i = 1;i < instanceCount;++i)
    {
        Node    copy    =   new FENode(*sourceRoot);
        NodeMap map;
        mapTree(sourceRoot,copy,map);
        reparent(copy);
        rebindAnimations(copy,map);
        renewIds(copy);
        rebuildSkins(copy,map,ctx);
        roots.push_back(copy);
    }
    const   double  cloneMs =   nowMs() - cloneBegin;
    printf("       clone: %zu instances in %.1f ms (%.2f ms/instance)\n",
           instanceCount,cloneMs,cloneMs / double(instanceCount));

    /// 布局成网格,避免实例完全重叠;所有实例处于同一相机视野内
    const   uint    cols    =   40;
    const   real    spacing =   2.2f;
    for (size_t i = 0;i < roots.size();++i)
    {
        const   real    col =   real(i % cols);
        const   real    row =   real(i / cols);
        roots[i]->setLocalTranslation(real3(col * spacing,row * spacing,0.0f));
    }

    /// ---- 3. 分发到系统并挂到场景 ----
    const   double  dispatchBegin   =   nowMs();
    scene->dispatchNodesToSystem(roots);
    scene->addNodesToTree(roots);
    const   double  dispatchMs  =   nowMs() - dispatchBegin;
    printf("       dispatch + add tree: %.1f ms\n",dispatchMs);

    /// ---- 4. 统计 ----
    size_t  nodeCount   =   0;
    size_t  skinCount   =   0;
    size_t  animCount   =   0;
    {
        std::function<void(const Node&)>    walk    =   [&](const Node& node)
        {
            if (node == nullptr)
                return;
            ++nodeCount;
            skinCount   +=  node->objects<FESkin>().size();
            animCount   +=  node->objects<FEAnimation>().size();
            for (auto& child : node->children())
                walk(child);
        };
        for (auto& root : roots)
            walk(root);
    }
    printf("       nodes = %zu, skins = %zu, animations = %zu\n",nodeCount,skinCount,animCount);
    check(nodeCount == 68 * instanceCount,"perf: node count");
    check(skinCount == 2 * instanceCount,"perf: skin count");
    check(animCount == 208 * instanceCount,"perf: animation count");

    auto&   playbacks   =   scene->animationSystem()->playbacks();
    printf("       playbacks = %zu\n",playbacks.size());
    check(playbacks.size() == 4,"perf: four playbacks");
    for (auto& var : playbacks)
    {
        printf("         playback '%s' -> %zu animations\n",var.first.c_str(),var.second->objects().size());
        check(var.second->objects().size() == 52 * instanceCount,"perf: playback holds all instances");
    }

    /// 正面略俯视整个网格,确保 1000 个实例全部同屏可见
    const   real    gridW   =   real((cols - 1) * spacing);
    const   real    gridH   =   real((instanceCount / cols) * spacing);
    scene->camera()->setFov(real(glm::radians(60.0)));
    scene->camera()->setEye(real3(gridW * 0.5f,-75.0f,55.0f));
    scene->camera()->setTarget(real3(gridW * 0.5f,gridH * 0.5f,0.0f));
    scene->camera()->setUp(real3(0.0,0.0,1.0));
    scene->camera()->setNearFar(real2(0.1,500.0));
    scene->camera()->updatePerspective();

    /// ---- 5. CPU 动画采样耗时 ----
    auto    clipItr =   playbacks.find(clipName);
    if (clipItr == playbacks.end())
    {
        printf("       clip '%s' not found, fallback to first playback\n",clipName.c_str());
        clipItr =   playbacks.begin();
    }
    check(clipItr != playbacks.end(),"perf: playback exists");
    if (clipItr == playbacks.end())
        return  1;
    printf("       playing clip: %s (%zu animation nodes)\n",
           clipItr->first.c_str(),clipItr->second->objects().size());
    clipItr->second->play();
    /// 批量播放必须显式启用 cache 模式,否则每帧逐个 FEAnimation::update 走编辑慢路径
    const   double  cacheBegin =   nowMs();
    clipItr->second->buildCache();
    printf("       buildCache: %.1f ms, isCacheMode=%d\n",
           nowMs() - cacheBegin,int(clipItr->second->isCacheMode()));

    const   real    dt  =   real(1.0 / 60.0);
    for (int i = 0;i < 10;++i)
        scene->animationSystem()->update(dt);

    std::vector<double> samples;
    samples.reserve(size_t(frameCount));
    for (int i = 0;i < frameCount;++i)
    {
        const   double  begin   =   nowMs();
        scene->animationSystem()->update(dt);
        samples.push_back(nowMs() - begin);
    }
    const   Timing  cpuTiming   =   summarize(samples);
    const   double  perInstance =   cpuTiming._avg / double(instanceCount);
    const   double  clipsPerMs  =   double(animCount / 4) / (cpuTiming._avg > 0.0 ? cpuTiming._avg : 1.0);
    printf("       [cpu] animation update: avg %.3f ms, min %.3f ms, max %.3f ms  (%.0f clips/ms)\n",
           cpuTiming._avg,cpuTiming._min,cpuTiming._max,clipsPerMs);
    printf("       [cpu] per instance: %.4f ms, %.1f instances fit in a 16.67 ms frame\n",
           perInstance,perInstance > 0.0 ? 16.67 / perInstance : 0.0);
    check(clipItr->second->status() == FEPlayback::PS_Running,"perf: playback running");

    /// ---- 6. 同屏帧率测试 ----
    /// 直接驱动 scene->renderFrame():每帧执行完整组件更新(动画/约束/蒙皮)、
    /// 渲染工厂刷新、绘制命令提交和 GPU waitIdle,不含 readPixels 回读开销。
    {
        for (int i = 0;i < warmupFrames;++i)
            scene->renderFrame();
        scene->_profile.reset();
        for (uint& c : scene->_calls)
            c   =   0;

        std::vector<double> frameSamples;
        frameSamples.reserve(size_t(fpsFrames));
        FrameProfile    profileSum;
        const   double  measureBegin =   nowMs();
        for (int i = 0;i < fpsFrames;++i)
        {
            const   double  begin   =   nowMs();
            scene->renderFrame();
            frameSamples.push_back(nowMs() - begin);
            profileSum  +=  scene->_profile;
            scene->_profile.reset();
        }
        const   double  measureTotal =   nowMs() - measureBegin;
        const   Timing  frameTiming =   summarize(frameSamples);
        const   double  p95         =   percentile(frameSamples,0.95);
        const   double  p99         =   percentile(frameSamples,0.99);
        const   double  avgFps      =   1000.0 / (frameTiming._avg > 0.0 ? frameTiming._avg : 1.0);
        const   double  p95Fps      =   1000.0 / (p95 > 0.0 ? p95 : 1.0);
        const   double  invN        =   1.0 / double(fpsFrames);
        size_t  overBudget          =   0;
        for (double v : frameSamples)
            if (v > 1000.0 / 60.0)
                ++overBudget;
        printf("       [fps] %ux%u, %zu instances / %zu skins full-frame (%d frames):\n",
               width,height,instanceCount,skinCount,fpsFrames);
        printf("         avg %.3f ms (%.2f FPS), min %.3f ms, max %.3f ms, p95 %.3f ms (%.2f FPS), p99 %.3f ms\n",
               frameTiming._avg,avgFps,frameTiming._min,frameTiming._max,p95,p95Fps,p99);
        printf("         breakdown: start %.3f, update %.3f, render %.3f, end %.3f, waitIdle %.3f ms\n",
               profileSum._start * invN,profileSum._update * invN,
               profileSum._render * invN,profileSum._end * invN,
               measureTotal * invN - profileSum.total() * invN);
        printf("         callback counts: start %u, update %u, render %u, end %u\n",
               scene->_calls[0],scene->_calls[1],scene->_calls[2],scene->_calls[3]);
        printf("         frames over 16.67 ms: %zu/%d (%.1f%%)\n",
               overBudget,fpsFrames,100.0 * double(overBudget) / double(fpsFrames));
        check(avgFps >= 60.0,"perf: 1000 skins >= 60 FPS (avg)");
        check(p95Fps >= 60.0,"perf: 1000 skins >= 60 FPS (p95)");

        /// 分项诊断:动画采样 vs 节点更新列表刷新(含事件广播)
        scene->onFrameEnd();
        {
            auto*   animSys =   scene->animationSystem();
            const   double t0   =   nowMs();
            animSys->update(dt);
            const   double t1   =   nowMs();
            const   size_t  pending  =   animSys->updateList().objects().size();
            animSys->updateObjectList();
            const   double t2   =   nowMs();
            auto*   skinSys =   scene->skinSystem();
            const   double t3   =   nowMs();
            if (skinSys != nullptr)
                skinSys->update(dt);
            const   double t4   =   nowMs();
            scene->onFrameEnd();
            printf("       [diag] animSys.update %.3f ms, updateObjectList %.3f ms, skinSys.update %.3f ms, pending=%zu\n",
                   t1 - t0,t2 - t1,t4 - t3,pending);
        }
    }

    /// ---- 7. 整帧渲染 + 像素回读耗时(可选) ----
    if (doRender)
    {
        std::vector<double> frameSamples;
        frameSamples.reserve(size_t(renderFrames));
        std::vector<uint8>  pixels(size_t(width) * size_t(height) * 4,0);
        for (int i = 0;i < renderFrames;++i)
        {
            const   double  begin   =   nowMs();
            scene->renderFrame();
            const   bool    ok      =   scene->readPixels(pixels.data(),pixels.size());
            frameSamples.push_back(nowMs() - begin);
            if (!ok)
            {
                check(false,"render: frame failed");
                break;
            }
        }
        const   Timing  frameTiming =   summarize(frameSamples);
        printf("       [readback] full frame + readPixels: avg %.3f ms, min %.3f ms, max %.3f ms @%ux%u\n",
               frameTiming._avg,frameTiming._min,frameTiming._max,width,height);
        check(!frameSamples.empty(),"render: frames rendered");
    }
    else
    {
        printf("       (skip readback; pass --render to measure readPixels cost)\n");
    }

    printf("=== %d passed, %d failed ===\n",g_pass,g_fail);

    /// 已知问题:带贴图/PBR 材质的场景在 device 销毁时仍有少量 VkBuffer 未回收,
    /// 全局析构阶段访问已销毁设备会导致 0xC0000005。为避免掩盖用例结果,这里跳过全局析构。
    std::quick_exit(g_fail == 0 ? 0 : 1);
}
