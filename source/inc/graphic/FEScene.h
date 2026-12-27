#pragma     once

#include    <atomic>
#include    <future>
#include    <memory>
#include    <mutex>
#include    <queue>
#include    <thread>
#include    <vector>
#include    "../FETaskMgr.hpp"
#include    "../FETopicMgr.hpp"
#include    "../FEInput.hpp"
#include    "../FECamera.hpp"
#include    "../FETimestamp.hpp"
#include    "../FEApp.hpp"
#include    "../node/FENodeTree.hpp"
#include    "FEFactoryRender.hpp"
#include    "FEFrustumCull.h"
#include    "FEUpdateQueue.hpp"
#include    "FERenderSystem.h"
#include    "FESwapchain.h"
#include    "FEFrameBuffer.h"
#include    "FERenderPass.h"
#include    "FECmdPool.h"
#include    "FECmdBuffer.h"
#include    "FESceneRenderGraph.hpp"
#include    "FEPassDefine.h"
#include    "FEShadowMap.h"
#include    "FEPlanarReflection.h"
#include    "FEGPUBuffer.h"
#include    "FEFence.h"
#include    "FESemaphore.h"
#include    "FEDSet.h"
#include    "FEDSetPool.h"
#include    "FEDSetLayout.h"
#include    "FEFactoryMgr.hpp"
#include    "FEViewerMgr.hpp"
#include    "FEReflectionProbe.h"
#include    "FESkyEnvironment.h"
#include    "../FEComponentSysMgr.hpp"
#include    "FEFrame.h"
#include    "FEOITManager.h"
#include    "FESelectionOutline.h"
#include    "FETextureSys.hpp"
#include    "FEReadJob.hpp"

namespace   FE
{
    class   FEAnimationSys;
    class   FEConstraintSys;
    class   FESkinSys;
    class   FESkyComponent;
    /// <summary>
    /// 节点分发结果
    /// </summary>
    struct  DispatchResult
    {
        /// <summary>
        /// 本次涉及到的渲染工厂列表
        /// </summary>
        RFactorys   rFactorys;
    };
    /// <summary>
    /// 队列项执行体:FETMultiDelegate 的调用运算符本身不返回结果,
    /// 原来的 void*(Object) 返回值实际从未被使用,这里改为无参无返回。
    /// 需要场景/帧数据的执行体在注册时捕获
    /// </summary>
    using   RunEvent    =   FETMultiDelegate<void()>;
    /// <summary>
    /// 场景队列项
    /// </summary>
    class   FEQueueItem:public FEReference<Flags>
    {
    public:
        /// <summary>
        /// 构造空队列项
        /// </summary>
        FEQueueItem()   =   default;
        /// <summary>
        /// 队列项执行体
        /// </summary>
        RunEvent    _runable;
    };
    /// <summary>
    /// 队列项智能指针别名
    /// </summary>
    using   QueueItem   =   SharedPtr<FEQueueItem>;
    /// <summary>
    /// 队列项指针列表
    /// </summary>
    using   QueueItems  =   std::vector<QueueItem>;

    class   FEInputSystem;
    class   FEProgressBar;
    class   FESceneInfo;
    class   FEScene;
    class   FE_API  FEScene
        :public FEObject
        ,public FEInput
    {
    public:
        friend  class   FEContext;
        friend  class   FESceneRenderGraph;
        /// <summary>
        /// 帧数据列表
        /// </summary>
        using   Frames          =   std::vector<Frame>;
    public:
        /// <summary>
        /// 数据更新通知回调
        /// </summary>
        using   NotifyUpdate    =   std::function<void()>;
        /// <summary>
        /// 对象到更新通知的映射
        /// </summary>
        using   NotifyMap       =   std::map<const void*,NotifyUpdate>;
        /// <summary>
        /// 任务 id 到在途读取任务的映射表
        /// </summary>
        using   JobMap          =   std::map<uint64,ReadJob>;
        /// <summary>
        /// 工厂 key 到渲染工厂的映射表
        /// </summary>
        using   FactoryRenderMgr=   FEKeyValues<uint64,FactoryRender>;
        /// <summary>
        /// 平行光级联阴影智能指针
        /// </summary>
        using   ShadowMap       =   SharedPtr<FEShadowMap>;
        /// <summary>
        /// 平面镜面反射智能指针
        /// </summary>
        using   PlanarReflection=   SharedPtr<FEPlanarReflection>;
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEScene(FEContext& ctx);

        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源场景</param>
        FEScene(const FEScene& other);

        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEScene();

        /// <summary>
        /// 获取更新队列
        /// </summary>
        /// <returns>更新队列引用</returns>
        inline  auto&   updateQueue()
        {
            return  _updateQueue;
        }
        /// <summary>
        /// 获取更新队列(const)
        /// </summary>
        /// <returns>更新队列常量引用</returns>
        const   auto&   updateQueue() const
        {
            return  _updateQueue;
        }
        /// <summary>
        /// 获取渲染设备
        /// </summary>
        /// <returns>渲染设备</returns>
        inline  auto    device()
        {
            return  _device;
        }
        /// <summary>
        /// 交换链颜色格式(调试 GUI 等需要与渲染目标一致的颜色格式时使用)
        /// </summary>
        /// <returns>交换链颜色格式,未创建交换链时返回默认格式</returns>
        inline  FEFormat swapchainColorFormat() const
        {
            return  _swapchain ? _swapchain->colorFormat() : FMT_R8G8B8A8_UNORM;
        }

        /// <summary>
        /// 获取主相机
        /// </summary>
        /// <returns>主相机</returns>
        inline  auto    camera() const
        {
            return  _camera;
        }
        /// <summary>
        /// 获取视锥剔除器
        /// </summary>
        /// <returns>视锥剔除器</returns>
        inline  auto    gpuFrustCull() const
        {
            return  _frustCull;
        }
        /// <summary>
        /// 获取节点树
        /// </summary>
        /// <returns>节点树引用</returns>
        inline  auto&   nodeTree()
        {
            return  _ctx.nodeTree();
        }
        /// <summary>
        /// 获取节点树(const)
        /// </summary>
        /// <returns>节点树常量引用</returns>
        inline  auto&   nodeTree() const
        {
            return  _ctx.nodeTree();
        }
        /// <summary>
        /// 获取渲染工厂管理器
        /// </summary>
        /// <returns>工厂管理器引用</returns>
        inline  auto&   factoryMgr()
        {
            return  _factorys;
        }
        /// <summary>
        /// 获取渲染工厂管理器(const)
        /// </summary>
        /// <returns>工厂管理器常量引用</returns>
        inline  auto&   factoryMgr() const
        {
            return  _factorys;
        }
        /// <summary>
        /// 场景默认进度条(创建场景时已建好:常驻、默认隐藏):
        /// 需要时取回后 setVisible/bindProgress/setProgress 即可使用
        /// </summary>
        /// <returns>进度条实例,未创建时为 nullptr</returns>
        FEProgressBar*  progressBar();
        /// <summary>
        /// 场景默认信息显示面板(创建场景时已建好:常驻、默认显示、可拖动、
        /// 双击切换只显示帧率/全部显示)
        /// </summary>
        /// <returns>面板实例,未创建时为 nullptr</returns>
        FESceneInfo*    infoPanel();
        /// <summary>
        /// 叠加层输入优先:只把消息转发给场景信息面板。面板绘制在 UI(ImGui)
        /// 之上,输入也应先于 ImGui;命中并消费返回 true,未命中返回 false
        /// </summary>
        bool            handleOverlayMessage(const FEMessage& msg);
        /// <summary>
        /// 获取查看器管理器
        /// </summary>
        /// <returns>查看器管理器引用</returns>
        inline  auto&   viewerMgr()
        {
            return  _viewerMgr;
        }
        /// <summary>
        /// 获取查看器管理器(const)
        /// </summary>
        /// <returns>查看器管理器常量引用</returns>
        inline  auto&   viewerMgr() const
        {
            return  _viewerMgr;
        }
        /// <summary>
        /// 获取当前帧数据
        /// </summary>
        /// <returns>当前帧数据</returns>
        inline  Frame   currentFrame() const
        {
            return  _frame;
        }
        /// <summary>
        /// 获取input system
        /// </summary>
        /// <returns>输入系统,未初始化时为空</returns>
        FEInputSystem*  inputSystem() const;
        /// <summary>
        /// 获取动画系统
        /// </summary>
        /// <returns>动画系统,未初始化时为空</returns>
        FEAnimationSys* animationSystem() const;
        /// <summary>
        /// 骨骼动画系统:每帧在动画/约束之后统一更新 skin(CPU 蒙皮写回顶点,
        /// GPU 蒙皮上传矩阵),渲染工厂不再处理 skin
        /// </summary>
        /// <returns>骨骼动画系统;场景未初始化时返回 nullptr</returns>
        FESkinSys*      skinSystem() const;
        /// <summary>
        /// 约束组件系统(编辑器右键菜单增删约束时需要直接登记/摘除组件)
        /// </summary>
        /// <returns>约束系统;场景未初始化约束系统时返回 nullptr</returns>
        FEConstraintSys* constraintSystem() const;
        /// <summary>
        /// 场景默认天空盒组件(setup 时自动创建并加入渲染系统,可在此调整大气/太阳参数)
        /// 返回 nullptr 表示当前场景未创建天空(初始化失败)
        /// </summary>
        FESkyComponent* sky() const;

        /// <summary>
        /// 初始化场景:创建设备/系统/默认工具与离屏资源
        /// </summary>
        /// <param name="app">应用对象</param>
        /// <param name="rendererId">渲染后端标识</param>
        /// <returns>是否初始化成功</returns>
        virtual bool    setup(App app,const FEUuid& rendererId   =   RS_VULKAN);
        /// <summary>
        /// 无头(离屏)初始化:不创建窗口,渲染到内部离屏颜色目标
        /// </summary>
        /// <param name="width">离屏宽</param>
        /// <param name="height">离屏高</param>
        /// <param name="rendererId">渲染后端标识</param>
        /// <returns>是否初始化成功</returns>
        virtual bool    setupHeadless(uint width,uint height,const FEUuid& rendererId = RS_VULKAN);
        /// <summary>
        /// 销毁场景及其全部资源
        /// </summary>
        virtual void    destroy();
        /// <summary>
        /// 显示/隐藏编辑网格(setup 时默认创建)
        /// </summary>
        void            showGrid(bool show);
        /// <summary>
        /// 显示/隐藏默认天空盒(setup 时默认创建并启动;隐藏后背景回落到清屏色)
        /// </summary>
        void            showSky(bool show);
        /// <summary>
        /// 设置渲染目标清屏色(默认黑色)
        /// </summary>
        void            setClearColor(const float4& color)  {   _clearColor =   color;  }
        /// <summary>
        /// 设置选中描边颜色(线性空间 RGBA,默认黄色)。alpha 同时控制描边强度
        /// </summary>
        void            setSelectionColor(const float4& color)  {   _selectionOutline.setColor(color);  }
        /// <summary>
        /// 当前选中描边颜色
        /// </summary>
        const   float4& selectionColor() const                  {   return  _selectionOutline.color();  }
        /// <summary>
        /// 设置选中描边宽度(像素,钳制在 1~8;默认 2)。
        /// 宽度以整数像素半径在合成着色器里做邻域膨胀
        /// </summary>
        void            setSelectionWidth(float width)          {   _selectionOutline.setWidth(width);  }
        /// <summary>
        /// 当前选中描边宽度(像素)
        /// </summary>
        float           selectionWidth() const                  {   return  _selectionOutline.width();  }
        /// <summary>
        /// GPU 选择条件:依次尝试序号、UUID、名称子串,全部未命中时回落默认规则
        /// (独立显卡 → 集成显卡 → 列表首个)
        /// </summary>
        struct  GpuSelect
        {
            int     _index  =   -1;     ///< gpuList 下标,小于 0 表示不按序号选择
            FEUuid  _id;                ///< GPU 唯一标识,全零表示不按 UUID 选择
            String  _name;              ///< GPU 名称子串(不区分大小写),空表示不按名称选择
        };
        /// <summary>
        /// 指定使用的 GPU:必须在 setup/setupHeadless 之前调用。
        /// 未指定时读取配置项 render/gpu/*(App 层优先于 default.cfg),
        /// 配置项也为空时按默认规则选择
        /// </summary>
        /// <param name="select">选择条件</param>
        void            setGpu(const GpuSelect& select)     {   _gpuSelect  =   select;     }
        /// <summary>
        /// 当前 GPU 选择条件(未经 setGpu 指定时各项保持默认值)
        /// </summary>
        /// <returns>选择条件常量引用</returns>
        const   GpuSelect&  gpuSelect() const               {   return  _gpuSelect;     }
        /// <summary>
        /// 设置多采样数(MSAA):1=单采样。必须在 setup/setupHeadless 之前调用,
        /// setup 时按设备能力钳制后固定,运行期不支持切换
        /// </summary>
        void            setSampleCount(uint samples)    {   _sampleCount =  samples;    }
        /// <summary>
        /// 当前生效的采样数
        /// </summary>
        uint            sampleCount() const             {   return  _sampleCount;   }
        /// <summary>
        /// 是否启用 OIT(默认关闭)。必须在 setup/setupHeadless 之前调用;
        /// 关闭时透明物体退回普通 alpha 混合,并走默认单趟 RDG 路径
        /// </summary>
        void            setOitEnabled(bool enabled)     {   _oitEnabled =   enabled;    }
        /// <summary>
        /// OIT 是否启用
        /// </summary>
        bool            oitEnabled() const              {   return  _oitEnabled;    }
        /// <summary>
        /// 节点加入到系统下，只是挂在节点上，并不做渲染
        /// </summary>
        virtual void    addNodesToTree(const Nodes& nodeList);
        /// <summary>
        /// 仅从显示侧移除:摘掉渲染工厂与组件系统登记,不动 FENodeTree。
        /// 用于"只加到 FEScene、不进节点树"的节点;同时存在于两者的节点,
        /// 走 FENodeTree::removeNodes,由 FEScene 订阅移除事件后自动同步
        /// </summary>
        /// <param name="nodeList">待移除的节点列表</param>
        virtual void    removeNodes(const Nodes& nodeList);
        /// <summary>
        /// 函数会把节点数据以及组件数据分发到对应的系统中
        /// </summary>
        /// <param name="nodeList">待分发的节点列表</param>
        /// <param name="result">可选出参:分发结果</param>
        /// <param name="option">分发选项:复用策略/候选工厂/错误输出(默认复用已有工厂)</param>
        void            dispatchNodesToSystem(const Nodes& nodeList,DispatchResult* result = nullptr,const DispatchOption& option = DispatchOption{true});
        /// <summary>
        /// dispatchNodesToSystem 的逆操作:把节点(含带 mesh 的子节点)从渲染工厂移除,
        /// 并把组件从对应组件系统中摘除。节点树本身的摘除由调用方负责
        /// (如编辑器撤销创建/导入时先 removeNode 再调用本函数)
        /// </summary>
        /// <param name="nodeList">待移除的节点列表</param>
        void            removeNodesFromSystem(const Nodes& nodeList);
        /// <summary>
        /// 把已分发的节点(含子节点)按最新状态重新同步到系统:
        /// 归属仍正确的节点只做实例数据增量刷新;
        /// 归属失效(mesh/材质/子节点层级变更)的整棵子树先摘除再重新分派。
        /// 尚未登记的节点会被补登记(upsert 语义)
        /// </summary>
        /// <param name="nodeList">要更新的顶层节点,其子树一并同步</param>
        void            updateNodesToSystem(const Nodes& nodeList);
        /// <summary>
        /// PostMessage 语义:把可执行项投递到场景队列后立即返回,
        /// 由主线程在下一帧帧首(onFrameStart)统一执行。可在任意线程调用。
        /// 参数按值接收:入队即移交所有权,避免调用方随后修改造成数据竞争
        /// </summary>
        /// <param name="items">待执行项,内部按投递顺序(FIFO)执行</param>
        /// <returns>实际入队项数;场景已销毁时返回 0</returns>
        size_t          postRunable(QueueItems items);
        /// <summary>
        /// SendMessage 语义:在场景主线程执行并等待完成。
        /// 主线程调用时直接执行(等价 SendMessage 同线程直调,避免排队等自己);
        /// 其他线程调用时投递并阻塞,直到主线程帧首执行完返回。
        /// 注意:主线程若正在 join/future 等待该工作线程,再调用本函数会死锁
        /// </summary>
        /// <param name="items">待执行项,内部按投递顺序(FIFO)执行</param>
        /// <returns>实际执行项数;场景销毁导致任务被丢弃时返回 0</returns>
        size_t          sendRunable(QueueItems items);
        /// <summary>
        /// 关闭跨线程可执行队列:丢弃挂起项,让阻塞中的 sendRunable 立即返回 0。
        /// destroy() 会自动调用;若要在销毁场景之前 join 可能正阻塞在 sendRunable
        /// 里的工作线程,必须自己先调用本函数,否则 join 会互相等待
        /// </summary>
        void            closeRunables();
    public:
        /// <summary>
        /// 帧首回调
        /// </summary>
        virtual void    onFrameStart();
        /// <summary>
        /// 帧更新回调
        /// </summary>
        virtual void    onFrameUpdate();
        /// <summary>
        /// 帧渲染回调
        /// </summary>
        virtual void    onFrameRender();
        /// <summary>
        /// 帧尾回调
        /// </summary>
        virtual void    onFrameEnd();
        /// <summary>
        /// 驱动一帧(onFrameStart..onFrameEnd),结束后等待 GPU 完成,
        /// 便于无头模式立即回读像素
        /// </summary>
        void            renderFrame();
        /// <summary>
        /// 读取当前离屏帧像素(RGBA8 紧密排布,size 需 >= 宽*高*4)
        /// </summary>
        bool            readPixels(void* dst,uint64 size);
        /// <summary>
        /// 请求在下一帧渲染前回读一帧像素(窗口模式自动化截图用),完成后用 takeCapture 取回
        /// </summary>
        void            requestCapture();
        /// <summary>
        /// 取回已完成的抓帧(RGBA8 紧密排布);未完成时返回 false 且不清除结果
        /// </summary>
        /// <param name="pixels">输出像素缓冲(按抓帧尺寸重新分配)</param>
        /// <returns>true 已取回</returns>
        bool            takeCapture(std::vector<unsigned char>& pixels);
        /// <summary>
        /// 最近一次抓帧的宽高
        /// </summary>
        uint2           captureSize() const     {   return  _captureSize;    }
        /// <summary>
        /// 修改渲染尺寸(窗口模式走窗口消息,无头模式重建离屏目标)
        /// </summary>
        void            resize(uint width,uint height);
        /// <summary>
        /// 获取当前渲染尺寸
        /// </summary>
        /// <returns>渲染尺寸</returns>
        inline  uint2   renderSize() const  {   return  _size;    }
        /// <summary>
        /// 消息处理
        /// </summary>
        /// <param name="msg">待处理的消息</param>
        virtual void    onMessage(const FEMessage& msg) override;
        /// <summary>
        /// 节点基本属性数据发生变化,位置，旋转，平移，颜色等
        /// </summary>
        /// <param name="node">属性变化的节点</param>
        /// <param name="source">变更发起者(组件系统/编辑器),可为空</param>
        virtual void    onNodePropChanged(FENode* node,const void* source);
        /// <summary>
        /// 节点树移除事件:只挂起。reparent 也会触发同一事件,必须等确认
        /// 节点确实不在树里之后再摘显示侧登记,否则层级拖拽会误伤动画/蒙皮
        /// </summary>
        /// <param name="node">被摘除的节点</param>
        void            onNodeRemoved(FENode* node);
        /// <summary>
        /// 结算挂起的移除节点:仍在节点树里的(被 reparent 回来)跳过
        /// </summary>
        void            flushPendingRemovals();
        /// <summary>
        /// 节点是否仍在节点树中(有父节点,或在顶层列表里)
        /// </summary>
        /// <param name="node">待检查节点</param>
        /// <returns>节点是否仍在树中</returns>
        bool            isNodeInTree(const Node& node) const;
        /// <summary>
        /// 打开工程(同步):调用线程完成读取并立即落地,替换当前场景
        /// </summary>
        /// <param name="fepj">工程文件路径</param>
        /// <returns>是否成功</returns>
        virtual bool    open(const char* fepj);
        /// <summary>
        /// 异步打开工程:后台读取,主线程帧首落地(替换当前场景)。
        /// 受理返回任务句柄,拒绝(参数非法/已销毁/队列关闭/读取提交失败)返回 nullptr。
        /// 场景同一时刻只保留一个在途 Open 请求:新请求会取消并取代在途的 Open/Import 任务,
        /// 被取代的任务同步触发 Done(false,{})。落地与 Done 回调都在主线程帧首执行,
        /// 不要在回调中销毁场景。
        /// </summary>
        /// <param name="fepj">工程文件路径</param>
        /// <returns>读取任务句柄,nullptr 表示未受理</returns>
        virtual ReadJob openAsync(const char* fepj);
        /// <summary>
        /// 异步导入模型:后台读取,主线程帧首追加到当前场景(不清空已有数据)。
        /// 受理返回任务句柄,拒绝(不支持的格式/已销毁/队列关闭/有打开请求在途)返回 nullptr。
        /// 多个导入可并发;打开请求在途时拒绝(其落地会清空场景,导入结果会一并被抹掉)
        /// </summary>
        /// <param name="file">模型文件路径(按扩展名查格式注册表,仅接受模型类读取器)</param>
        /// <returns>读取任务句柄,nullptr 表示未受理</returns>
        ReadJob         importModelAsync(const char* file);
        /// <summary>
        /// 是否有异步打开(Kind::Open)任务在途
        /// </summary>
        bool            isOpening() const;
        /// <summary>
        /// 取消在途的异步打开:同步触发 Done(false,{})。需在场景主线程调用
        /// </summary>
        void            cancelOpen();
        /// <summary>
        /// 取消全部在途读取任务(打开 + 导入):同步触发 Done(false,{})。需在场景主线程调用
        /// </summary>
        void            cancelJobs();
        /// <summary>
        /// 场景通用任务管理器:首次调用时创建,供调用方提交自定义任务。
        /// 与读取任务管理器(_readTaskMgr,openAsync/importModelAsync 共用)相互独立,互不阻塞;
        /// 场景销毁后返回 nullptr。destroy 时统一 stop/join
        /// </summary>
        TaskMgr         taskMgr();
        /// <summary>
        /// 场景级主题管理器:首次调用时把场景通用任务管理器绑定为异步投递器,
        /// 使 Async 发布复用场景线程池。场景销毁后仅可安全查询,不再分发。
        /// 首次调用需在场景主线程执行(与 taskMgr 一致)
        /// </summary>
        /// <returns>主题管理器引用</returns>
        FETopicMgr&     topicMgr();
        /// <summary>
        /// 保存,如果fepj != nullptr,则直接保存fepj文件中
        /// 如果fepj == nullptr, 则保存到open函数指定的文件中
        /// 如果没有open,则用默认值 "unname.fepj"
        /// </summary>
        virtual bool    save(const char* fepj = nullptr);
        /// <summary>
        /// 自定义保存
        /// </summary>
        /// <param name="objects">待保存的对象列表</param>
        /// <param name="fileName">保存路径</param>
        /// <returns>是否保存成功</returns>
        virtual bool    saveAs(const Objects& objects,const char* fileName);
        /// <summary>
        /// 清空场景中的数据，恢复到初始化状态
        /// </summary>
        virtual void    clear();
    protected:
        /// <summary>
        /// 节点加入到系统中,函数会把根绝规则把节点分配到不同的工厂中
        /// </summary>
        /// <param name="nodeList">待加入的节点列表</param>
        /// <param name="result">可选出参:分发结果</param>
        /// <param name="option">分发选项</param>
        void    addNodesToFactory(const Nodes& nodeList,DispatchResult* result,const DispatchOption& option = DispatchOption{true});
        /// <summary>
        /// 默认加载管线
        /// </summary>
        void    loadPipelines();
        /// <summary>
        /// 把读取结果落地到场景:replace=true 时先清空当前场景。
        /// 必须在场景主线程调用
        /// </summary>
        /// <param name="fepj">工程文件路径</param>
        /// <param name="replace">是否替换当前场景</param>
        /// <param name="objects">读取到的根对象</param>
        /// <param name="outRoots">可选出参:成功落地后的根节点</param>
        /// <returns>是否成功落地</returns>
        bool    applyNodes(const String& fepj,bool replace,Objects objects,Nodes* outRoots = nullptr);
        /// <summary>
        /// 提交读取任务并登记入表(openAsync/importModelAsync 共用的受理逻辑):
        /// 配置 reader 任务、创建 job、投递到 _readTaskMgr;提交失败返回 nullptr
        /// </summary>
        /// <param name="file">文件路径</param>
        /// <param name="kind">任务类别(Open=替换落地,Import=追加落地)</param>
        /// <param name="task">reader 任务(FEStreamReader:FETask,本身即执行体;按值移交)</param>
        ReadJob submitReadJob(const String& file,FEReadJob::Kind kind,Task task);
        /// <summary>
        /// 摘除在途任务:置 Canceled、中断读取任务。
        /// onlyOpen=true 时只处理 Open 类别;out!=nullptr 时收集被摘任务但不触发 Done,
        /// 由调用方在新任务入表后统一触发,避免受理过程中回调重入
        /// </summary>
        void    dropReadingJobs(bool onlyOpen,std::vector<ReadJob>* out);
        /// <summary>
        /// 初始化内置的数据
        /// </summary>
        void    initializeBuildin(FEDevice& device);
        /// <summary>
        /// 初始化命令队列(获取各队列并为每帧准备命令缓冲/同步对象)
        /// </summary>
        void    initializeQueue();
        /// <summary>
        /// 设备/系统初始化(setup 与 setupHeadless 共用)
        /// </summary>
        bool    initialize(const FEUuid& rendererId);
        /// <summary>
        /// 初始化完成后,从全局配置读取各对象参数并应用
        /// </summary>
        void    applySetting();
        /// <summary>
        /// 处理窗口尺寸变更消息
        /// </summary>
        /// <param name="evt">尺寸变更事件</param>
        void    resize(const MsgResize& evt);
        /// <summary>
        /// 帧首消息泵:在主线程执行全部挂起的可执行项。
        /// 必须早于各帧函数里的提前 return,否则 sendRunable 可能永久阻塞
        /// </summary>
        void    pumpRunables();
        /// <summary>
        /// 依次触发 items 中各项的 RunEvent 并释放队列项
        /// </summary>
        /// <param name="items">执行后会被清空</param>
        /// <returns>实际执行项数(空项与无执行体的项不计)</returns>
        size_t  runItems(QueueItems& items);
        /// <summary>
        /// 场景中是否存在需要折射双趟渲染的 transmission 材质
        /// (由渲染工厂查询其材质组,替代材质类的全局静态计数)
        /// </summary>
        bool    anyTransmissionMaterial();

        /// <summary>
        /// 创建网格
        /// </summary>
        /// <returns>编辑网格节点</returns>
        Node    createGrid();
        /// <summary>
        /// 创建默认天空盒(节点已分发到渲染工厂,太阳同步主方向光)
        /// </summary>
        void    createSky();
        /// <summary>
        /// 默认天空盒组件(setup 时创建;Node 与 Component 互相强引用,
        /// destroy 时需先解绑组件才能释放 GPU 资源)
        /// </summary>
        Component           _sky;
        /// <summary>
        /// 默认天空盒节点
        /// </summary>
        Node                _skyNode;
        /// <summary>
        /// 天空环境烘焙(setup 时创建):把天空渲进 cubemap,
        /// PBR 采样代替逐像素解析求值;nullptr 表示不可用,材质回退到解析天空
        /// </summary>
        SkyEnvironment      _skyEnv;
        /// <summary>
        /// 天空环境重烘节流计时(秒),云动画按约 12Hz 重烘
        /// </summary>
        real                _skyEnvTimer =   real(0);
        /// <summary>
        /// 把当前烘焙好的天空环境分发给场景内所有 PBR 材质
        /// (显式设置过环境贴图的材质不会被覆盖)
        /// </summary>
        void    applySkyEnvironment();
        /// <summary>
        /// 编辑网格节点(setup 时由 createGrid 创建,供 showGrid 使用)
        /// </summary>
        Node                _gridNode;
        /// <summary>
        /// 渲染目标清屏色(onFrameRender 每帧 beginRender 使用)
        /// </summary>
        float4              _clearColor =   float4(0,0,0,1);
        /// <summary>
        /// 渲染尺寸(无头模式不依赖窗口,统一从这里取宽高)
        /// </summary>
        uint2               _size       =   uint2(0,0);
        /// <summary>
        /// 创建工具
        /// </summary>
        void    createTools();
        /// <summary>
        /// 把场景自带的输入工具登记到输入系统(setup 与 clear 之后都需要)
        /// </summary>
        void    registerInputTools();
    protected:
        /// <summary>
        /// 应用对象
        /// </summary>
        App                 _app;
        /// <summary>
        /// 帧时间戳
        /// </summary>
        FETimestamp         _timestamp;
        /// <summary>
        /// 管理所有渲染工厂
        /// </summary>
        FEFactoryMgr        _factorys;
        /// <summary>
        /// 管理所有viewer
        /// </summary>
        FEViewerMgr         _viewerMgr;
        /// <summary>
        /// 管理所有系统，例如动画系统，物理系统，脚本系统,粒子系统
        /// </summary>
        FEComponentSysMgr   _comSysMgr;
        /// <summary>
        /// 场景自带的输入工具(浏览/移动/旋转/缩放):clear() 会清空输入系统,
        /// 需要靠这份引用把它们重新登记回去
        /// </summary>
        Components          _inputTools;
        /// <summary>
        /// 逐帧更新队列
        /// </summary>
        FEUpdateQueue       _updateQueue;
        /// <summary>
        /// 跨线程可执行队列:postRunable/sendRunable 投递,主线程帧首 pumpRunables 执行。
        /// 队列存闭包而非 QueueItems,以便同步调用携带 packaged_task 等待结果
        /// </summary>
        using   RunableTask     =   std::function<void()>;
        std::mutex              _runableMutex;
        std::queue<RunableTask> _runables;
        /// <summary>
        /// 销毁后拒绝新任务;丢弃挂起任务可让阻塞中的 sendRunable 立即返回
        /// </summary>
        bool                    _runableClosed  =   false;
        /// <summary>
        /// 场景线程(主线程)id,用于 sendRunable 判断是否需要跨线程等待
        /// </summary>
        std::thread::id         _mainThread;
        /// <summary>
        /// 待结算的移除节点(事件里只挂起,帧首统一摘除显示侧登记;
        /// 持有强引用,保证结算前节点不被释放)
        /// </summary>
        ObjectUSet          _pendingRemovals;
        /// <summary>
        /// 本帧 fireChanged 广播过的节点(含递归子节点):
        /// 场景作为帧级唯一所有者,在 onFrameEnd 统一清 ModifyValue,
        /// 保证帧内任意系统读到一致标志,同时断绝静止帧的事件自续回环
        /// </summary>
        Nodes               _dirtyNodes;
        /// <summary>
        /// 主相机
        /// </summary>
        Camera              _camera;
        /// <summary>
        /// 视锥剔除器
        /// </summary>
        FrustumCull         _frustCull;
        /// <summary>
        /// 渲染系统
        /// </summary>
        RenderSys           _renderSys;
        /// <summary>
        /// 渲染后端 id(setup 传入;用于区分 Vulkan/WebGPU 的能力差异,
        /// 如 transmission sceneTex 的 mip 链目前仅 Vulkan 端生成)
        /// </summary>
        FEUuid              _rendererId;
        /// <summary>
        /// 渲染设备
        /// </summary>
        Device              _device;
        /// <summary>
        /// 交换链
        /// </summary>
        Swapchain           _swapchain;
        /// <summary>
        /// 图形命令池
        /// </summary>
        CMDPool             _cmdPool;
        /// <summary>
        /// 深度图像
        /// </summary>
        GImage              _imgDepth   =   nullptr;
        /// <summary>
        /// 深度视图
        /// </summary>
        GImgView            _depthView  =   nullptr;
        /// <summary>
        /// MSAA 颜色目标(_sampleCount>1 时创建,解析到交换链/离屏颜色目标)
        /// </summary>
        GImage              _imgColorMSAA   =   nullptr;
        GImgView            _msaaColorView  =   nullptr;
        /// <summary>
        /// 采样数(MSAA):1=单采样,由 setSampleCount 指定
        /// </summary>
        uint                _sampleCount    =   1;
        /// <summary>
        /// GPU 选择条件(由 setGpu 指定,未指定时读配置项 render/gpu/*;setup 时生效)
        /// </summary>
        GpuSelect           _gpuSelect;
        /// <summary>
        /// transmission 场景折射纹理(不透明场景预渲染,color attachment + sampled 双用途)
        /// </summary>
        TexPtr              _sceneTex           =   nullptr;
        /// <summary>
        /// 完整 mip 链(shader 采样)
        /// </summary>
        GImgView            _sceneTexView       =   nullptr;
        /// <summary>
        /// 仅 mip0(pass1 color attachment)
        /// </summary>
        GImgView            _sceneTexColorView  =   nullptr;
        /// <summary>
        /// 选中描边:遮罩/合成资源与两趟绘制(场景级 feature)
        /// </summary>
        FESelectionOutline  _selectionOutline;
        /// <summary>
        /// 平行光阴影:深度图、光源相机与阴影趟
        /// </summary>
        ShadowMap           _shadow;
        /// <summary>
        /// 平面镜面反射(水面):主趟前把不透明场景渲染到半分辨率反射纹理
        /// </summary>
        PlanarReflection    _planarReflection;
        /// <summary>
        /// 平面反射趟开关(默认关闭,由使用水面的场景显式开启)
        /// </summary>
        bool                _planarReflectionEnabled    =   false;
        /// <summary>
        /// 基础 PBR 模式(默认开启):临时屏蔽阴影/平面反射/反射探针/
        /// transmission 折射双趟/OIT/选中描边等非核心趟,整帧只保留一趟 PBR 主渲染。
        /// 用于先验证 PBR 核心链路(漫反射/高光/菲涅尔/粗糙度/金属度)是否正常
        /// </summary>
        bool                _basicPbrOnly   =   true;
        /// <summary>
        /// 反射探针列表(onFrameRender 主趟之前逐面捕获)
        /// </summary>
        ReflectionProbes    _probes;
        /// <summary>
        /// 当前帧数据
        /// </summary>
        Frame               _frame;
        /// <summary>
        /// 渲染图构建器：Step 1 覆盖默认单趟路径，后续迁移 OIT/transmission
        /// </summary>
        FESceneRenderGraph  _renderGraph;
        /// <summary>
        /// 默认单趟图编译失败是否已记录日志（避免每帧刷屏）
        /// </summary>
        bool                _rdgFailureLogged   =   false;
        /// <summary>
        /// 自动化截图:下一帧是否需要在渲染前回读
        /// </summary>
        bool                _capturePending   =   false;
        /// <summary>
        /// 自动化截图:回读是否已完成
        /// </summary>
        bool                _captureReady     =   false;
        /// <summary>
        /// 自动化截图:回读到的像素(RGBA8 紧密排布)
        /// </summary>
        uint8s              _capturePixels;
        /// <summary>
        /// 自动化截图:抓帧的宽高
        /// </summary>
        uint2               _captureSize     =   uint2(0,0);
        /// <summary>
        /// 鼠标位置对应的拾取节点
        /// </summary>
        Node                _mousePoint;
        /// <summary>
        /// 场景包围盒
        /// </summary>
        aabb3dr             _aabb;
        /// <summary>
        /// destroy() 是否已执行:MSG_CLOSE 与析构函数都会触发销毁,保证幂等
        /// </summary>
        bool                _destroyed       =   false;
        /// <summary>
        /// 当前工程文件路径
        /// </summary>
        String              _projectFileName;
        /// <summary>
        /// 默认信息显示面板缓存(setup 创建,destroy 置空;对象归 _factorys 持有)
        /// </summary>
        FESceneInfo*        _sceneInfo      =   nullptr;
        /// <summary>
        /// 通用任务管理器(自定义任务):首次 taskMgr() 时创建,destroy 时 stop/join
        /// </summary>
        TaskMgr             _taskMgr;
        /// <summary>
        /// 场景级主题管理器:destroy 时清空全部主题与订阅
        /// </summary>
        FETopicMgr          _topicMgr;
        /// <summary>
        /// 异步读取任务管理器(openAsync/importModelAsync 共用,4 worker 真并行读):
        /// 首次受理时创建,与 _taskMgr 相互独立,自定义任务不会饿死引擎读取;destroy 时 stop/join
        /// </summary>
        TaskMgr             _readTaskMgr;
        /// <summary>
        /// 在途读取任务(按 id 索引):表中只保留 Reading 任务,终态时由摘除逻辑移出;
        /// destroy/closeRunables 静默清空
        /// </summary>
        JobMap              _jobs;
        /// <summary>
        /// 任务 id 生成器:单调递增,不复用
        /// </summary>
        uint64              _jobSeq         =   0;

        // ===== OIT: 可选的 Order-Independent Transparency 管理器 =====
        /// <summary>
        /// OIT 是否启用(默认关闭，须在 setup 前设置)
        /// </summary>
        bool                _oitEnabled     =   false;
        /// <summary>
        /// OIT 管理器
        /// </summary>
        OITManager          _oitManager;
        /// <summary>
        /// 纹理管理器:按 (格式, 宽, 高) 维护互相隔离的分组数组, 供材质/工具批量取用
        /// </summary>
        FETextureSys        _textureSys;
    public:
        /// <summary>
        /// 设置 OIT 管理器（nullptr 关闭 OIT，默认 nullptr）
        /// </summary>
        /// <param name="oit">新的 OIT 管理器</param>
        void            setOITManager(OITManager oit)   { _oitManager = std::move(oit); }
        /// <summary>
        /// 获取 OIT 管理器
        /// </summary>
        /// <returns>OIT 管理器</returns>
        OITManager      oitManager() const              { return _oitManager; }
        /// <summary>
        /// 纹理管理器(按格式与尺寸分组管理纹理, 支持合并为数组纹理)
        /// </summary>
        /// <returns>纹理管理器引用</returns>
        FETextureSys&   textureSys()                    { return  _textureSys; }
        /// <summary>
        /// 纹理管理器(const)
        /// </summary>
        /// <returns>纹理管理器常量引用</returns>
        const   FETextureSys&   textureSys() const      { return  _textureSys; }
        /// <summary>
        /// transmission 场景折射纹理(resize 时创建;材质经 setSceneTexture 挂接)
        /// </summary>
        TexPtr          sceneTexture() const            { return _sceneTex; }
        /// <summary>
        /// 平面镜面反射(水面反射纹理/水面高度)
        /// </summary>
        FEPlanarReflection* planarReflection()          { return _planarReflection.get(); }
        /// <summary>
        /// 开启/关闭平面反射趟(默认关闭;使用水面材质时开启)
        /// </summary>
        void            setPlanarReflectionEnabled(bool enable) { _planarReflectionEnabled = enable; }
        /// <summary>
        /// 平面反射趟是否开启
        /// </summary>
        bool            planarReflectionEnabled() const { return _planarReflectionEnabled; }
        /// <summary>
        /// 开启/关闭基础 PBR 模式(默认开启)。
        /// 开启时屏蔽阴影/平面反射/反射探针/天空环境烘焙/transmission 折射双趟/
        /// OIT 三趟/选中描边,整帧只走一趟 PBR 主渲染,用于先验证 PBR 核心链路;
        /// 关闭后恢复全部渲染趟
        /// </summary>
        /// <param name="enable">true 表示只渲染基础 PBR 主趟</param>
        void            setBasicPbrOnly(bool enable)     { _basicPbrOnly = enable; }
        /// <summary>
        /// 是否处于基础 PBR 模式
        /// </summary>
        /// <returns>true 表示非核心渲染趟已被屏蔽</returns>
        bool            basicPbrOnly() const            { return _basicPbrOnly; }
        /// <summary>
        /// 多趟渲染是否可用:要求运行时未开启基础 PBR 模式,
        /// 且编译开关 FE_MULTI_PASS_ENABLED 未被冻结。
        /// 阴影/平面反射/反射探针/天空烘焙/折射/OIT/选中描边都以此为准
        /// </summary>
        /// <returns>true 表示可建立除 base 主趟之外的额外趟</returns>
        bool            multiPassEnabled() const        { return !_basicPbrOnly && (FE_MULTI_PASS_ENABLED != 0); }
        /// <summary>
        /// 创建实时反射探针(cubemap 环境映射),并登记到场景;
        /// 每帧在主趟之前自动捕获。owner 为探针所属节点(捕获时排除自身)
        /// </summary>
        /// <param name="owner">探针位置的参考节点(通常为玻璃球节点)</param>
        /// <param name="size">cubemap 单面边长</param>
        ReflectionProbe createReflectionProbe(Node owner,uint size = 256);
        /// <summary>
        /// 把指定相机的数据写入全局相机 UBO(录制到 cmd 中)。
        /// 反射探针逐面渲染时切换相机,结束后由 FEScene 恢复主相机
        /// </summary>
        void            writeCameraData(CMDPtr cmd,const Camera& camera);
        /// <summary>
        /// 收集节点中指定类型的组件,并定位它们所属的组件系统
        /// </summary>
        /// <typeparam name="TObject">组件类型，例如FEAnimation </typeparam>
        /// <param name="sysMgr">组件系统管理</param>
        /// <param name="nodes">节点对象集合</param>
        /// <param name="coms">输出:收集到的组件</param>
        /// <returns>组件系统;没有该类型组件或系统未注册时返回 nullptr</returns>
        template<typename TObject>
        static  ComSys  queryComSys(FEComponentSysMgr& sysMgr,const Nodes&  nodes,Components& coms)
        {
            const   size_t  nCount  =   FEComponentSys::countObjects<TObject>(nodes);
            if (nCount == 0)
                return  nullptr;
            coms.reserve(nCount);
            FEComponentSys::collectObjects<TObject>(nodes,coms);
            return  comSysOf(sysMgr,coms);
        }
        /// <summary>
        /// 由已收集的组件列表定位其所属组件系统(取首个组件的 ComSysId 属性)
        /// </summary>
        /// <param name="sysMgr">组件系统管理</param>
        /// <param name="coms">已收集的同类组件</param>
        /// <returns>组件系统;列表为空或系统未注册时返回 nullptr</returns>
        static  ComSys  comSysOf(FEComponentSysMgr& sysMgr,const Components& coms)
        {
            if (coms.empty())
                return  nullptr;
            Component   com     =   coms.front();
            CLSVar      prop;
            bool        result  =   com->property().query(ComSysId,prop);
            assert(result);
            if (!result)
                return  nullptr;
            assert(std::holds_alternative<FEUuid>(prop));

            if (!std::holds_alternative<FEUuid>(prop))
                return  nullptr;
            ComponentSys    comSys  =   sysMgr.query(std::get<FEUuid>(prop));
            assert(comSys != nullptr);
            return  comSys;
        }
        /// <summary>
        /// 把已收集好的组件分发到其所属系统:与 dispatchToSystem 等价,
        /// 但组件列表由调用方一次遍历收集,避免每类组件各扫一遍节点树
        /// </summary>
        /// <param name="sysMgr">组件系统管理</param>
        /// <param name="coms">已收集的组件列表</param>
        /// <returns>返回加到系统中的组件数</returns>
        static  size_t  dispatchComponents(FEComponentSysMgr& sysMgr,const Components& coms)
        {
            ComSys  comSys  =   comSysOf(sysMgr,coms);
            if (comSys == nullptr)
                return  0;
            return  comSys->addObjects(coms);
        }
        /// <summary>
        /// 实现组件到系统见系统的分发功能
        /// 函数收集指定类型的组件，然后分发到对应的组件系统
        /// 典型应用场景: addToSystem<FEAnimation>(...);
        /// </summary>
        /// <typeparam name="TObject">类型，例如FEAnimation </typeparam>
        /// <param name="sysMgr">组件系统管理</param>
        /// <param name="nodes">节点对象集合</param>
        /// <returns>返回加到系统中的组件数</returns>
        template<typename TObject>
        static  size_t  dispatchToSystem(FEComponentSysMgr& sysMgr,const Nodes&  nodes)
        {
            Components  coms;
            ComponentSys    comSys  =   queryComSys<TObject>(sysMgr,nodes,coms);
            if (comSys == nullptr)
                return  0;
            return  comSys->addObjects(coms);
        }
        /// <summary>
        /// dispatchToSystem 的逆操作:把指定类型的组件从对应组件系统中摘除
        /// </summary>
        /// <typeparam name="TObject">类型，例如FEAnimation </typeparam>
        /// <param name="sysMgr">组件系统管理</param>
        /// <param name="nodes">节点对象集合</param>
        /// <returns>返回从系统中移除的组件数</returns>
        template<typename TObject>
        static  size_t  removeFromSystem(FEComponentSysMgr& sysMgr,const Nodes&  nodes)
        {
            Components      coms;
            ComponentSys    comSys  =   queryComSys<TObject>(sysMgr,nodes,coms);
            if (comSys == nullptr)
                return  0;
            return  comSys->removeObjects(coms);
        }
        /// <summary>
        /// 把指定类型组件的宿主节点登记到组件系统的更新列表,
        /// 由系统在 updateObjectList 中统一执行 update + fireChanged。
        /// 事件链路不再调用本函数(避免组件系统自续回环),仅保留给主动登记场景
        /// </summary>
        /// <typeparam name="TObject">类型，例如FEAnimation </typeparam>
        /// <param name="sysMgr">组件系统管理</param>
        /// <param name="nodes">节点对象集合</param>
        /// <returns>返回新加入更新列表的节点数</returns>
        template<typename TObject>
        static  size_t  updateToSystem(FEComponentSysMgr& sysMgr,const Nodes&  nodes)
        {
            Components      coms;
            ComponentSys    comSys  =   queryComSys<TObject>(sysMgr,nodes,coms);
            if (comSys == nullptr)
                return  0;
            /// updateObjectList 里按 cast<FENode> 刷新,所以更新列表存的是
            /// 组件的宿主节点;同一节点的多个组件由 addObjects 去重,
            /// 空宿主必须剔除,否则后续 cast 会解空指针
            Objects         objects;
            objects.reserve(coms.size());
            for (auto& com : coms)
            {
                Object  owner   =   com->owner();
                if (owner != nullptr)
                    objects.push_back(owner);
            }
            return  comSys->updateList().addObjects(objects);
        }
    };

    /// <summary>
    /// 场景智能指针别名
    /// </summary>
    using   Scene =   SharedPtr<FEScene>;
}
