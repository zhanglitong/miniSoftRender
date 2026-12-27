
#include    <algorithm>
#include    <chrono>
#include    <future>
#include    "../../inc/FESetting.hpp"
#include    "../../inc/FEStringHelper.hpp"
#include    "../../inc/FEAssetsMgr.h"
#include    "../../inc/FEPickup.hpp"
#include    "../../inc/FEFileSystem.hpp"
#include    "../../inc/FEImageUsage.hpp"
#include    "../../inc/FEImageType.hpp"
#include    "../../inc/FEMutex.hpp"
#include    "../../inc/geometry/FEGeometryGrid.hpp"
#include    "../../inc/material/FEMaterialLibrary.hpp"
#include    "../../inc/mesh/FEMeshOptimizer.hpp"
#include    "../../inc/graphic/FEScene.h"
#include    "../../inc/graphic/FEEnvironment.hpp"
#include    "../../inc/graphic/FEPassDefine.h"
#include    "../../inc/graphic/FEConstUuid.h"
#include    "../../inc/font/FEFontMgr.hpp"
#include    "../../inc/graphic/FEShaderDefine.h"
#include    "../../inc/graphic/FEPipelineHelper.h"
#include    "../../inc/graphic/FEPassBindings.h"
#include    "../../inc/graphic/FELightMgr.h"
#include    "../../inc/animation/FEAnimationSys.hpp"
#include    "../../inc/animation/FESkinSys.hpp"
#include    "../../inc/constraint/FEConstraintSys.hpp"
#include    "../../inc/constraint/FEConstraintTrans.hpp"
#include    "../../inc/constraint/FEConstraintLookAt.hpp"
#include    "../../inc/FEInputSystem.hpp"
#include    "../../inc/FEFileFormatHelper.hpp"
#include    "../../inc/fileFormat/model/fepj/FEFormatFepj.hpp"
#include    "../../inc/fileFormat/model/fepj/FEFormatFepjReader.hpp"
#include    "../../inc/fileFormat/model/fepj/FEFormatFepjWriter.hpp"
#include    "../../inc/graphic/FEFactoryAxisMove.hpp"
#include    "../../inc/graphic/FEFactoryAxisRotate.hpp"
#include    "../../inc/graphic/FEFactoryAxisScale.hpp"
#include    "../../inc/graphic/FESceneBrowse.h"
#include    "../../inc/graphic/FEProgressBar.hpp"
#include    "../../inc/graphic/FESceneInfo.hpp"
#include    "../../inc/component/FESkyComponent.hpp"
#include    "../../inc/material/FEMaterialPBR.hpp"
#include    "FEOffscreenSwapchain.h"



namespace   FE
{
    namespace
    {
        /// <summary>
        /// 工程文件读取器:同步 open 与 openAsync 共用。
        /// 格式取自 reader 自身的注册表,避免扩展名/版本/描述在多处重复维护
        /// </summary>
        FEFileFormatHelper::Reader createProjectReader(FEContext& ctx)
        {
            const   Formats formats =   FEFormatFepjReader::formatList();
            if (formats.empty())
                return  nullptr;
            return  FEFileFormatHelper::queryReader(ctx,formats.front());
        }
        /// 工程文件写入器:格式同样取自 writer 自身的注册表
        FEFileFormatHelper::Writer createProjectWriter(FEContext& ctx)
        {
            const   Formats formats =   FEFormatFepjWriter::formatList();
            if (formats.empty())
                return  nullptr;
            return  FEFileFormatHelper::queryWriter(ctx,formats.front());
        }
        /// <summary>
        /// 迭代统计子树节点总数(含 root),用于批量子树事件前一次预留 _dirtyNodes
        /// </summary>
        size_t  countAllNodes(FENode* root)
        {
            if (root == nullptr)
                return  0;
            size_t  count   =   0;
            std::vector<FENode*>    stack;
            stack.reserve(64);
            stack.push_back(root);
            while (!stack.empty())
            {
                FENode* node    =   stack.back();
                stack.pop_back();
                ++count;
                for (auto& var : node->children())
                    if (auto child = var->as<FENode>())
                        stack.push_back(child);
            }
            return  count;
        }
        /// <summary>
        /// 迭代收集整棵子树(含 root)到 out,以 Node 强引用保命到帧末清标志
        /// </summary>
        void    collectAllNodes(FENode* root,Nodes& out)
        {
            if (root == nullptr)
                return;
            std::vector<FENode*>    stack;
            stack.reserve(64);
            stack.push_back(root);
            while (!stack.empty())
            {
                FENode* node    =   stack.back();
                stack.pop_back();
                out.emplace_back(node);
                for (auto& var : node->children())
                    if (auto child = var->as<FENode>())
                        stack.push_back(child);
            }
        }
    }
    /// <summary>
    /// 相机状态读写:统一走 FEContext::setting()。
    /// 配置的加载与落盘由上下文负责(setArg 后加载、destroy 时按应用同名文件保存)。
    /// </summary>
    namespace
    {
        /// <summary>
        /// 用全局配置覆盖相机状态;缺失的字段以当前相机值补齐
        /// </summary>
        void    loadCameraConfig(FEContext& ctx,FECamera& camera)
        {
            auto&   cfg     =   ctx.setting().get("scene").get("camera");

            cfg.get("eye"   ).bind("eye",       [&camera](const FESetting::Item& item,   const FESetting::Value*)
            {
                camera.setEye(item.value(camera.getEye()));
                camera.update();
            });
            cfg.get("target").bind("target",    [&camera](const FESetting::Item& item, const FESetting::Value*)
            {
                camera.setTarget(item.value(camera.getTarget()));
                camera.update();
            });
            cfg.get("up"      ).bind("up",      [&camera](const FESetting::Item& item,   const FESetting::Value*)
            {
                camera.setUp(item.value(camera.getUp()));
            });
            cfg.get("fov"     ).bind("fov",     [&camera](const FESetting::Item& item,   const FESetting::Value*)
            {
                camera.setFov(item.value(camera.getFov()));
                camera.update();
            });
            cfg.get("scaler"  ).bind("scaler",  [&camera](const FESetting::Item& item,   const FESetting::Value*)
            {
                camera.setScaler(item.value(camera.getScaler()));
                camera.update();
            });
            cfg.get("near"    ).bind("near",    [&camera](const FESetting::Item& item,   const FESetting::Value*)
            {
                camera.setNear(item.value(camera.getNear()));
                camera.update();
            });
            cfg.get("far"     ).bind("far",     [&camera](const FESetting::Item& item,   const FESetting::Value*)
            {
                camera.setFar(item.value(camera.getFar()));
                camera.update();
            });
            cfg.get("ortho"   ).bind("ortho",   [&camera](const FESetting::Item& item,   const FESetting::Value*)
            {
                camera.setOrtho(item.value(camera.isOrtho()));
                camera.update();
            });

            auto    eye     =   cfg.get("eye"     ).value(camera.getEye());   
            auto    tgt     =   cfg.get("target"  ).value(camera.getTarget());
            auto    up      =   cfg.get("up"      ).value(camera.getUp());
            auto    fov     =   cfg.get("fov"     ).value(camera.getFov());
            auto    scaler  =   cfg.get("scaler"  ).value(camera.getScaler());
            auto    fNear   =   cfg.get("near"    ).value(camera.getNear());
            auto    fFar    =   cfg.get("far"     ).value(camera.getFar());
            auto    ortho   =   cfg.get("ortho"   ).value(camera.isOrtho());

            camera.setEye(eye);
            camera.setTarget(tgt);
            camera.setUp(up);
            camera.setFov(fov);
            camera.setNearFar(real2(fNear,fFar));

            camera.setOrtho(ortho);
            camera.setScaler(scaler);
            camera.update();
        }
        /// <summary>
        /// 把相机状态写回全局配置,由 FEContext::destroy 统一落盘
        /// </summary>
        void    saveCameraConfig(FEContext& ctx,const FECamera& camera)
        {
            auto&   item    =   ctx.setting().get("scene").get("camera");
            item.get("eye")     .set(camera.getEye());
            item.get("target")  .set(camera.getTarget());
            item.get("up")      .set(camera.getUp());
            item.get("fov")     .set(camera.getFov());
            item.get("near")    .set(camera.getNear());
            item.get("far")     .set(camera.getFar());
            item.get("ortho")   .set(camera.isOrtho());
            item.get("scaler")  .set(camera.getScaler());
        }
    }

    FEScene::FEScene(FEContext& ctx)
        :FEObject(ctx)
        ,_factorys(ctx)
        ,_viewerMgr(ctx)
        ,_comSysMgr(ctx)
        ,_selectionOutline(*this)
        ,_textureSys(_ctx)
    {
        /// 场景创建于主线程:记录线程 id,sendRunable 据此判断是否需要跨线程等待
        _mainThread =   std::this_thread::get_id();
        /// 节点树归 FEContext 持有;FEScene 只订阅事件,把数据侧的变化同步到显示侧。
        /// 移除事件先挂起:reparent 同样会触发,帧首再确认节点是否真的不在树里
        _ctx.nodeTree().eventsChangedNode() +=  {this,[this](FENode* node,const void* source,bool subtree)
        {
            /// 事件链覆盖所有变更节点,包括不在渲染组中的纯关节与纯逻辑节点;
            /// 帧末由 onFrameEnd 统一清 ModifyValue
            if (node != nullptr)
            {
                if (subtree)
                {
                    /// 批量子树事件:一次预留、一次迭代收集,不拆成 N 次单点回调
                    _dirtyNodes.reserve(_dirtyNodes.size() + countAllNodes(node));
                    collectAllNodes(node,_dirtyNodes);
                }
                else
                    _dirtyNodes.push_back((FENode*)node);
            }
            onNodePropChanged(node,source);
        }};
        _ctx.nodeTree().eventsRemoveNode()  +=  {this,[this](FENode* node)
        {
            onNodeRemoved(node);
        }};
    }
    FEScene::FEScene(const FEScene& other)
        :FEObject(other)
        ,_factorys(other._factorys)
        ,_viewerMgr(other._viewerMgr)
        ,_comSysMgr(other._comSysMgr)
        ,_selectionOutline(*this)
        ,_textureSys(_ctx)
    {
        _mainThread =   std::this_thread::get_id();
    }
    FEScene::~FEScene()
    {
        destroy();
    }

    /// <summary>
    /// 获取input system 
    /// </summary>
    /// <returns></returns>
    FEInputSystem*  FEScene::inputSystem() const
    {
        auto    sys =   _comSysMgr.query(UUIDOF(FEInputSystem));
        if (sys)
            return  sys->as<FEInputSystem>();
        else
            return  nullptr;
    }
    FEAnimationSys* FEScene::animationSystem() const
    {
        auto    sys =   _comSysMgr.query(UUIDOF(FEAnimationSys));
        if (sys)
            return  sys->as<FEAnimationSys>();
        else
            return  nullptr;
    }
    FESkinSys*  FEScene::skinSystem() const
    {
        auto    sys =   _comSysMgr.query(UUIDOF(FESkinSys));
        if (sys)
            return  sys->as<FESkinSys>();
        else
            return  nullptr;
    }
    FEConstraintSys* FEScene::constraintSystem() const
    {
        auto    sys =   _comSysMgr.query(UUIDOF(FEConstraintSys));
        if (sys)
            return  sys->as<FEConstraintSys>();
        else
            return  nullptr;
    }
    FESkyComponent* FEScene::sky() const
    {
        /// as 的 const 重载返回 const 指针,而调用方需要调整天空参数,故移除 const
        return  (_sky != nullptr)
                ?   const_cast<FESkyComponent*>(_sky->as<FESkyComponent>())
                :   nullptr;
    }

    void    FEScene::applySkyEnvironment()
    {
        /// 全局内建环境优先:已加载 HDR 环境时,场景天空烘焙结果不再下发
        if (_ctx.environment().ready())
            return;
        if (_skyEnv == nullptr || !_skyEnv->isValid())
            return;

        TexPtr  cube    =   _skyEnv->cube();
        auto    factorys    =   _factorys.objects();
        for (auto& factory : factorys)
        {
            if (factory == nullptr)
                continue;
            for (auto& group : factory->groups())
            {
                if (group == nullptr)
                    continue;
                /// 一个组可含多个材质槽,环境贴图要下发给组内每个材质
                for (auto& slot : group->materials())
                {
                    Material    mat =   slot._mat;
                    if (mat == nullptr)
                        continue;
                    /// 只替换未显式指定环境贴图的 PBR 材质:
                    /// 显式设置过的(如玻璃球反射探针)保持自己的 cubemap
                    /// 必须用 cast(dynamic_cast) 做类型检查:as 是无校验的强制转换
                    if (FEMaterialPBR*  pbr =   mat->cast<FEMaterialPBR>())
                    {
                        /// OIT 变体与主管线共用 PBR 贴图槽位(set 0),
                        /// 透明材质的几何趟同样采样环境贴图,照常下发
                        pbr->setSkyEnvironment(cube);
                    }
                }
            }
        }
    }

    bool    FEScene::setup(App app,const FEUuid& rendererId)
    {
        _app    =   app;
        _size   =   uint2(uint(app->cInfo()._width),uint(app->cInfo()._height));
        return  initialize(rendererId);
    }
    bool    FEScene::setupHeadless(uint width,uint height,const FEUuid& rendererId)
    {
        _app    =   nullptr;
        _size   =   uint2(width,height);
        return  initialize(rendererId);
    }
    /// <summary>
    /// 按选择条件挑选 GPU:依次尝试序号、UUID、名称子串;
    /// 显式条件未命中时记警告,再按默认规则(独立显卡 → 集成显卡 → 列表首个)选择
    /// </summary>
    /// <param name="ctx">渲染上下文(仅用于记日志)</param>
    /// <param name="gpus">可用 GPU 列表</param>
    /// <param name="select">选择条件</param>
    /// <returns>选中的 GPU;列表为空时为 nullptr</returns>
    static  const   GPU*    selectGpu(FEContext& ctx,const GPUs& gpus,const FEScene::GpuSelect& select)
    {
        if (gpus.empty())
            return  nullptr;
        if (select._index >= 0)
        {
            if (size_t(select._index) < gpus.size())
                return  &gpus[size_t(select._index)];
            ctx.log().warning(  "FEScene: gpu index %d out of range (%zu), fallback to default rule"
                            ,   select._index,gpus.size());
        }
        if (select._id != FEUuid::zero())
        {
            for (auto& gpu : gpus)
            {
                if (gpu.gpuId == select._id)
                    return  &gpu;
            }
            ctx.log().warning("FEScene: gpu id %s not found, fallback to default rule"
                            , select._id.toString().c_str());
        }
        if (!select._name.empty())
        {
            for (auto& gpu : gpus)
            {
                if (FEStringHelper::containsNoCase(gpu.name,select._name))
                    return  &gpu;
            }
            ctx.log().warning("FEScene: gpu name '%s' not found, fallback to default rule"
                            , select._name.c_str());
        }
        for (auto& gpu : gpus)
        {
            if (gpu.type == DEV_TYPE_DISCRETE_GPU)
                return  &gpu;
        }
        for (auto& gpu : gpus)
        {
            if (gpu.type == DEV_TYPE_INTEGRATED_GPU)
                return  &gpu;
        }
        return  &gpus[0];
    }
    /// <summary>
    /// 合并调用方指定与配置项:调用方已指定任一项时直接采用,
    /// 否则读取 render/gpu/index、render/gpu/id、render/gpu/name
    /// </summary>
    /// <param name="setting">分层配置</param>
    /// <param name="select">setGpu 指定的条件</param>
    /// <returns>最终生效的选择条件</returns>
    static  FEScene::GpuSelect   loadGpuSelect(const FESetting& setting,const FEScene::GpuSelect& select)
    {
        if (select._index >= 0 || select._id != FEUuid::zero() || !select._name.empty())
            return  select;
        FEScene::GpuSelect  result;
        const   auto*   index   =   setting.find("render/gpu/index");
        if (index != nullptr)
            result._index   =   index->value<int32>(-1);
        const   auto*   id      =   setting.find("render/gpu/id");
        if (id != nullptr)
        {
            const   String  text    =   id->value<String>();
            bool            parsed  =   false;
            const   FEUuid  uuid    =   FEUuid::from(text.c_str(),&parsed);
            result._id  =   parsed ? uuid : FEUuid::zero();
        }
        const   auto*   name    =   setting.find("render/gpu/name");
        if (name != nullptr)
            result._name    =   name->value<String>();
        return  result;
    }
    bool    FEScene::initialize(const FEUuid& rendererId)
    {
        FETimestamp     timestamp;
        /// 重新初始化(销毁后再次 setup):上下文里可能还留着上一次兜底持有的
        /// 设备与渲染系统,先按依赖顺序销毁再新建,避免旧对象在新设备创建期间析构
        if (_ctx._device != nullptr)
        {
            FEDevice*   device  =   _ctx._device->as<FEDevice>();
            if (device != nullptr && !device->isDestroyed())
                device->destroy();
            _ctx._device    =   nullptr;
            _ctx._renderSys =   nullptr;
        }
        /// 重新初始化(销毁后再次 setup):恢复跨线程队列,记录当前线程为主线程
        {
            std::lock_guard<std::mutex> lock(_runableMutex);
            _runableClosed  =   false;
        }
        _mainThread =   std::this_thread::get_id();
        LOG_INF("FE::FEAppHelper::create cost %lf",timestamp.milliSec());
        timestamp.update();
        /// rendererId :vulkan / webgpu
        _rendererId =   rendererId;
        _renderSys  =   FERenderSystem::create(_ctx,rendererId);
        assert(_renderSys != nullptr);
        if (_renderSys == nullptr)
            return  false;
        auto    result  =   _renderSys->create();
        auto    gpuList =   _renderSys->gpuList();

        for (auto& gpu : gpuList)
        {
            auto    gpuId   =   gpu.gpuId.toString();
            _ctx.log().infor("gpu.id    =   %s",gpuId.c_str());
            _ctx.log().infor("gpu.name  =   %s",gpu.name.c_str());
            _ctx.log().infor("gpu.type  =   %s",FERenderSystem::nameOf(gpu.type));
            _ctx.log().infor("gpu.api   =   %d",gpu.apiVersion);
        }
        if (gpuList.empty())
        {
            LOG_INF("systetm gpu not founded!");
            return  false;
        }
        _device         =   _renderSys->createDevice();
        assert(_device != nullptr);
        if (_device == nullptr)
        {
            LOG_INF("_renderSys->createDevice() failed!");
            return  false;
        }

        _ctx._device    =   _device;
        _ctx._renderSys =   _renderSys;
        _ctx._scene     =   this;
        /// 
        _device->_createNotify  =   [&](FEDevice& device)
        {
            initializeBuildin(device);
        };
        {
            /// 设备选择:setGpu 显式指定 > 配置项 render/gpu/* > 默认规则(独显优先)
            const   FEScene::GpuSelect  select  =   loadGpuSelect(_ctx.setting(),_gpuSelect);
            const   GPU*                gpu     =   selectGpu(_ctx,gpuList,select);
            _ctx.log().infor("gpu.select = %s",gpu->gpuId.toString().c_str());
            _ctx.log().infor("gpu.select name = %s",gpu->name.c_str());
            FEDevice::CreateInfo    infor   =   {};
            infor.deviceId  =   gpu->gpuId;
            _device->create(infor);
        }
        /// 多采样能力钳制:必须在 resize/loadPipelines 之前确定,运行期不支持切换
        {
            if (    _sampleCount != 1 
                &&  _sampleCount != 2 
                &&  _sampleCount != 4
                &&  _sampleCount != 8
                && _sampleCount != 16)
                _sampleCount =   1;
            uint    maxCnt  =   _device->maxSampleCount();
            if (maxCnt < 1)
                maxCnt  =   1;
            if (_sampleCount > maxCnt)
                _sampleCount =   maxCnt;
            /// WebGPU 仅支持 1x/4x
            if (_rendererId == RS_WEBGPU && _sampleCount > 1)
                _sampleCount =   4;
        }
        {
            _cmdPool    =   _device->graphicCmdPool();
        }
        /// 默认相机: 位于 +Z 侧, 看向原点(-Z 方向), up=+Y, 保证右手坐标系 Z 向上
        _camera     =   new FECamera(_ctx,real3(0,0,0),real3(0,0,2.5),real3(1,0,0));
        _camera->setUp(real3(0,1,0));
        _camera->perspective(DEG2RAD(45), float(_size.x) / float(_size.y), 0.05f, 256.0f);
        _camera->update();
        /// 
        auto    light   =   new FELightDir(_ctx);
        /// 
        _device->lights().add("main",light);
        /// 
        resize(MsgResize(_size));
        /// 
        initializeQueue();
        /// 
        loadPipelines();
        /// 描边合成管线/描述符集依赖 loadPipelines 注册的 outline 管线
        _selectionOutline.createComposite();
        /// 基础 PBR 模式下不创建阴影/平面反射资源:
        /// 阴影深度图只有阴影趟才会把它转到 SHADER_READ_ONLY 布局,
        /// 趟被屏蔽时材质若绑定它会以 UNDEFINED 布局采样(校验层报错)。
        /// 因此这里不创建真阴影图:材质取不到缓存时自动回退设备内置的
        /// 空阴影数组纹理(DEFAULT_TEX_SHADOW_ARRAY,2D 数组、采样值恒为 1.0),
        /// 类型与着色器槽位一致
        if (multiPassEnabled())
        {
            /// 平行光阴影:深度图尺寸取主视图尺寸
            _shadow =   new FEShadowMap(_ctx);
            _shadow->resize(_size.x);
            /// 平面镜面反射(水面):半分辨率颜色/深度目标,主趟前录制
            _planarReflection =   new FEPlanarReflection(_ctx);
            _planarReflection->setup(_size.x,_size.y,swapchainColorFormat());
        }
        /// OIT 默认关闭,由 setOitEnabled(true) 在 setup 前显式开启。
        /// 必须在 resize(确定最终尺寸)与 loadPipelines(设备管线注册表就绪)之后;
        /// 初始化失败时 _oitManager 为空,渲染回退到普通 alpha 混合。
        if (multiPassEnabled() && _oitEnabled)
        {
            OITManager  oit =   OITManager(new FEOITManager(_ctx));
            if (oit->init(_size.x,_size.y,32,_sampleCount))
            {
                FEOITManager::setActive(oit.get());
                _oitManager =   oit;
            }
            else
            {
                FEOITManager::setActive(nullptr);
                LOG_ERR("FEScene.initialize: OIT init failed, fallback to alpha blending");
            }
        }
        else
        {
            FEOITManager::setActive(nullptr);
        }
        /// 注册动画系统
        {
            AnimSys animSys =   new FEAnimationSys(_ctx);
            _comSysMgr.addObject(animSys.get());
            /// 注册约束系统(更新顺序位于动画之后,求解基于动画结果)
            ComponentSys    constSys  =   new FEConstraintSys(_ctx);
            _comSysMgr.addObject(constSys.get());
            /// 注册骨骼动画系统(在动画/约束之后统一更新 skin,渲染工厂不再处理 skin)
            ComponentSys    skinSys   =   new FESkinSys(_ctx);
            _comSysMgr.addObject(skinSys.get());
            /// 注册输入事件系统
            InputSys inputSys = new FEInputSystem(_ctx);
            _comSysMgr.addObject(inputSys.get());
        }
        {
            auto    viewer      =   new FEViewer(_ctx,_camera,nullptr,ViewerUsage::USAGE_Classic);
            /// 主视图的渲染配方:四个 pass 共享同一组颜色/深度附件,
            /// 背景负责清屏,Overlay 负责最后一次 MSAA 解析
            const   auto    addViewerPass   =   [&](const char* name,ViewerUsage usage,bool clearColor,bool clearDepth,bool resolve)
            {
                ViewerPassDesc  pass;
                pass._name          =   name;
                pass._usages        =   uint32(usage);
                pass._clearColor    =   clearColor;
                pass._clearDepth    =   clearDepth;
                pass._resolve       =   resolve;
                viewer->addPass(pass);
            };
            addViewerPass("Background",ViewerUsage::USAGE_Background,true,true,false);
            addViewerPass("Scene",     ViewerUsage::USAGE_Scene,     false,false,false);
            addViewerPass("UI",        ViewerUsage::USAGE_GUI,       false,false,false);
            addViewerPass("Overlay",   ViewerUsage::USAGE_Overlay,   false,false,true);

            _viewerMgr.addObject(viewer);
            _viewerMgr.setActiveViewer(viewer);
        }
        
        _frustCull  =   new FEFrustumCull(_ctx);
        /// anchor
        {
            Node        node    =   new FENode(_ctx);
            Mesh        mesh    =   FEMeshBuilder::makePointMesh(_ctx,{float3(0,0,0)},{Rgba8(uint8x4(255,0,0,255))});
            node->setMesh(mesh);

            Material    mat     =   new FEMaterialPoint(_ctx);
            node->setMaterial(mat);
            _mousePoint         =   node;
            dispatchNodesToSystem({node});
        }
        
        /// anchor 增加通知
        _ctx.anchor().notify()  +=  {[this](Object object)
        {
            UNUSED(object);
            if (_mousePoint)
            {
                _mousePoint->setLocalTranslation(_ctx.anchor().point());
                _mousePoint->update();
                _mousePoint->fireChanged();
            }
        }};
        /// 创建默认天空盒(默认启动:天空节点自动加入渲染工厂,太阳同步主方向光)
        createSky();
        /// 天空环境烘焙:把天空渲进 cubemap 供 PBR 采样(必须在天空节点/UBO 就绪之后)。
        /// 创建失败时 _skyEnv 为 nullptr,材质自动回退到解析天空
        if (_sky != nullptr)
        {
            _skyEnv =   new FESkyEnvironment(_ctx);
            if (!_skyEnv->setup(*this))
            {
                LOG_ERR("FEScene::initialize: create sky environment failed, fallback to analytic sky");
                _skyEnv =   nullptr;
            }
        }
        /// 创建网格
        _gridNode   =   createGrid();
        /// 创建工具
        createTools();
        /// 默认进度条:常驻(FEFactoryMgr::clear 不回收)、默认隐藏;
        /// 固定 ObjectId,外部按 Id 查回后设置状态即可使用
        {
            FEProgressBar*  bar     =   new FEProgressBar(_ctx);
            bar->setObjectId(FEConstUuid::ProgressBarId);
            bar->setResident(true);
            bar->setVisible(false);
            _factorys.addObject(bar);
        }
        /// 默认信息显示面板:常驻、默认显示;支持鼠标拖动、双击切换紧凑/完整模式
        {
            FESceneInfo*    info    =   new FESceneInfo(_ctx);
            info->setObjectId(FEConstUuid::SceneInfoId);
            info->setResident(true);
            if (_renderSys != nullptr)
            {
                const GPUs&   gpus    =   _renderSys->gpuList();
                if (!gpus.empty())
                    info->setGpuName(gpus[0].name);
            }
            _factorys.addObject(info);
            _sceneInfo    =   info;
        }
        /// 初始化完成后,统一从全局配置读取对象参数并应用(配置已由 FEContext::setArg 加载)
        applySetting();
        return  true;
    }
    FEProgressBar*  FEScene::progressBar()
    {
        /// 固定 ObjectId 查回:工厂表按 mesh key 索引,内部线性查找
        RFactory    factory =   _factorys.findObject(FEConstUuid::ProgressBarId);
        return  factory != nullptr ? factory->as<FEProgressBar>() : nullptr;
    }
    FESceneInfo*  FEScene::infoPanel()
    {
        if (_sceneInfo != nullptr)
            return  _sceneInfo;
        RFactory    factory =   _factorys.findObject(FEConstUuid::SceneInfoId);
        return  factory != nullptr ? factory->as<FESceneInfo>() : nullptr;
    }
    bool    FEScene::handleOverlayMessage(const FEMessage& msg)
    {
        FESceneInfo*    info    =   infoPanel();
        return  info != nullptr && info->handleMessage(msg);
    }
    void    FEScene::applySetting()
    {
        /// 相机
        if (_camera != nullptr)
            loadCameraConfig(_ctx,*_camera);
        /// 场景信息面板:字号取配置(像素),钳制在 setTextSize 内部完成,
        /// 未配置时沿用面板默认值
        if (FESceneInfo* info = infoPanel(); info != nullptr)
        {
            const   float   textSize    =   _ctx.setting().get("ui/sceneInfo/textSize").value<float>(info->textSize());
            info->setTextSize(textSize);
        }
    }
    void    FEScene::closeRunables()
    {
        /// 销毁后拒绝新任务;丢弃挂起任务可让阻塞中的 sendRunable 立即返回
        std::lock_guard<std::mutex> lock(_runableMutex);
        _runableClosed  =   true;
        std::queue<RunableTask> dropped;
        dropped.swap(_runables);
        /// 在途读取任务永远无法落地:置终态、中断读取、清空订阅(含捕获场景指针的
        /// 自摘除项),Done 不触发——静默作废语义,
        /// 避免单独调用本函数(未 destroy)时 isOpening() 永久为真。
        /// 仅主线程可触碰这些成员
        if (std::this_thread::get_id() == _mainThread)
        {
            for (auto& kv : _jobs)
            {
                kv.second->_state   =   FEReadJob::Canceled;
                if (kv.second->_task != nullptr)
                    kv.second->_task->cancel();
                kv.second->_onDone.clear();
            }
            _jobs.clear();
        }
    }
    void    FEScene::destroy()
    {
        if (_destroyed)
            return;
        _destroyed = true;
        LOG_INF("FEScene.onClose()");
        /// 先关闭跨线程队列:丢弃挂起任务会让阻塞中的 sendRunable
        /// 立即以 broken_promise 返回,避免销毁期间主线程等待卡死
        closeRunables();
        /// 场景自持任务管理器:先 join 工作线程,保证后台读取结束后再销毁设备,
        /// 否则读取期间构造的材质/纹理可能在设备销毁后释放
        if (_readTaskMgr != nullptr)
        {
            _readTaskMgr->stop();
            _readTaskMgr    =   nullptr;
        }
        /// 主题管理器先于任务管理器清空:停止新的订阅与同步分发,
        /// 已投递的异步任务仍持有快照,由随后的 _taskMgr->stop() 完成并 join
        _topicMgr.destroy();
        if (_taskMgr != nullptr)
        {
            _taskMgr->stop();
            _taskMgr    =   nullptr;
        }
        /// 相机状态写回全局配置,由 FEContext::destroy 统一落盘
        if (_camera != nullptr && _device != nullptr)
            saveCameraConfig(_ctx,*_camera);
        if (_device)
        {
            _device->waitIdle();
        }
        /// 反射探针持有 cubemap/深度等 GPU 资源,必须在 device 销毁前释放
        _probes.clear();
        /// OIT 管理器持有 PPLL SSBO 与专用管线,先于 device 释放;
        /// 同时清除全局活动指针,避免材质继续向已销毁的 SSBO 写入
        FEOITManager::setActive(nullptr);
        _oitManager     =   nullptr;
        /// 阴影深度图先于 device 释放
        _shadow         =   nullptr;
        /// 平面反射颜色/深度目标先于 device 释放
        _planarReflection = nullptr;
        /// 天空环境烘焙同样持有 cubemap/深度/私有渲染工厂,先于 device 释放
        _skyEnv         =   nullptr;
        _swapchain      =   nullptr;
        _updateQueue.queue().clear();

        _mousePoint     =   nullptr;
        _sceneInfo      =   nullptr;
        _gridNode       =   nullptr;
        /// 默认天空:Node 持有 Component,而 Component::_owner 又强引用 Node,构成引用环;
        /// 先解绑组件并清空节点上的网格/材质,保证天空资源在 device 销毁前归还
        if  (_skyNode != nullptr)
            _skyNode->clearComponent();
        _skyNode        =   nullptr;
        _sky            =   nullptr;

        _cmdPool        =   nullptr;
        _frame          =   nullptr;
        _imgDepth       =   nullptr;
        _depthView      =   nullptr;
        _imgColorMSAA   =   nullptr;
        _msaaColorView  =   nullptr;
        _sceneTex       =   nullptr;
        _sceneTexView   = nullptr;
        _sceneTexColorView = nullptr;
        /// 选中描边资源同样持有 GPU 纹理/深度/管线引用,先于 device 释放
        _selectionOutline.destroy();
        /// 纹理管理器持有登记过的纹理引用, 必须在设备销毁前归还(否则纹理析构会访问已销毁设备)
        _textureSys.clearTextures();

        for (auto  var : _factorys.objects())
        {
            var->destroy();
        }
        _factorys.clearObjects();

        /// 节点树与 FEScene 平级且归 FEContext 持有:只有活动场景销毁时才清空,
        /// 避免场景副本析构误清数据侧
        if (_ctx._scene.get() == this)
            _ctx.nodeTree().clear();

        /// 组件系统(动画/蒙皮/约束)持有蒙皮矩阵等 GPU 缓冲,观察者也可能持有网格;
        /// 这些成员的析构发生在 destroy() 之后(即 device 销毁之后),必须先显式释放,
        /// 否则会出现 "VkBuffer has not been destroyed" 并在随后释放时访问已销毁设备
        _comSysMgr.clearObjects();
        _viewerMgr.clearObjects();
        _pendingRemovals.clear();

        /// 字体持有图集纹理,属于场景纹理系统创建的 GPU 资源,须在场景资源归还前释放
        FEFontMgr::instance().clear();

        /// 内建环境(IBL 环境/辐照度/BRDF 贴图)同样持有 GPU 贴图,且 clear() 会广播
        /// 让 PBR 材质重绑(材质属于场景),因此必须在设备销毁前、场景还在时释放
        if (_ctx._environment != nullptr)
        {
            _ctx._environment->as<FEEnvironment>()->clear();
            _ctx._environment   =   nullptr;
        }

        /// 渲染图缓存了上一帧导入的附件视图:属于场景 GPU 资源,须在场景成员归还前释放
        _renderGraph.reset();

        /// 设备与渲染系统由上下文兜底持有:材质/纹理/环境/字体等设备资源挂在
        /// 上下文层,设备必须比它们活得久,这里只归还场景自己创建的资源并断开引用,
        /// 真正的销毁统一放在 FEContext::destroy 的最后一步
        if (_device != nullptr)
        {
            _device->_createNotify  =   nullptr;
            _device                 =   nullptr;
        }
        _renderSys      =   nullptr;
    }

    void    FEScene::addNodesToTree(const Nodes& nodeList)
    {
        for (auto node : nodeList)
        {
            if (node->parent() != nullptr)
                continue;
            else
                _ctx.nodeTree().addToplevelNode(node);
        }
    }
   
    void    FEScene::removeNodes(const Nodes& nodeList)
    {
        /// 仅显示侧:节点树增删归 FENodeTree,这里只摘渲染工厂与组件系统登记
        removeNodesFromSystem(nodeList);
    }
    void    FEScene::onNodeRemoved(FENode* node)
    {
        if (node == nullptr)
            return;
        /// 强引用挂起:结算前节点不能被释放
        _pendingRemovals.emplace(Object(const_cast<FENode*>(node)));
    }
    bool    FEScene::isNodeInTree(const Node& node) const
    {
        if (node == nullptr)
            return  false;
        if (node->parent() != nullptr)
            return  true;
        const   auto&   tops    =   _ctx.nodeTree().topLevelNodes();
        return  std::find(tops.begin(),tops.end(),node) != tops.end();
    }
    void    FEScene::flushPendingRemovals()
    {
        if (_pendingRemovals.empty())
            return;
        /// 先取走快照:摘除过程中节点析构可能再次触发移除事件
        ObjectUSet  pending =   std::move(_pendingRemovals);
        _pendingRemovals.clear();
        Nodes       removed;
        for (auto& obj : pending)
        {
            Node    node    =   const_cast<FENode*>(static_cast<const FENode*>(obj.get()));
            /// reparent 往返:节点仍在树里,不能摘显示侧登记
            if (node == nullptr || isNodeInTree(node))
                continue;
            removed.emplace_back(node);
        }
        if (!removed.empty())
            removeNodesFromSystem(removed);
    }
   
    namespace
    {
        /// <summary>
        /// 组件分发收集结果:一次遍历节点树,把四类组件分别归入各自的列表
        /// </summary>
        struct  DispatchComponents
        {
            /// <summary>
            /// 动画组件
            /// </summary>
            Components  _anims;
            /// <summary>
            /// 约束组件
            /// </summary>
            Components  _constraints;
            /// <summary>
            /// 蒙皮组件
            /// </summary>
            Components  _skins;
            /// <summary>
            /// 输入组件
            /// </summary>
            Components  _inputs;
        };
        /// <summary>
        /// 递归收集节点及其子节点上的分发类组件
        /// </summary>
        /// <param name="node">遍历起点节点</param>
        /// <param name="result">输出的分类组件列表</param>
        void    collectDispatchComponents(const Node& node,DispatchComponents& result)
        {
            if (node == nullptr)
                return;
            for (auto& com : node->components())
            {
                /// 与按类型逐个分发的语义保持一致:一个组件可能同时属于多个系统,
                /// 因此各类型独立判定而不是互斥分流
                if (com->cast<FEAnimation >() != nullptr)    result._anims.emplace_back(com);
                if (com->cast<FEConstraint>() != nullptr)    result._constraints.emplace_back(com);
                if (com->cast<FESkin      >() != nullptr)    result._skins.emplace_back(com);
                if (com->cast<FEInput     >() != nullptr)    result._inputs.emplace_back(com);
            }
            for (auto object : node->children())
            {
                Node    child   =   object->as<FENode>();
                if (child != nullptr)
                    collectDispatchComponents(child,result);
            }
        }
    }
    void    FEScene::dispatchNodesToSystem(const Nodes& nodeList,DispatchResult* result,const DispatchOption& option)
    {
        addNodesToFactory(nodeList,result,option);
        /// 组件分发:四类组件原先各做一遍全树遍历(仅取数为 0 也要整树扫描),
        /// 这里合并为一次遍历后按类型分流
        DispatchComponents  coms;
        for (auto& node : nodeList)
            collectDispatchComponents(node,coms);
        dispatchComponents(_comSysMgr,coms._anims);
        dispatchComponents(_comSysMgr,coms._constraints);
        dispatchComponents(_comSysMgr,coms._skins);
        dispatchComponents(_comSysMgr,coms._inputs);
        /// transmission 场景折射纹理由 PBR 材质渲染时自取自用(见 FEMaterialPBR::refreshSceneTexture)
    }

    void    FEScene::removeNodesFromSystem(const Nodes& nodeList)
    {
        FEFactoryRender::removeNodesFromFactory(*this,nodeList);
        removeFromSystem<FEAnimation>(_comSysMgr,nodeList);
        removeFromSystem<FEConstraint>(_comSysMgr,nodeList);
        removeFromSystem<FESkin>(_comSysMgr,nodeList);
        removeFromSystem<FEInput>(_comSysMgr,nodeList);
    }

    void    FEScene::updateNodesToSystem(const Nodes& nodeList)
    {
        /// 渲染侧:归属失效的子树重挂到正确的工厂/组,其余节点增量刷新实例数据
        /// 组件侧不再由事件回填 _updateList:事件已由 eventsChangedNode 直接分发给
        /// FESkinSys 等订阅者,回填同一批宿主节点只会形成组件系统自续回环
        FEFactoryRender::updateNodesToSystem(*this,nodeList);
    }

    size_t  FEScene::postRunable(QueueItems items)
    {
        const   size_t  count   =   items.size();
        if (count == 0)
            return  0;
        std::lock_guard<std::mutex> lock(_runableMutex);
        if (_runableClosed)
            return  0;
        _runables.emplace([this, items = std::move(items)]() mutable
        {
            runItems(items);
        });
        return  count;
    }

    size_t  FEScene::sendRunable(QueueItems items)
    {
        const   size_t  count   =   items.size();
        if (count == 0)
            return  0;
        /// 同线程直调:与 SendMessage 对同线程窗口过程的处理一致,
        /// 也避免"投递后排队等自己执行"的死锁
        if (std::this_thread::get_id() == _mainThread)
        {
            {
                std::lock_guard<std::mutex> lock(_runableMutex);
                if (_runableClosed)
                    return  0;
            }
            return  runItems(items);
        }

        auto    task    =   std::make_shared<std::packaged_task<size_t()>>(
            [this, items = std::move(items)]() mutable
            {
                return  runItems(items);
            });
        auto    future  =   task->get_future();
        {
            std::lock_guard<std::mutex> lock(_runableMutex);
            if (_runableClosed)
                return  0;
            _runables.emplace([task]{ (*task)(); });
        }
        try
        {
            return  future.get();
        }
        catch (const std::future_error&)
        {
            /// 场景销毁时队列被整体丢弃,packaged_task 随之析构,
            /// promise 被破坏:这里立即返回 0,而不是永久阻塞
            return  0;
        }
    }

    size_t  FEScene::runItems(QueueItems& items)
    {
        size_t  executed    =   0;
        for (auto& item : items)
        {
            if (item == nullptr || !item->_runable)
                continue;
            item->_runable();
            ++executed;
        }
        /// 执行完立即释放队列项,不必等整批闭包析构
        items.clear();
        return  executed;
    }

    void    FEScene::pumpRunables()
    {
        /// 先摘走当前挂起项,锁外执行:执行体内部可以继续投递,
        /// 新投递项进入下一轮,不会与本次派发互相阻塞
        std::queue<RunableTask> batch;
        {
            std::lock_guard<std::mutex> lock(_runableMutex);
            batch.swap(_runables);
        }
        while (!batch.empty())
        {
            auto    task    =   std::move(batch.front());
            batch.pop();
            if (task)
                task();
        }
    }

    void    FEScene::onFrameStart()
    {
        /// 跨线程投递项在帧首统一执行;必须早于 _swapchain 判空,
        /// 否则场景未初始化时阻塞中的 sendRunable 会一直等不到执行
        pumpRunables();
        /// 先把数据侧挂起的移除结算掉,再开帧:保证被删节点不会多渲染一帧
        flushPendingRemovals();
        if (_swapchain == nullptr)
            return;
        _frame  =   _swapchain->acquireNextFrame(UINT64_MAX);
        _ctx.setDeltaTime(_timestamp.second());
        _timestamp.update();

        if (_frame == nullptr)
            return;
        /// 自动化截图:刚 acquire 到的图像在记录本帧命令之前回读,
        /// 之后的 beginRender 会把布局切回色附件,不会影响本帧渲染
        if (_capturePending)
        {
            _capturePending =   false;
            _captureReady   =   false;
            GImage  image   =   _swapchain->colorImage();
            if (image != nullptr)
            {
                const   auto&   ci  =   image->cInfo();
                const   size_t  need=   size_t(ci._width) * size_t(ci._height) * 4;
                if (need != 0)
                {
                    _capturePixels.assign(need,0);
                    _captureReady   =   readPixels(_capturePixels.data(),uint64(need));
                    if (_captureReady)
                        _captureSize    =   uint2(ci._width,ci._height);
                    else
                        _capturePixels.clear();
                }
            }
        }
        /// 帧序号递增:材质按帧节流查询场景折射纹理(见 FEMaterialPBR::refreshSceneTexture)
        _ctx.nextFrame();
        /// 无论 cmd 是否存在, 都要先等待并重置 fence,
        /// 防止上一帧的信号量/fence 处于 pending 状态导致后续 acquire 失败
        _frame->reset();
        if (_frame->_cmd == nullptr)
        {
            _frame->_cmd    =   _cmdPool->createCmd();
        }
        if (_frame->_cmd)
        {
            _frame->_cmd->reset();
            _frame->_cmd->begin();
        }

    }
    bool    FEScene::anyTransmissionMaterial()
    {
        for (auto& fac : _factorys.objects())
        {
            if (fac && fac->hasTransmissionMaterial())
                return  true;
        }
        return  false;
    }
    void    FEScene::onFrameUpdate()
    {
        flushPendingRemovals();
        if (_frame == nullptr || _frame->_cmd == nullptr)
            return;
        /// all componentSys for update
        /// 复制一份
        auto    comSyss     =   _comSysMgr.objects();
        /// 按照优先级排序
        std::sort(comSyss.begin(),comSyss.end(),[](const ComponentSys& left,const ComponentSys& right)
        {
            auto    prioLeft    =   left->priority(FEFactory::PT_Update);
            auto    prioRight   =   right->priority(FEFactory::PT_Update);
            if(prioLeft.priority() == prioRight.priority())
                return  prioLeft.order() < prioRight.order();
            else
                return  prioLeft.priority() <  prioRight.priority();
        });
        
        for (auto& var : comSyss)
        {
            var->update(_ctx.deltaTime());
            /// 组件更新过程中收集的脏节点由各系统自己显式刷新
            var->updateObjectList();
        }

        /// 默认天空节点只挂了 resident 渲染工厂,没有注册进组件系统(不参与剔除与 clear),
        /// 所以组件系统的循环不会驱动它。云动画时间(_anim.x)与自动日升日落都依赖 update(),
        /// 必须在这里单独推进一步,否则云速/自动太阳设了也没有效果。
        if (_sky != nullptr)
        {
            _sky->update(_ctx.deltaTime());
        }

        /// 渲染工厂
        auto    factorys    =   _factorys.objects();
        /// 按照优先级排序
        std::sort(factorys.begin(),factorys.end(),[](const FactoryRender& left,const FactoryRender& right)
        {
            auto    prioLeft    =   left->priority(FEFactory::PT_Update);
            auto    prioRight   =   right->priority(FEFactory::PT_Update);
            if(prioLeft.priority() == prioRight.priority())
                return  prioLeft.order() < prioRight.order();
            else
                return  prioLeft.priority() <  prioRight.priority();
        });
        /// 更新
        aabb3dr aabb;
        for (auto& var : factorys)
        {
            var->update(_frame->_cmd);
            aabb.merge(var->aabb());
        }
        auto    diff    =   _camera->getEye() - aabb.center();
        auto    vSize   =   (std::max)(aabb.getSize().x,aabb.getSize().y);
                vSize   =   (std::max)(vSize,aabb.getSize().z);
        auto    length  =   FE::length(diff) + vSize;
        _camera->setFar(length);
        _camera->update();

        _updateQueue.update(_frame->_cmd);

        for (auto viewer : _viewerMgr.objects())
        {
            FEFramInfo  info    =  {0,_frame->_cmd};
            viewer->onMessage(MsgUpdate(info));
        }
    }
    /// <summary>
    /// 渲染趟描述:帧图语义的唯一事实来源(scene 决定,工厂只按队列区间执行)
    /// </summary>
    namespace
    {
        /// 折射/不透明预趟:只画不透明段,不叠 UI
        FERenderPassInfo    passOpaque()
        {
            FERenderPassInfo    pass;
            pass._queueMin  =   RenderQueue::RQ_OPAQUE_BEGIN;
            pass._queueMax  =   RenderQueue::RQ_OPAQUE_END;
            pass._drawUi    =   false;
            return  pass;
        }
        /// OIT 主趟:不透明段 + transmission 玻璃段。
        /// transmission 玻璃不进 OIT:其着色已按"不透明写出"(alpha=1),进链表
        /// 只会得到整像素覆盖;而收集趟深度测试是逐采样的(4x MSAA),只要 1 个
        /// 采样通过,合成趟就把玻璃色写满 4 个采样,掠射/相交处会出现硬边亮线。
        /// 放在本趟按 pbrBlend 绘制,借 MSAA 逐采样覆盖得到正确边缘遮挡
        FERenderPassInfo    passOitMain()
        {
            FERenderPassInfo    pass;
            pass._queueMin  =   RenderQueue::RQ_OPAQUE_BEGIN;
            pass._queueMax  =   RenderQueue::RQ_TRANSMISSION_END;
            return  pass;
        }
        /// OIT 收集趟:只把混合段写进透明层,无颜色输出、不叠 UI
        FERenderPassInfo    passOitList()
        {
            FERenderPassInfo    pass;
            pass._queueMin  =   RenderQueue::RQ_BLEND_BEGIN;
            pass._queueMax  =   RenderQueue::RQ_BLEND_END;
            pass._colorAttachmentCount  =   0;
            /// 本趟输出只有深度测试 + 透明层 SSBO,没有颜色附件
            pass._outputs   =   FEPipelineOutput::FE_PO_DEPTH | FEPipelineOutput::FE_PO_OIT_STORAGE;
            pass._drawUi    =   false;
            return  pass;
        }
    }

    void    FEScene::onFrameRender()
    {
        if (_frame == nullptr)
            return;
        uint    width       =   _size.x;
        uint    height      =   _size.y;
        /// 多采样时渲染到 MSAA 颜色目标,结束时解析到交换链/离屏颜色目标
        GImgView    colorTarget =   _msaaColorView ? _msaaColorView : _frame->_imageViewer;
        FECmdBuffer::RenderInfo  rsInfo  =   {};
        rsInfo._depth       =   _depthView;
        rsInfo._colors      =   {colorTarget};
        rsInfo._colorCount  =   1;
        rsInfo._sampleCount =   _sampleCount;
        rsInfo._colorFormats[0] =   swapchainColorFormat();
        rsInfo._depthFormat     =   _depthView ? FMT_D32_S8_UNORM : FMT_NONE;
        rsInfo._stencilFormat   =   rsInfo._depthFormat;
        rsInfo._outputs         =   FEPipelineOutput::FE_PO_COLOR | FEPipelineOutput::FE_PO_DEPTH;
        if (_msaaColorView)
            rsInfo._resolveColors   =   {_frame->_imageViewer};
        rsInfo._clearColor  =   _clearColor;
        rsInfo._rect.set(0,0,width,height);

        auto    cmd = _frame->_cmd;

        /// 天空环境烘焙:把程序化天空渲进 cubemap,PBR 采样代替逐像素解析求值。
        /// 天空外观参数变化时立即重烘,云动画按约 12Hz 限频重烘。
        /// 烘焙会改写全局相机 UBO,结束后必须恢复主相机数据
        if (multiPassEnabled() && _skyEnv != nullptr && _skyEnv->isValid())
        {
            FESkyComponent* skyComp =   sky();
            /// 暂停周期性重烘:原先按 1/15s 限频,但帧率低于 15fps 时等于每帧都烘一次,
            /// 单帧要重画 6 面 × 8 级 mip,开销与整帧不相称。
            /// 现在只在天空外观参数变化(consumeEnvDirty)时重烘,云动画时间不再推动重烘
            if (skyComp != nullptr && skyComp->consumeEnvDirty())
            {
                if (_skyEnv->bake(*this,cmd))
                    applySkyEnvironment();
                writeCameraData(cmd,_camera);
            }
        }

        /// 反射探针:主趟之前逐面捕获 cubemap。捕获会改写全局相机 UBO,
        /// 结束后必须重写主相机数据,否则主画面会用最后一面探针相机渲染
        if (multiPassEnabled() && !_probes.empty())
        {
            for (auto& probe : _probes)
            {
                probe->capture(*this,cmd);
            }
            writeCameraData(cmd,_camera);
        }

        /// 阴影趟:主趟之前把投影物渲染到深度图,并更新全局阴影矩阵。
        /// 阴影着色器为 SPIR-V(Vulkan),WebGPU 后端待补充 WGSL 后再启用
        if (multiPassEnabled() && _shadow != nullptr && _shadow->enabled() && _rendererId == RS_VULKAN)
        {
            _shadow->update(*this);
            _shadow->record(cmd,*this);
        }

        /// 平面镜面反射:主趟之前把不透明场景渲染到半分辨率反射纹理。
        /// 反射相机会改写全局相机 UBO,结束后必须恢复主相机
        if (multiPassEnabled() && _planarReflection != nullptr && _planarReflection->isValid()
            && _planarReflectionEnabled && _rendererId == RS_VULKAN)
        {
            _planarReflection->update(*this);
            if (_planarReflection->record(cmd,*this))
                writeCameraData(cmd,_camera);
        }

        if (multiPassEnabled() && _oitManager)
        {
            // ===== OIT: 透明物体统一逐像素排序(PPLL),三趟渲染 =====
            /// OIT 合成趟会把透明片元(点云/玻璃等)覆盖到主趟画面上,
            /// 叠加 UI(场景信息面板)若在主趟绘制会被整体盖住;
            /// 这里让面板主趟跳过,改在合成趟之后单独绘制
            FESceneInfo*    panel   =   infoPanel();
            if (panel != nullptr)
                panel->setDeferToUiPass(true);


            // 1. 每帧清零 OIT SSBO
            _oitManager->resetFrame(cmd);
            _oitManager->barrierToGeometry(cmd);


            // 2. transmission 场景折射预趟:OIT 模式下玻璃同样在 shader 中
            //    采样 sceneTex 折射,先把不透明场景渲进 sceneTex(趟描述只放
            //    GC_OPAQUE 组),否则 LIST 趟的玻璃折射采样到的是黑/占位纹理
            if (_sceneTexView && anyTransmissionMaterial())
            {
                FECmdBuffer::RenderInfo p1Info  =   rsInfo;
                /// 多采样:深度也是多采样,预趟必须同样渲染到 MSAA 目标后解析到 sceneTex
                if (_msaaColorView)
                    p1Info._resolveColors   =   {_sceneTexColorView ? _sceneTexColorView : _sceneTexView};
                else
                    p1Info._colors          =   {_sceneTexColorView ? _sceneTexColorView : _sceneTexView};
                cmd->beginRender(p1Info);
                for (auto viewer : _viewerMgr.objects())
                {
                    FEFramInfo  info(0,cmd,passOpaque());
                    viewer->onMessage(MsgRender(info));
                }
                /// endRender 把 sceneTex 从 COLOR_ATTACHMENT 转入 SHADER_READ_ONLY
                /// (VK 端按 usage 自动选择,见 VKCmdBuffer::endRender)
                cmd->endRender(p1Info);
                /// 生成 sceneTex mip 链(mip0 之外的级别,供粗糙透射按 lod 采样)
                if (_sceneTex && _sceneTex->mips() > 1)
                    cmd->generateMips(_sceneTexView);
            }


            // 3. 主趟：不透明物体（清 color + depth，写入不透明深度供几何趟遮挡测试）
            cmd->beginRender(rsInfo);
            for (auto viewer : _viewerMgr.objects())
            {
                FEFramInfo  info(0,cmd,passOitMain());
                viewer->onMessage(MsgRender(info));
            }
            cmd->endRender(rsInfo);


            // 4. 几何趟:alpha 混合与 OIT 物体收集进链表
            //    (transmission 玻璃不进链表,已在主趟第二遍按混合绘制;
            //     本趟无 color 输出,depth LOAD 保留不透明深度)
            FECmdBuffer::RenderInfo geoInfo = rsInfo;
            /// 本趟无颜色输出:用 colorCount=0 表达。
            /// 保留 _colors 视图:WebGPU 的 render pass 必须挂一张颜色附件,
            /// 后端按 colorCount==0 选择 Load/Store 语义,而不是移除附件
            geoInfo._colorCount =   0;
            geoInfo._outputs    =   FEPipelineOutput::FE_PO_DEPTH;
            geoInfo._loadDepth  =   true;   // depthTest ON / depthWrite OFF，测不透明深度
            cmd->beginRender(geoInfo);
            /// 透明层 SSBO 描述符集是趟级全局绑定,由建趟方附加;
            /// 渲染工厂只按 set 顺序绑定,不再认识 OIT
            FEPassBindings  listBindings;
            listBindings.globalDSets().push_back(_oitManager->listDSet());
            FERenderPassInfo    listPass    =   passOitList();
            /// 收集趟状态:无颜色输出、不写深度,片元改写入透明层 SSBO。
            /// 趟级全局布局(set 1)显式追加到材质布局之后,由材质按状态建管线。
            FEPassDesc          listDesc;
            listDesc._id                            =   FE_PASS_ID("oit");
            listDesc._state._depthTest              =   true;
            listDesc._state._depthWrite             =   false;
            listDesc._state._blend                  =   false;
            listDesc._state._shaderPass             =   "oit";
            listDesc._state._colorAttachmentCount   =   0;
            listDesc._state._sampleCount            =   _oitManager->sampleCount();
            listDesc._state._extraLayouts           =   {_oitManager->listLayout()};
            listPass._bindings              =   &listBindings;
            listPass._materialDesc          =   &listDesc;
            for (auto viewer : _viewerMgr.objects())
            {
                FEFramInfo  info(0,cmd,listPass);
                viewer->onMessage(MsgRender(info));
            }
            cmd->endRender(geoInfo);


            // 5. Barrier：Geometry Pass 写完 SSBO → Color Pass 读取
            _oitManager->barrierToColor(cmd);


            // 6. 合成趟：color LOAD（保留主趟画面），画全屏三角形从链表合成透明层
            FECmdBuffer::RenderInfo compInfo    =   rsInfo;
            compInfo._loadColor     =   true;
            /// 合成不做深度测试:清空深度附件,用 depthFormat=FMT_NONE 表达
            compInfo._depth         =   nullptr;
            compInfo._depthFormat   =   FMT_NONE;
            compInfo._stencilFormat =   FMT_NONE;
            compInfo._outputs       =   FEPipelineOutput::FE_PO_COLOR;
            cmd->beginRender(compInfo);

            auto colorPipeline = _oitManager->colorPipeline();
            auto colorDSets    = _oitManager->colorDSets();
            if (colorPipeline && !colorDSets.empty())
            {
                _oitManager->composite(cmd);
            }
            
            cmd->endRender(compInfo);

            /// 6b. 选中描边:遮罩趟 + 全屏边缘合成
            if (_selectionOutline.anySelected() && _selectionOutline.renderMask(cmd))
                _selectionOutline.composite(cmd,rsInfo);

            /// 7. 叠加 UI 趟:OIT 合成在最后执行,合成完成后单独重绘场景信息面板
            if (panel != nullptr)
            {
                panel->setDeferToUiPass(false);
                FECmdBuffer::RenderInfo uiInfo  =   rsInfo;
                uiInfo._loadColor   =   true;
                /// 不能跳过深度附件:progress/text 管线都按 D32_SFLOAT_S8_UINT
                /// 创建(dynamic rendering 的 depthAttachmentFormat 写死),
                /// 没有深度附件时管线与渲染趟不兼容。深度测试本身由管线关闭/或
                /// 屏幕叠加 z=0 恒通过,不会遮挡 UI
                uiInfo._loadDepth   =   true;
                cmd->beginRender(uiInfo);
                panel->renderUi(cmd);
                cmd->endRender(uiInfo);
            }

        }
        else if (multiPassEnabled() && _sceneTexView && anyTransmissionMaterial())
        {
            // ===== transmission 场景折射:双趟渲染 =====
            // pass1: 仅不透明场景 → sceneTex(趟描述只放 GC_OPAQUE 组)
            FECmdBuffer::RenderInfo p1Info  =   rsInfo;
            /// 多采样:深度也是多采样,pass1 必须同样渲染到 MSAA 目标后再解析到 sceneTex
            if (_msaaColorView)
                p1Info._resolveColors   =   {_sceneTexColorView ? _sceneTexColorView : _sceneTexView};
            else
                p1Info._colors          =   {_sceneTexColorView ? _sceneTexColorView : _sceneTexView};
            cmd->beginRender(p1Info);
            for (auto viewer : _viewerMgr.objects())
            {
                FEFramInfo  info(0,cmd,passOpaque());
                viewer->onMessage(MsgRender(info));
            }
            /// endRender 把 sceneTex 从 COLOR_ATTACHMENT 转入 SHADER_READ_ONLY
            /// (VK 端按 usage 自动选择,见 VKCmdBuffer::endRender)
            cmd->endRender(p1Info);
            /// 生成 sceneTex mip 链(mip0 之外的级别,供粗糙透射按 lod 采样)
            if (_sceneTex && _sceneTex->mips() > 1)
                cmd->generateMips(_sceneTexView);

            // pass2: 全量渲染 → swapchain(透明材质在 shader 中采样 sceneTex 折射)
            cmd->beginRender(rsInfo);
            for (auto viewer : _viewerMgr.objects())
            {
                FEFramInfo  info(0,cmd);
                viewer->onMessage(MsgRender(info));
            }
            cmd->endRender(rsInfo);

            /// 选中描边:遮罩趟 + 全屏边缘合成
            if (_selectionOutline.anySelected() && _selectionOutline.renderMask(cmd))
                _selectionOutline.composite(cmd,rsInfo);
        }
        else
        {
            // ===== 默认单趟渲染：交由 RDG 建图/编译/执行 =====
            FESceneRenderGraph::FrameTargets   targets;
            targets._width      =   width;
            targets._height     =   height;
            targets._color      =   colorTarget;
            targets._resolve    =   _msaaColorView ? _frame->_imageViewer : nullptr;
            targets._depth      =   _depthView;
            targets._clearColor =   _clearColor;

            _renderGraph.build(*this,targets);
            if (_renderGraph.compile())
            {
                _renderGraph.execute(cmd);
            }
            else if (!_rdgFailureLogged)
            {
                _rdgFailureLogged   =   true;
                String  message;
                for (const auto& err : _renderGraph.errors())
                    message +=  err + "\n";
                LOG_ERR("FEScene default pass graph compile failed:\n%s",message.c_str());
            }
            /// 选中描边已作为图内 pass(SelectionMask + SelectionComposite)
            /// 由 FESceneRenderGraph 在 Scene 与 UI 之间执行
        }
        
    }
    void    FEScene::onFrameEnd()
    {
        /// 帧级唯一清标志点:所有事件监听者与渲染工厂均已消费完毕,此时统一清
        /// ModifyValue,使下一帧 update/fireChanged 守卫短路,断绝事件自续回环。
        /// 放在 _frame 判空之前,避免无渲染帧时标志残留
        if (!_dirtyNodes.empty())
        {
            std::sort(_dirtyNodes.begin(),_dirtyNodes.end(),
                      [](const Node& l,const Node& r){ return l.get() < r.get(); });
            _dirtyNodes.erase(std::unique(_dirtyNodes.begin(),_dirtyNodes.end(),
                                          [](const Node& l,const Node& r){ return l.get() == r.get(); }),
                              _dirtyNodes.end());
            for (auto& node : _dirtyNodes)
                node->flags().removeFlag(FENode::ModifyValue);
            _dirtyNodes.clear();
        }
        if (_frame == nullptr || _frame->_cmd == nullptr)
            return;
        if (_frame && _frame->_cmd )
            _frame->_cmd->end();
        /// 获取所有渲染工厂
        auto&   factorys    =   _factorys.objects();
        /// 清除所有标记
        /// 不能在工厂中清除,一个节点可能被多个工厂引用
        for (auto var : factorys)
        {
            var->clearFlagBits();
        }
        auto    queue   =   _device->queueGraphic();
        /// 本帧累积的贴图上传在此统一提交一次;随后渲染提交等待其 timeline 值,
        /// 不再逐纹理 vkQueueWaitIdle/vkDeviceWaitIdle
        _device->flushUploads();
        FEQueue::SubmitInfo smInfo;
        smInfo._frame   =   _frame;
        queue->submit(1,&smInfo);
        FESwapchain::PresentInfo    info    =   {};
        info._frame     =   _frame;
        info._queue     =   queue;
        _swapchain->queuePresent(info);
    }

    void    FEScene::renderFrame()
    {
        /// 与后台加载线程的 GPU 资源创建互斥(见 FEDevice::gpuMutex)
        static  FEMutex     sNoDevice;
        FEMutex&            gpuLock =   (_device != nullptr) ? _device->gpuMutex() : sNoDevice;
        {
            FEMutex::ScopeLock  lock(gpuLock);
            onFrameStart();
            onFrameUpdate();
            onFrameRender();
        }
        /// 提交与 GPU 等待放在锁外,避免阻塞后台加载线程
        onFrameEnd();
        /// 无头/离线场景:等待 GPU 完成,保证随后回读的像素有效
        if (_device)
            _device->waitIdle();
    }

    bool    FEScene::readPixels(void* dst,uint64 size)
    {
        if (_device == nullptr || _swapchain == nullptr)
            return  false;
        GImage  image   =   _swapchain->colorImage();
        if (image == nullptr)
            return  false;
        return  _device->readbackImage(image,dst,size,_frame);
    }

    void    FEScene::requestCapture()
    {
        _capturePending =   true;
        _captureReady   =   false;
    }

    bool    FEScene::takeCapture(std::vector<unsigned char>& pixels)
    {
        if (!_captureReady || _capturePixels.empty())
            return  false;
        pixels  =   _capturePixels;
        _captureReady   =   false;
        return  true;
    }

    void    FEScene::resize(uint width,uint height)
    {
        resize(MsgResize(uint2(width,height)));
    }

    ReflectionProbe FEScene::createReflectionProbe(Node owner,uint size)
    {
        if (_device == nullptr)
            return  nullptr;
        ReflectionProbe probe   =   new FEReflectionProbe(_ctx);
        if (!probe->setup(owner,swapchainColorFormat(),size))
        {
            LOG_ERR("FEScene::createReflectionProbe failed");
            return  nullptr;
        }
        _probes.push_back(probe);
        return  probe;
    }

    void    FEScene::writeCameraData(CMDPtr cmd,const Camera& camera)
    {
        if (_device == nullptr || cmd == nullptr || camera == nullptr)
            return;
        auto    cached  =   _device->queryCache(FEConstUuid::CameraUBOId);
        GPUBuffer   gpu =   (cached != nullptr) ? cached->as<FEGPUBuffer>() : nullptr;
        if (gpu == nullptr)
            return;

        CameraData  data;
        mat4r       view        =   camera->getView();
        mat4r       proj        =   camera->getProject();
        mat4r       vp          =   proj * view;
        real3       eye         =   camera->getEye();

        data._v                 =   view;
        data._p                 =   proj;
        data._vp                =   vp;
        data._offset.x          =   (int)eye.x;
        data._offset.y          =   (int)eye.y;
        data._offset.z          =   (int)eye.z;
        data._offset.w          =   0;
        data._decimal.x         =   float(eye.x - data._offset.x);
        data._decimal.y         =   float(eye.y - data._offset.y);
        data._decimal.z         =   float(eye.z - data._offset.z);
        data._decimal.w         =   0;

        mat4r   matOffset       =   glm::translate(mat4r(1),real3(data._offset.x, data._offset.y, data._offset.z));
        data._offsetVp          =   vp * matOffset;
        data._upDir             =   float4(float3(camera->getUp()),    0.0f);
        data._rightDir          =   float4(float3(camera->getRight()), 0.0f);

        /// 必须用 updateBuffer:它把数据内联进命令流(录制时固化)。
        /// 若用 copyBuffer 从 host 缓冲拷贝,同一帧内多次写入(反射探针逐面切换相机)
        /// 在提交时只会读到最后一帧内容,所有面都会用同一台相机渲染
        cmd->updateBuffer(gpu,&data,sizeof(CameraData),0);
    }

    void    FEScene::onMessage(const FEMessage& msgIn)
    {
        /// 主线程的更新/渲染与后台加载线程的 GPU 资源创建互斥,
        /// 避免并发访问同一图形队列(见 FEDevice::gpuMutex)
        static  FEMutex     sNoDevice;
        FEMutex&            gpuLock =   (_device != nullptr) ? _device->gpuMutex() : sNoDevice;
        switch(msgIn.msgId())
        {
        case MSG_CLOSE  :
            destroy();
            break;
        case MSG_RESIZE :
            {
                FEMutex::ScopeLock  lock(gpuLock);
                resize(static_cast<const MsgResize&>(msgIn));
                break;
            }
        case MSG_LBUTTON_DOWN:
        case MSG_RBUTTON_DOWN:
        case MSG_LBUTTON_UP:
        case MSG_RBUTTON_UP:
        case MSG_LBUTTON_DBCLICK:
        case MSG_MOUSE_WHEEL:
        case MSG_MOUSE_MOVE:
        case MSG_KEYDOWN:
        case MSG_KEYUP:
            /// 命中信息显示面板的按下/拖动/抬起/双击由面板消费,其余透传 viewer
            if (FESceneInfo* info  =   infoPanel())
                if (info->handleMessage(msgIn))
                    break;
            if (_viewerMgr.activeViewer())
                _viewerMgr.activeViewer()->onMessage(msgIn);
            break;
        case MSG_UPDATE :
            {
                FEMutex::ScopeLock  lock(gpuLock);
                onFrameStart();
                onFrameUpdate();
                break;
            }
        case MSG_RENDER:
            {
                {
                    FEMutex::ScopeLock  lock(gpuLock);
                    onFrameRender();
                }
                /// 提交/呈现/等待 GPU 帧完成都移出 gpuMutex:
                /// 否则后台加载线程(解析、创建纹理)会被整个 GPU 帧阻塞
                onFrameEnd();
                break;
            }
        }
    }

    void    FEScene::onNodePropChanged(FENode* pNode,const void* source)
    {
        UNUSED(source);
        Node    node    =   (FENode*)pNode;
        /// 状态位(含选中标记 FLAG_SELECTED)变化后描边缓存需要重算,
        /// 避免描边开关每帧递归扫描整棵节点树
        if (node != nullptr && node->flags().hasFlag(FENode::FLAG_PROP_STATE))
            _selectionOutline.invalidateSelection();
        updateNodesToSystem({node});
    }
    bool    FEScene::open(const char* fepj)
    {
        if (fepj == nullptr)
        {
            LOG_ERR("open(nullptr).");
            return  false;
        }
        assert(std::this_thread::get_id() == _mainThread);
        if (_destroyed)
        {
            LOG_ERR("FEScene.open(%s): scene is destroyed.",fepj);
            return  false;
        }
        LOG_INF("FEScene.open(%s)",fepj);
        /// 同步打开同样替换场景:先作废在途的异步请求,避免其随后落地覆盖
        cancelOpen();

        auto    reader  =   createProjectReader(_ctx);
        if (reader == nullptr)
        {
            LOG_ERR("No suitable file parser could be located to read the file.");
            return  false;
        }
        String  file    =   fepj;
        auto    objects =   reader->readFiles({file});
        if (objects.empty())
        {
            LOG_ERR("reader->readFiles(%s) return null.",fepj);
            return  false;
        }
        return  applyNodes(file,true,std::move(objects));
    }
    TaskMgr FEScene::taskMgr()
    {
        if (_destroyed)
            return  nullptr;
        if (_taskMgr == nullptr)
            _taskMgr    =   new FETaskMgr(1);
        return  _taskMgr;
    }
    FETopicMgr& FEScene::topicMgr()
    {
        /// 首次访问时绑定场景可执行队列:异步发布转为下一帧帧首在主线程分发,
        /// 未使用主题的场景不会创建额外任务线程
        if (!_destroyed && !_topicMgr.hasTaskPoster())
        {
            _topicMgr.setTaskPoster([this](TopicJob job) -> bool
            {
                if (!job || _destroyed)
                    return  false;
                QueueItem   item    =   new FEQueueItem();
                item->_runable  +=  [job = std::move(job)]() mutable
                {
                    job();
                };
                QueueItems  items;
                items.push_back(std::move(item));
                return  postRunable(std::move(items)) > 0;
            });
        }
        return  _topicMgr;
    }
    ReadJob FEScene::openAsync(const char* fepj)
    {
        if (fepj == nullptr)
        {
            LOG_ERR("openAsync(nullptr).");
            return  nullptr;
        }
        assert(std::this_thread::get_id() == _mainThread);
        if (_destroyed)
        {
            LOG_ERR("FEScene.openAsync(%s): scene is destroyed.",fepj);
            return  nullptr;
        }
        /// 可执行队列已关闭(单独调用 closeRunables 或 destroy):
        /// 结果再也投递不到主线程,落地永远不会发生,直接拒绝
        {
            std::lock_guard<std::mutex> lock(_runableMutex);
            if (_runableClosed)
            {
                LOG_ERR("FEScene.openAsync(%s): runable queue is closed.",fepj);
                return  nullptr;
            }
        }
        auto    reader  =   createProjectReader(_ctx);
        if (reader == nullptr)
        {
            LOG_ERR("No suitable file parser could be located to read the file.");
            return  nullptr;
        }
        LOG_INF("FEScene.openAsync(%s)",fepj);
        String  file    =   fepj;
        /// 单飞行:先摘除在途 Open/Import(置终态并中断读取,暂不触发 Done),
        /// 新任务入表后再统一触发 Done(false):回调里重入 openAsync 会再取代刚入表的任务,
        /// 最后受理者胜出,受理过程中不存在半成状态
        std::vector<ReadJob>    replaced;
        dropReadingJobs(false,&replaced);
        Task    task    =   reader.get();
        ReadJob job     =   submitReadJob(file,FEReadJob::Open,task);
        for (auto& var : replaced)
            var->_onDone(false,Nodes());
        return  job;
    }
    ReadJob FEScene::importModelAsync(const char* file)
    {
        if (file == nullptr)
        {
            LOG_ERR("importModelAsync(nullptr).");
            return  nullptr;
        }
        assert(std::this_thread::get_id() == _mainThread);
        if (_destroyed)
        {
            LOG_ERR("FEScene.importModelAsync(%s): scene is destroyed.",file);
            return  nullptr;
        }
        {
            std::lock_guard<std::mutex> lock(_runableMutex);
            if (_runableClosed)
            {
                LOG_ERR("FEScene.importModelAsync(%s): runable queue is closed.",file);
                return  nullptr;
            }
        }
        /// 打开请求落地会清空场景,导入结果会一并被抹掉:拒绝
        if (isOpening())
        {
            LOG_ERR("FEScene.importModelAsync(%s): an open request is in flight.",file);
            return  nullptr;
        }
        /// 扩展名 -> 格式注册表 -> 模型类读取器(与编辑器"导入模型"同源,不写死格式列表)
        namespace fs = std::filesystem;
        String  ext     =   fs::path(file).extension().string();
        std::transform(ext.begin(),ext.end(),ext.begin(),[](unsigned char c) { return char(std::tolower(c)); });
        FEFileFormatRegistry    formats(_ctx);
        const   FEFileFormat*   fmt =   formats.reader(ext);
        if (fmt == nullptr || fmt->_type != FEFileFormat::DT_Model)
        {
            LOG_ERR("FEScene.importModelAsync(%s): unsupported model format.",file);
            return  nullptr;
        }
        auto    reader  =   FEFileFormatHelper::queryReader(_ctx,*fmt);
        if (reader == nullptr)
        {
            LOG_ERR("FEScene.importModelAsync(%s): no model reader available.",file);
            return  nullptr;
        }
        LOG_INF("FEScene.importModelAsync(%s)",file);
        String  fileName    =   file;
        Task    task        =   reader.get();
        /// 导入可多飞行:不摘除任何在途任务,落地按追加语义(replace=false)
        return  submitReadJob(fileName,FEReadJob::Import,task);
    }
    bool    FEScene::isOpening() const
    {
        /// 表中只保留 Reading 任务:存在 Open 类别即在途
        for (const auto& kv : _jobs)
        {
            if (kv.second->kind() == FEReadJob::Open)
                return  true;
        }
        return  false;
    }
    void    FEScene::cancelOpen()
    {
        assert(std::this_thread::get_id() == _mainThread);
        std::vector<ReadJob>    canceled;
        dropReadingJobs(true,&canceled);
        for (auto& var : canceled)
            var->_onDone(false,Nodes());
    }
    void    FEScene::cancelJobs()
    {
        assert(std::this_thread::get_id() == _mainThread);
        std::vector<ReadJob>    canceled;
        dropReadingJobs(false,&canceled);
        for (auto& var : canceled)
            var->_onDone(false,Nodes());
    }
    void    FEScene::dropReadingJobs(bool onlyOpen,std::vector<ReadJob>* out)
    {
        for (auto itr = _jobs.begin();itr != _jobs.end();)
        {
            ReadJob job =   itr->second;
            if (onlyOpen && job->kind() != FEReadJob::Open)
            {
                ++itr;
                continue;
            }
            itr =   _jobs.erase(itr);
            /// 先置终态:已投递的落地闭包会在帧首检查 isRunning 后丢弃结果
            job->_state =   FEReadJob::Canceled;
            if (job->_task != nullptr)
                job->_task->cancel();
            if (out != nullptr)
                out->push_back(job);
        }
    }
    ReadJob FEScene::submitReadJob(const String& file,FEReadJob::Kind kind,Task task)
    {
        if (_readTaskMgr == nullptr)
            _readTaskMgr    =   new FETaskMgr(4);
        if (!_readTaskMgr->running())
        {
            LOG_ERR("FEScene.submitReadJob(%s): task manager is stopped.",file.c_str());
            return  nullptr;
        }
        uint64  id  =   ++_jobSeq;
        ReadJob job =   new FEReadJob(id,file,kind,_mainThread);
        /// 自摘除订阅最先登记:任何终态触发 Done 时它先于用户回调执行,
        /// 保证用户 Done 里 isOpening()/cancelJobs 已看不到该任务
        job->_onDone += {this,[this,id](bool,const Nodes&)
        {
            _jobs.erase(id);
        }};
        /// reader 本身就是任务(FEStreamReader:FETask):直接提交,
        /// 取消标志与读取循环在同一对象上,cancel 后读取循环立即停止;
        /// 空结果/取消由 FEStreamReader::onExec 统一按 code=-2 结束
        task->reset();
        task->setName(kind == FEReadJob::Open ? "SceneOpen" : "ModelImport");
        task->setParam(TBReadFiles,Strings{file});
        /// 工作线程:只投递,落地与回调都在主线程帧首完成
        auto    submit  =   [this,job,file,kind](FETask& var,int64 code)
        {
            Objects         objects =   var.objects();
            /// 结果已转移到投递项,及时释放 task 持有的整份对象
            var.setObjects({});

            QueueItems  items;
            QueueItem   item    =   new FEQueueItem();
            item->_runable  +=  [this,job,file,kind,objects = std::move(objects),code]() mutable
            {
                /// 已销毁或被取消/取代:任务已摘表,直接丢弃结果
                if (_destroyed || !job->isRunning())
                    return;
                Nodes   roots;
                bool    ok  =   false;
                if (code >= 0 && !objects.empty())
                    ok  =   applyNodes(file,kind == FEReadJob::Open,std::move(objects),&roots);
                job->_state     =   ok ? FEReadJob::Landed : FEReadJob::Failed;
                job->_landed    =   roots;
                job->_onDone(ok,roots);
            };
            items.emplace_back(item);
            postRunable(std::move(items));
        };
        try
        {
            task->setFinish([submit](FETask& var)
            {
                if (var.isCanceled())
                    return;
                submit(var,var.code());
            });
            /// 执行体抛异常时同样要落地为 Failed,否则任务永远停在 Reading
            task->setFail([submit](FETask& var)
            {
                submit(var,(var.code() < 0) ? var.code() : -1);
            });
            job->_task  =   task;
            /// addTask 返回 false 表示管理器已停止或队列已满,任务已被取消:该任务无法落地
            if (!_readTaskMgr->addTask(task))
            {
                LOG_ERR("FEScene.submitReadJob(%s): task rejected by stopped or full task manager.",file.c_str());
                job->_onDone.clear();
                job->_state =   FEReadJob::Failed;
                job->_task  =   nullptr;
                return  nullptr;
            }
        }
        catch (...)
        {
            LOG_ERR("FEScene.submitReadJob(%s): failed to submit read task.",file.c_str());
            task->cancel();
            job->_onDone.clear();
            job->_state =   FEReadJob::Failed;
            job->_task  =   nullptr;
            return  nullptr;
        }
        _jobs[id]   =   job;
        return  job;
    }
    bool    FEScene::applyNodes(const String& fepj,bool replace,Objects objects,Nodes* outRoots)
    {
        assert(std::this_thread::get_id() == _mainThread);
        if (_destroyed)
            return  false;
        if (objects.empty())
        {
            LOG_ERR("FEScene.applyNodes(%s) objects.empty().",fepj.c_str());
            return  false;
        }
        Nodes       nodes;
        Playbacks   playbacks;
        for (auto var : objects)
        {
            Node    node    =   var->cast<FENode>();
            if (node == nullptr)
            {
                /// 非节点根:播放器(名字与动画列表),加载后要登记回动画系统
                Playback    playback    =   var->cast<FEPlayback>();
                if (playback != nullptr)
                    playbacks.push_back(playback);
                continue;
            }
            node->flags().addFlag(FE::FLAG_NEEDS_UPDATE);
            node->update();
            nodes.push_back(node);
        }
        if (nodes.empty())
        {
            LOG_ERR("FEScene.applyNodes/nodes.empty().");
            return  false;
        }
        /// <summary>
        /// replace 语义:读取成功后才清空当前场景。
        /// 注意 clear() 会重置输入系统,内部已重新登记场景自带的浏览/编辑工具
        /// </summary>
        if (replace)
            clear();
        /// <summary>
        /// 先把播放器登记回动画系统:动画的归属(属于哪个播放器)
        /// 由播放器恢复,随后 dispatch 的 addObject 不会再把这些动画塞回 default
        /// </summary>
        if (auto  sys =   animationSystem())
        {
            for (auto& playback : playbacks)
                sys->addPlayback(playback);
        }
        /// <summary>
        /// 去重必须在提交渲染工厂之前执行:工厂按 mesh 指针去重上传,
        /// 共享后同一份顶点/索引只占一份显存;节点变换不受影响
        /// </summary>
        FEMeshOptimizer::dedup(nodes);
        dispatchNodesToSystem(nodes);
        addNodesToTree(nodes);
        if (outRoots != nullptr)
            *outRoots   =   nodes;

        if (replace)
            _projectFileName    =   fepj;
        return  true;
    }

    bool    FEScene::save(const char* fepj)
    {
        String  fileName    =   fepj ? fepj : _projectFileName;
        if (fileName.empty())
            fileName    =   "unname.fepj";

        LOG_INF("FEScene.save(%s)",fileName.c_str());

        auto    writer  =   createProjectWriter(_ctx);
        if (writer == nullptr)
        {
            LOG_ERR("No suitable file parser could be located to write the file.");
            return  false;
        }
        auto    nodes   =   _ctx.nodeTree().topLevelNodes();
        if (nodes.empty())
        {
            LOG_INF("FEScene.save/nodes.empty().",fepj);
            return  false;
        }
        Objects objects(nodes.size());
        for (size_t i = 0; i < nodes.size(); i++)
        {
            objects[i]  =   nodes[i].get();
        }
        /// 播放器(名字与动画列表)作为独立根一起写入:
        /// 写入器只沿节点依赖收集对象,播放器不被节点引用,不单独加根会整段丢失
        if (auto  sys =   animationSystem())
        {
            for (auto& var: sys->playbacks())
            {
                if (var.second != nullptr)
                    objects.push_back(var.second.get());
            }
        }
        if(writer->writeFile(objects,fileName))
            return  true;
        else
            return  false;
    }

    bool    FEScene::saveAs(const Objects& objects,const char* fileName)
    {
        if (fileName == nullptr)
            return  false;
        LOG_INF("FEScene.saveAs(%s)",fileName);

        /// TODO: 需要根据文件扩展名自动识别 writer
        auto    writer  =   createProjectWriter(_ctx);
        if (writer == nullptr)
        {
            LOG_ERR("No suitable file parser could be located to write the file.");
            return  false;
        }
        if(writer->writeFile(objects,fileName))
            return  true;
        else
            return  false;
    }
    void    FEScene::clear()
    {
        LOG_INF("FEScene.clear()");
        LOG_INF("nodeTree().clear()");
        _ctx.nodeTree().clear();
        /// 节点树清空过程中的移除事件只是挂起,系统和工厂随后统一清空,直接丢弃
        _pendingRemovals.clear();
        for (auto var : _comSysMgr.objects())
        {
            var->clear();
        }
        LOG_INF("_factorys.clear()");
        _factorys.clear();
        /// <summary>
        /// 上面清空输入系统时,会把场景自带的浏览/编辑工具(移动/旋转/缩放)一并移除,
        /// 它们不属于节点,不应随场景数据被清掉;这里重新登记,
        /// 否则重置后鼠标无法浏览场景
        /// </summary>
        /// 场景数据清空时同步释放纹理分组(纹理本身由引用计数决定存活)
        _textureSys.clearTextures();
        registerInputTools();
    }

    void    FEScene::addNodesToFactory(const Nodes& nodeList,DispatchResult* result,const DispatchOption& option)
    {
        /// 通用分发路径复用同 key 的非常驻工厂,避免同一 mesh 重复建厂
        auto    results =   FEFactoryRender::addNodesToFactory(*this,nodeList,option);
        for (auto& var : results)
        {
            _factorys.addObject(var);
        }
        if (result)
        {
            result->rFactorys   =   results;
        }
    }

    void    FEScene::loadPipelines()
    {
        /// 管线清单取并集:内嵌资源(编译期打进程序的 pipeline/*.xml)与资源目录下的
        /// 磁盘 xml。单个文件加载时由 FEBuffer::loadFile 优先查内嵌资源,
        /// 资源里缺失才回落到磁盘,避免两处清单不一致导致漏加载
        const   String  plDir   =   _ctx.resourcePath() + "/data/pipeline/";
        Strings         fileList;
        for (auto& var : FEAssetsMgr::instance().bufferMap())
        {
            const   String& key =   var.first;
            if (key.rfind("pipeline/",0) != 0)
                continue;
            if (key.size() <= 13 || key.compare(key.size() - 4,4,".xml") != 0)
                continue;
            fileList.push_back(key.substr(9));
        }
        /// 仅存在于磁盘的 xml(未进资源包或在开发期直接改 data 目录时)追加到清单
        for (auto& file : FEFileSystem::entryList(plDir,".xml"))
        {
            if (std::find(fileList.begin(),fileList.end(),file) == fileList.end())
                fileList.push_back(file);
        }
        LOG_DBG("loadPipelines()");

        for (auto& file : fileList)
        {   
            auto    fullPath    =   plDir + file;
            /// 管线颜色附件格式跟随交换链(启用 sRGB 交换链时管线必须声明 sRGB 格式)
            auto    colorFormat =   _swapchain ? _swapchain->colorFormat() : FMT_NONE;
            auto    pipelines   =   FEPipelineHelper::create(_ctx,*_device,nullptr,fullPath.c_str(),_sampleCount,colorFormat);

            LOG_DBG("loading pipeline:%s",fullPath.c_str());

            for (auto& var : pipelines)
            {
                if (_device->pipelines().isExist(var->name().c_str()))
                {
                    LOG_DBG("pipeline:%s is exist",var->name().c_str());
                    continue;
                }
                /// push descriptor 默认启用:设备支持且未被 FE_PUSH_DESCRIPTOR=off 关闭时,
                /// 倾斜摄影管线(tiles/*)优先走 push 路径;不支持/创建失败自动回退普通描述符集
                if (_device->pushDescriptorEnabled()
                    && var->name().rfind("tiles/",0) == 0)
                {
                    FEPipeline::CreateInfo   ci  =   var->cInfo();
                    ci._pushSetMask |=  0x1u;
                    auto    pushPl  =   _device->createGPipeline();
                    if (pushPl != nullptr && pushPl->create(ci))
                    {
                        pushPl->setName(var->name());
                        var =   pushPl;
                        LOG_DBG("pipeline:%s use push descriptor",var->name().c_str());
                    }
                    else
                    {
                        LOG_WAR("pipeline:%s push descriptor create failed, fallback",var->name().c_str());
                    }
                }
                _device->pipelines().add(var->name(),var);
            }
        }
    }


    void    FEScene::initializeBuildin(FEDevice& device)
    {
        auto    cameraUBO   =   device.createUBO();
        cameraUBO->create({sizeof(CameraData),      MemoryUsage::DEVICE_DEFAULT_BIT});
        cameraUBO->setObjectId(FEConstUuid::CameraUBOId);
        device.cacheObject(cameraUBO.get());
        /// 默锟较凤拷锟斤拷乒锟斤拷锟斤拷锟斤拷锟斤拷锟斤拷锟斤拷
        /// 锟斤拷系统锟狡癸拷锟斤拷锟斤拷锟斤拷锟斤拷锟斤拷锟?28,锟斤拷锟街凤拷锟斤拷
        auto    lightSBO    =   device.createSBO();
        lightSBO->create({sizeof(LightData) * 128,  MemoryUsage::DEVICE_DEFAULT_BIT});
        lightSBO->setObjectId(FEConstUuid::LightsId);
        device.cacheObject(lightSBO.get());

        auto    clipUBO     =   device.createUBO();
        clipUBO->create({sizeof(ClipData),       MemoryUsage::DEVICE_DEFAULT_BIT});
        clipUBO->setObjectId(FEConstUuid::ClipUBOId);
        device.cacheObject(clipUBO.get());

        /// 引擎全局 UBO:渲染状态(选中高亮)+ 天空环境,所有非 UI 材质共用
        UBO     globalUBO   =   device.createUBO();
        globalUBO->create({sizeof(FEGlobalUBO),  MemoryUsage::DEVICE_DEFAULT_BIT});
        globalUBO->setObjectId(FEConstUuid::GlobalUBOId);
        {
            FEGlobalUBO global;
            globalUBO->update(&global,sizeof(FEGlobalUBO),0);
        }
        device.cacheObject(globalUBO.get());
    }

    void    FEScene::initializeQueue()
    {
        /// 
        updateQueue().addObject(_camera.get(),[&](CMDPtr cmd,FEUpdateObject& uData)
        {
            if (uData._gpu == nullptr)
            {
                uData._gpu  =   _device->queryCache(FEConstUuid::CameraUBOId)->as<FEGPUBuffer>();
            }
            if (uData._cpu == nullptr)
            {
                uData._cpu  =   _device->createUBO();
                uData._cpu->create({sizeof(CameraData),HOST_VISIBLE_BIT});
            }
            auto    pData   =   (CameraData*)uData._cpu->lock(sizeof(CameraData),0);
            if (pData)
            {
                mat4r       view        =   _camera->getView();
                mat4r       proj        =   _camera->getProject();
                mat4r       vp          =   proj * view;
                real3       eye         =   _camera->getEye();

                pData->_v               =   view;
                pData->_p               =   proj;
                pData->_vp              =   vp;
                /// 相机部分,整数部分
                pData->_offset.x        =   (int)eye.x;
                pData->_offset.y        =   (int)eye.y;
                pData->_offset.z        =   (int)eye.z;
                pData->_offset.w        =   0;
                /// 相机位置小数部分
                pData->_decimal.x       =   float(eye.x - pData->_offset.x);
                pData->_decimal.y       =   float(eye.y - pData->_offset.y);
                pData->_decimal.z       =   float(eye.z - pData->_offset.z);
                pData->_decimal.w       =   0;

                mat4r   matOffset       =   glm::translate(mat4r(1),real3(pData->_offset.x, pData->_offset.y, pData->_offset.z));
                mat4r   vpOffset        =   vp * matOffset;
                pData->_offsetVp        =   vpOffset;

                pData->_upDir           =   float4(float3(_camera->getUp()),    0.0f);
                pData->_rightDir        =   float4(float3(_camera->getRight()), 0.0f);
                uData._cpu->unlock();
            }
            if (uData._gpu && uData._cpu)
            {
                cmd->copyBuffer(uData._cpu,uData._gpu,sizeof(CameraData),0,0);
            }
        });

        updateQueue().addObject(&_device->lights(),[&](CMDPtr cmd,FEUpdateObject& uData)
        {

            if (uData._gpu == nullptr)
            {
                uData._gpu  =   _device->queryCache(FEConstUuid::LightsId)->as<FEGPUBuffer>();
            }
            if (uData._cpu == nullptr)
            {
                uData._cpu  =   _device->createSBO();
                uData._cpu->create({uData._gpu->cInfo()._length,HOST_VISIBLE_BIT});
            }

            LightMgr    pLight  =   uData._object->as<FELightMgr>();
            size_t      length  =   sizeof(LightData) * pLight->count();
            if(length > uData._gpu->cInfo()._length)
            {
                uData._gpu->resize(uData._gpu->cInfo()._length + sizeof(CameraData) * 16);
                uData._cpu->resize(uData._gpu->cInfo()._length + sizeof(CameraData) * 16);
                /// 
                uData._gpu->flags().addFlag(FLAG_NEEDS_UPDATE);
                uData._gpu->as<FENotify>()->fireNotify();
            }
            LightData*  pData   =   (LightData*)uData._cpu->lock(length,0);
            if (pData)
            {   
                auto&   lightData   =   pLight->data();
                uint    iIndex      =   0;
                for (auto& var : lightData)
                {
                    if (!var.second->flags().hasFlag(FLAG_VISIBLE))
                        continue;
                    switch(var.second->type())
                    {
                    case FELight::LT_Dir  :
                        {
                            auto    dirLight        =   var.second->as<FELightDir>();
                            pData[iIndex].lightType =   var.second->type();
                            pData[iIndex].r         =   dirLight->_color.r;
                            pData[iIndex].g         =   dirLight->_color.g;
                            pData[iIndex].b         =   dirLight->_color.b;

                            pData[iIndex].x         =   dirLight->_dir.x;
                            pData[iIndex].y         =   dirLight->_dir.y;
                            pData[iIndex].z         =   dirLight->_dir.z;
                        }
                        break;
                    case FELight::LT_Point:
                        {
                            auto    dirLight        =   var.second->as<FELightPoint>();
                            pData[iIndex].lightType =   var.second->type();
                            pData[iIndex].r         =   dirLight->_color.r;
                            pData[iIndex].g         =   dirLight->_color.g;
                            pData[iIndex].b         =   dirLight->_color.b;

                            pData[iIndex].x         =   dirLight->_pos.x;
                            pData[iIndex].y         =   dirLight->_pos.y;
                            pData[iIndex].z         =   dirLight->_pos.z;
                        }
                        break;
                    case FELight::LT_Spot :
                        break;
                    }
                    ++iIndex;
                }
                uData._cpu->unlock();
            }
            if (uData._gpu && uData._cpu)
            {
                cmd->copyBuffer(uData._cpu,uData._gpu,length,0,0);
            }
        });
    }

    void    FEScene::resize(const MsgResize& evt)
    {
        if (_device == nullptr)
            return;
        _device->waitIdle();

        uint    width   =   evt._info._size.x;
        uint    height  =   evt._info._size.y;
        _size   =   uint2(width,height);

        if (_shadow != nullptr)
            _shadow->resize((std::max)(width,height));

        if (_planarReflection != nullptr)
            _planarReflection->setup(width,height,
                _swapchain ? _swapchain->colorFormat() : swapchainColorFormat());

        if (_app)
        {
            _swapchain      =   _device->createSwapchain();
            FESwapchain::CreateInfo infor   =   {};
            infor._width    =   width;
            infor._height   =   height;
            infor._appInst  =   _app ? _app->cInfo()._appInst : nullptr;
            infor._window   =   _app ? _app->cInfo()._window  : nullptr;
            _swapchain->create(infor);
        }
        else
        {
            /// 无头/离屏:不创建窗口交换链,渲染到内部颜色目标
            Swapchain   swapchain   =   new FEOffscreenSwapchain(_ctx);
            FESwapchain::CreateInfo infor   =   {};
            infor._width    =   width;
            infor._height   =   height;
            if (swapchain->create(infor))
                _swapchain  =   swapchain;
        }

        _imgDepth       =   nullptr;
        _depthView      =   nullptr;
        _imgDepth       =   _device->createGImage();
        _depthView      =   nullptr;
        {
            FEGImage::CreateInfo    info;
            {
                info._width     =   width;
                info._height    =   height;
                info._depth     =   1;
                /// 多采样深度仅作为 attachment 使用,不再声明 sampled 用途
                info._usage     =   (_sampleCount > 1)
                                    ? USAGE_DEPTH_STENCIL_ATTACHMENT
                                    : (USAGE_DEPTH_STENCIL_ATTACHMENT | USAGE_SAMPLED);
                info._type      =   IT_2D;
                info._format    =   FMT_D32_S8_UNORM;
                info._aspect    =   ASPECT_DEPTH_BIT;
                info._layout    =   IL_UNDEFINED;
                info._samples   =   _sampleCount;
            }
            _imgDepth->create(info);
            _depthView  =   _imgDepth->createView();
        }

        /// MSAA 颜色目标:渲染结束后解析(resolve)到交换链/离屏颜色目标
        _imgColorMSAA   =   nullptr;
        _msaaColorView  =   nullptr;
        if (_sampleCount > 1)
        {
            auto    colorImage  =   _device->createGImage();
            _imgColorMSAA       =   colorImage;
            FEGImage::CreateInfo    info;
            {
                info._width     =   width;
                info._height    =   height;
                info._depth     =   1;
                /// 多采样纹理只能作为 attachment 使用
                info._usage     =   USAGE_COLOR_ATTACHMENT;
                info._type      =   IT_2D;
                info._format    =   _swapchain ? _swapchain->colorFormat() : FMT_R8G8B8A8_UNORM;
                info._aspect    =   ASPECT_COLOR_BIT;
                info._layout    =   IL_UNDEFINED;
                info._samples   =   _sampleCount;
            }
            if (colorImage && colorImage->create(info))
                _msaaColorView  =   colorImage->createView();
            if (_msaaColorView == nullptr)
            {
                LOG_ERR("FEScene.resize: create MSAA color target failed, fallback to 1x");
                _imgColorMSAA   =   nullptr;
                _sampleCount    =   1;
            }
        }

        /// transmission 场景折射纹理:与窗口同尺寸,color attachment + sampled 双用途
        _sceneTex       =   nullptr;
        _sceneTexView   =   nullptr;
        _sceneTexColorView =   nullptr;
        {
            auto    sceneTex    =   _device->createTexture();
            FETexture::CreateInfo   tci;
            tci._width          =   width;
            tci._height         =   height;
            /// 必须与交换链同格式:pass1 用为 swapchain 格式创建的管线渲染到本纹理,
            /// 格式不一致时 wgpu 验证直接报 color attachment 不兼容
            /// (Rgba8Unorm vs Bgra8Unorm)并丢设备;Vulkan 同属不兼容 render pass
            tci._format         =   _swapchain ? _swapchain->colorFormat() : FMT_R8G8B8A8_UNORM;
            tci._magFilter      =   FILTER_LINEAR;
            tci._minFilter      =   FILTER_LINEAR;
            tci._addressMode    =   ADDRESS_CLAMP_TO_EDGE;
            tci._renderTarget   =   true;
            /// Vulkan 端建满 mip 链:pass1 渲 mip0 后由 VKCmdBuffer::generateMips
            /// 逐级 blit 生成,shader 按 roughness 选 lod 实现磨砂玻璃模糊折射
            /// (对标 glTF-Sample-Viewer);WebGPU 暂不处理,保持单 mip
            if (_rendererId == RS_VULKAN)
            {
                uint    maxDim  =   (std::max)(width,height);
                uint    mipCnt  =   1;
                while (maxDim > 1)
                {
                    maxDim  >>= 1;
                    ++mipCnt;
                }
                tci._mips       =   mipCnt;
            }
            if (sceneTex && sceneTex->create(tci) && sceneTex->imageView())
            {
                _sceneTex       =   sceneTex;
                _sceneTexView   =   sceneTex->imageView();
                /// 关键修复:pass1 只渲 mip0,单独建 levelCount=1 的 color attachment view
                /// 否则 VK 验证层要求 framebuffer 内完整 mip 链都在 COLOR_ATTACHMENT,
                /// 但 mip>=1 未被写入(保持 UNDEFINED)直接报 validation error
                _sceneTexColorView =   sceneTex->image()->createView(0, 1);
                /// 注册到 device cache,PBR 材质渲染时自取并自动检测重建后重绑
                sceneTex->setObjectId(FEConstUuid::SceneTexId);
                _device->cacheObject(sceneTex.get());
            }
        }

        /// 选中描边遮罩/深度目标(与窗口同尺寸,单采样)
        _selectionOutline.resize(width,height);

        assert(_camera != nullptr);

        if (_camera)
        {
            _camera->setViewSize(width,height);
            _camera->update();
        }
        for (auto viewer : _viewerMgr.objects())
        {
            viewer->onMessage(evt);
        }
        /// OIT 的每像素头索引缓冲按容量预分配(4K),窗口在容量内变化时只更新
        /// counter 里的屏幕尺寸,shader 用它计算像素索引,无需重建 GPU 资源;
        /// 超出容量才关闭 OIT(本实现不重建 SSBO),
        /// 透明物体回退普通 alpha 混合
        if (_oitManager && (_oitManager->screenWidth() != width || _oitManager->screenHeight() != height))
        {
            if (!_oitManager->resizeScreen(width,height))
            {
                LOG_ERR("FEScene.resize: OIT resize to %ux%u failed, OIT disabled (fallback to alpha blending)",
                        width,height);
                FEOITManager::setActive(nullptr);
                _oitManager =   nullptr;
            }
        }
        _device->waitIdle();
    }

    void    FEScene::createSky()
    {
        auto*   sky     =   new FESkyComponent(_ctx);
        _sky            =   sky;
        _skyNode        =   sky->createNode();
        _skyNode->addComponent(_sky);
        /// 与编辑网格一致:天空盒恒以相机为中心,不能参与剔除;
        /// resident 保证 clear() 时天空仍保留在工厂中(默认启动)
        auto    factorys    =   FEFactoryRender::addNodesToFactory(*this,{_skyNode});
        for (auto& var : factorys)
        {
            var->setResident(true);
            var->setGPUCull(false);
            /// 天空盒归入 Background 层，与场景几何分层绘制
            var->usages()   =   ViewerUsage::USAGE_Background;
            _factorys.addObject(var);
        }
    }

    Node    FEScene::createGrid()
    {
        Material    mat     =   new FEMaterialV3C4(_ctx);

        Node        node    =   new FENode(_ctx);
        FEGeometryGrid  geo(_ctx);

        geo.param()._size      =   100;
        geo.param()._divs      =   100;
        geo.param()._color1    =   Rgba8(212,  96, 112,255);
        geo.param()._color2    =   Rgba8(155,  209,79, 255);
        geo.param()._color3    =   Rgba8(0,    0,  255,255);
        geo.param()._color4    =   Rgba8(128,  128,128,255);

        auto    mesh    =   geo.triangular({{IS_VERTEX_POS,FMT_R32G32B32_FLOAT},{IS_VERTEX_COLOR0,FMT_R8G8B8A8_UNORM}});
        node->setMesh(mesh);
        node->setMaterial(mat);

        node->makeDirty();
        node->update();
        auto    factorys    =   FEFactoryRender::addNodesToFactory(*this,{node});
        for (auto& var : factorys)
        {
            var->setResident(true);
            var->setGPUCull(false);
            _factorys.addObject(var);
        }
        return  node;
    }

    void    FEScene::showGrid(bool show)
    {
        if (_gridNode == nullptr)
            return;
        auto    mat =   _gridNode->material();
        if (mat == nullptr)
            return;
        /// 网格挂在独立工厂上,按材质反查所在工厂后切换其可见标志
        for (auto var : _factorys.objects())
        {
            if (!var->hasMaterialGroup(mat))
                continue;
            if (show)   var->flags().addFlag(FE::FLAG_VISIBLE);
            else        var->flags().removeFlag(FE::FLAG_VISIBLE);
        }
    }

    void    FEScene::showSky(bool show)
    {
        /// 先同步天空组件开关:关闭时把 SkyUBO 的天空开关置 0,
        /// 使 PBR 的解析天空 IBL(漫反射/镜面)一并停止计入
        auto*   skyComponent    =   sky();
        if  (skyComponent != nullptr)
            skyComponent->setSkyVisible(show);
        if (_skyNode == nullptr)
            return;
        auto    mat =   _skyNode->material();
        if (mat == nullptr)
            return;
        /// 天空挂在独立工厂上(不参与剔除),按材质反查所在工厂后切换其可见标志
        for (auto var : _factorys.objects())
        {
            if (!var->hasMaterialGroup(mat))
                continue;
            if (show)   var->flags().addFlag(FE::FLAG_VISIBLE);
            else        var->flags().removeFlag(FE::FLAG_VISIBLE);
        }
    }

    void    FEScene::createTools()
    {
        auto    inputSys    =   _comSysMgr.query(UUIDOF(FEInputSystem));
        if (inputSys == nullptr)
        {
            LOG_ERR("createTools/without an input module, you can't build any interactive features!");
            return;
        }
        auto    facotryMov  =   new FEFactoryAxisMove(_ctx);
        facotryMov->setResident(true);
        _factorys.addObject(facotryMov);

        auto    facotryRot  =   new FEFactoryAxisRotate(_ctx);
        facotryRot->setResident(true);
        _factorys.addObject(facotryRot);

       auto    facotryScl  =   new FEFactoryAxisScale(_ctx);
       facotryScl->setResident(true);
       _factorys.addObject(facotryScl);

       /// 默认隐藏掉
       facotryMov->inputComponent()->flags().removeFlag(FE::FLAG_VISIBLE);
       facotryRot->inputComponent()->flags().removeFlag(FE::FLAG_VISIBLE);
       facotryScl->inputComponent()->flags().removeFlag(FE::FLAG_VISIBLE);

       /// 修改编辑工具的Id(使用类型Id作为ObjectId) 保证对象id唯一不随机
       /// 就可以通过id查询到对象,
       facotryMov->inputComponent()->setObjectId(facotryMov->inputComponent()->classId());
       facotryRot->inputComponent()->setObjectId(facotryRot->inputComponent()->classId());
       facotryScl->inputComponent()->setObjectId(facotryScl->inputComponent()->classId());

       /// 加入到input system 接收 键盘鼠标等外设消息
       /// 记录场景自带的输入工具:clear() 会清空输入系统,届时要靠这份引用重新登记
       _inputTools.clear();
       _inputTools.push_back(facotryMov->inputComponent().get());
       _inputTools.push_back(facotryRot->inputComponent().get());
       _inputTools.push_back(facotryScl->inputComponent().get());
       /// 浏览工具
       _inputTools.push_back(new FESceneBrowse(_ctx));

       registerInputTools();
    }

    void    FEScene::registerInputTools()
    {
        auto    inputSys    =   _comSysMgr.query(UUIDOF(FEInputSystem));
        if (inputSys == nullptr)
        {
            LOG_ERR("registerInputTools/without an input module, you can't build any interactive features!");
            return;
        }
        for (auto& var : _inputTools)
        {
            if (var != nullptr)
                inputSys->addObject(var.get());
        }
    }
}
