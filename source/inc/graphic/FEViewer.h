#pragma     once

#include    "../FEInput.hpp"
#include    "../FECamera.hpp"
#include    "../FETimestamp.hpp"
#include    "../FEApp.hpp"
#include    "FEFrameBuffer.h"

#include    <vector>

namespace   FE
{
    /// <summary>
    /// Viewer 内的一趟渲染配方:只描述顺序、层掩码与附件加载/解析策略,
    /// 不持有任何 GPU 资源。运行时由场景渲染图(RDG)按配方建趟,
    /// 再由所属 Viewer 录制这一趟的绘制命令
    /// </summary>
    struct  ViewerPassDesc
    {
        String      _name;                      ///< 趟名(用于调试与 RDG pass 命名)
        uint32      _usages         =   0;      ///< 本趟允许绘制的 ViewerUsage 位
        bool        _clearColor     =   false;  ///< 颜色附件是否清屏
        bool        _clearDepth     =   false;  ///< 深度附件是否清屏
        bool        _resolve        =   false;  ///< 是否在本趟末尾解析 MSAA
    };

    /// <summary>
    /// 可以理解为一个场景的渲染器，负责管理场景中的所有对象，处理输入事件，并与渲染系统进行交互。它继承自FEObject和FEInput类，具有对象管理和输入处理的能力。
    /// 典型应用场景:
    /// 1.实现一个小地图
    /// 2.实现一个场景的预览窗口
    /// 3.后期效果预渲染
    /// 4.ui界面渲染
    /// 5.背景渲染
    ///
    /// 每一个viewer 可以有自己的相机
    /// 如果没有指定，则使用系统默认的相机
    /// </summary>
    class   FE_API  FEViewer
        :public FEObject
        ,public FEInput
    {
    public:
        /// <summary>
        /// 查看器标志位
        /// </summary>
        enum    ViewerFlag:uint32_t
        {
            FLAG_RESIZABLE      =    ObjectFlag::FLAG_LAST,    ///< 是否随窗口尺寸变化
        };
        /// <summary>
        /// 查看器标志集合
        /// </summary>
        using   ViewerUsages    =   FEFlags<ViewerFlag, uint32_t>;
    public:
        friend  class   FEContext;
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="camera">查看器相机</param>
        /// <param name="fbo">渲染目标帧缓冲</param>
        /// <param name="usages">查看器标志集合</param>
        FEViewer(FEContext& ctx,Camera camera,FrameBuffer fbo,ViewerUsages usages)
            :FEObject(ctx)
            ,_usages(usages)
            ,_camera(camera)
            ,_fbo(fbo)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源查看器</param>
        FEViewer(const FEViewer& other)
            :FEObject(other)
            , _usages(other._usages)
            , _camera(other._camera)
            , _fbo(other._fbo)
            , _passes(other._passes)
        {}

        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEViewer() = default;
        /// <summary>
        /// 初始化viewer,如果没有指定宽高(MaxUint32) ,则使用系统默认的宽高(一般是窗口的宽高)，如果没有窗口则使用默认的宽高(一般是1920x1080)
        /// </summary>
        /// <param name="off">视口左上角偏移</param>
        /// <param name="w">视口宽,未指定时取系统默认</param>
        /// <param name="h">视口高,未指定时取系统默认</param>
        /// <param name="usages">查看器标志集合</param>
        /// <returns>是否初始化成功</returns>
        virtual bool    setup(const uint2& off,uint w = MaxUint32, uint h = MaxUint32, ViewerUsages usages = USAGE_Scene);

        /// <summary>
        /// 销毁查看器资源
        /// </summary>
        virtual void    destroy();
        /// <summary>
        /// 设置视口
        /// </summary>
        /// <param name="rect">视口矩形</param>
        inline  void    setViewPort(const RectU32& rect)
        {
            _rect   =   rect;
        }
        /// <summary>
        /// 覆盖渲染视口尺寸(默认取 FBO 尺寸或场景渲染尺寸):
        /// 反射探针把 cubemap 单面作为渲染目标时,渲染尺寸与场景主视口不同
        /// </summary>
        /// <param name="width">视口宽</param>
        /// <param name="height">视口高</param>
        inline  void    setViewSize(uint width,uint height)
        {
            _viewW  =   width;
            _viewH  =   height;
        }
        /// <summary>
        /// 计算本 viewer 本次实际生效的渲染层掩码
        /// </summary>
        /// <param name="requested">消息携带的请求层掩码,0 表示不限</param>
        /// <returns>生效掩码 = 自身层掩码 & 请求层掩码</returns>
        uint32  activeUsages(uint32 requested) const
        {
            return  (requested != 0) ? (_usages.data() & requested) : _usages.data();
        }
        /// <summary>
        /// 工厂是否属于本 viewer 本次的绘制集合。
        /// 裁剪与绘制必须共用该判断,否则会出现"绘制了但没裁剪"读到陈旧间接命令
        /// </summary>
        /// <param name="factoryUsages">工厂声明的层掩码</param>
        /// <param name="requested">消息携带的请求层掩码,0 表示不限</param>
        /// <returns>属于本趟绘制集合返回 true</returns>
        bool    accepts(uint32 factoryUsages,uint32 requested) const
        {
            return  (activeUsages(requested) & factoryUsages) != 0;
        }
        /// <summary>
        /// 获取查看器标志集合(const)
        /// </summary>
        /// <returns>标志集合常量引用</returns>
        const   auto&   usages() const
        {
            return  _usages;
        }
        /// <summary>
        /// 获取查看器标志集合
        /// </summary>
        /// <returns>标志集合引用</returns>
        inline  auto&   usages()
        {
            return  _usages;
        }
        /// <summary>
        /// 获取查看器相机
        /// </summary>
        /// <returns>相机</returns>
        inline  auto    camera() const
        {
            return  _camera;
        }
        /// <summary>
        /// 设置查看器相机
        /// </summary>
        /// <param name="cam">新的相机</param>
        inline  void    setCamera(Camera cam)
        {
            _camera =   cam;
        }
        /// <summary>
        /// 获取渲染目标帧缓冲
        /// </summary>
        /// <returns>帧缓冲</returns>
        inline  auto    fbo() const
        {
            return  _fbo;
        }
        /// <summary>
        /// 设置渲染目标帧缓冲
        /// </summary>
        /// <param name="fbo">新的帧缓冲</param>
        inline  void    setFbo(FrameBuffer fbo)
        {
            _fbo    =   fbo;
        }
        /// <summary>
        /// 设置该 Viewer 的完整渲染配方(按顺序执行)
        /// </summary>
        /// <param name="passes">新的 pass 配方列表</param>
        inline  void    setPasses(const std::vector<ViewerPassDesc>& passes)
        {
            _passes =   passes;
        }
        /// <summary>
        /// 追加一趟渲染配方
        /// </summary>
        /// <param name="pass">待追加的 pass 描述</param>
        inline  void    addPass(const ViewerPassDesc& pass)
        {
            _passes.push_back(pass);
        }
        /// <summary>
        /// 清空渲染配方
        /// </summary>
        inline  void    clearPasses()
        {
            _passes.clear();
        }
        /// <summary>
        /// 获取渲染配方(const)
        /// </summary>
        /// <returns>pass 配方列表常量引用</returns>
        const   std::vector<ViewerPassDesc>&    passes() const
        {
            return  _passes;
        }
        /// <summary>
        /// 获取渲染配方
        /// </summary>
        /// <returns>pass 配方列表引用</returns>
        std::vector<ViewerPassDesc>&    passes()
        {
            return  _passes;
        }
        /// <summary>
        /// 判断是否配置了渲染配方
        /// </summary>
        /// <returns>配方非空时返回 true</returns>
        inline  bool    hasPasses() const
        {
            return  !_passes.empty();
        }
        /// <summary>
        /// 用作显示，调试使用，或者标记viewer的用途
        /// </summary>
        /// <returns>查看器名称</returns>
        const   auto&   name() const
        {
            return  _name;
        }
        /// <summary>
        /// 设置查看器名称
        /// </summary>
        /// <param name="name">新的名称</param>
        inline  void    setName(const String& name)
        {
            _name   =   name;
        }
        /// <summary>
        /// 窗口客户区坐标转换成 相对于 viewer 的坐标
        /// </summary>
        inline  int2    clientToViewer(const int2& client) const
        {
            return  client + int2(_rect.left(),_rect.top());
        }
        /// <summary>
        /// 处理消息事件，通常是输入事件，例如鼠标点击、键盘输入等。
        /// 该函数会根据传入的消息类型进行相应的处理，可以调用回调函数或者修改相机状态等。
        /// </summary>
        /// <param name="msg">待处理的消息</param>
        virtual void    onMessage(const FEMessage& msg) override;
    protected:
        /// <summary>
        /// 处理帧更新消息
        /// </summary>
        /// <param name="msg">更新消息</param>
        void    onUpdate(const MsgUpdate& msg);
        /// <summary>
        /// 逐工厂执行 GPU 裁剪:基类只用主相机视锥,
        /// 子类可覆写改用其它相机集合(如阴影各级光源相机)。
        /// 只处理本趟绘制集合内的工厂,避免对不参与绘制的工厂做无效计算
        /// </summary>
        /// <param name="requested">本趟请求的渲染层掩码,0 表示不限</param>
        virtual void    onCull(uint32 requested);
        /// <summary>
        /// 处理帧渲染消息
        /// </summary>
        /// <param name="msg">渲染消息</param>
        void    onRender(const MsgRender& msg);
        /// <summary>
        /// 处理尺寸变更消息
        /// </summary>
        /// <param name="msg">尺寸变更消息</param>
        void    onResize(const MsgResize& msg);
        /// <summary>
        /// 处理鼠标左键按下
        /// </summary>
        /// <param name="msg">按键消息</param>
        void    onLButtonDown(const MsgLButtonDown& msg);
        /// <summary>
        /// 处理鼠标右键按下
        /// </summary>
        /// <param name="msg">按键消息</param>
        void    onRButtonDown(const MsgRButtonDown& msg);
        /// <summary>
        /// 处理鼠标移动
        /// </summary>
        /// <param name="msg">移动消息</param>
        void    onMouseMove(const MsgMouseMove& msg);
        /// <summary>
        /// 处理滚轮消息
        /// </summary>
        /// <param name="">滚轮消息</param>
        void    onMouseWheel(const MsgMouseWheel&);
        /// <summary>
        /// 处理按键按下
        /// </summary>
        /// <param name="">按键消息</param>
        void    onKeyDown(const MsgKeyDown&);
        /// <summary>
        /// 处理按键抬起
        /// </summary>
        /// <param name="">按键消息</param>
        void    onKeyUp(const MsgKeyUp&);

    private:
        RectU32         _rect;                      ///< 视口矩形
        /// <summary>
        /// 视口尺寸覆盖(0=沿用 FBO/场景渲染尺寸)
        /// </summary>
        uint            _viewW  =   0;
        uint            _viewH  =   0;
        ViewerUsages    _usages =   0;              ///< 查看器标志集合
        Camera          _camera =   nullptr;        ///< 查看器相机
        FrameBuffer     _fbo    =   nullptr;        ///< 渲染目标帧缓冲
        String          _name;                      ///< 查看器名称
        std::vector<ViewerPassDesc> _passes;        ///< 该 Viewer 的渲染配方(顺序即执行顺序)
        aabb3dr         _aabb;                      ///< 查看器包围盒
    };
    /// <summary>
    /// 查看器智能指针别名
    /// </summary>
    using   Viewer =   SharedPtr<FEViewer>;
}
