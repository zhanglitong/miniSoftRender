#pragma     once
#include    "FELog.hpp"
#include    "FEKeyValues.hpp"
#include    "FEFileFormat.hpp"
#include    "FEAllocator.hpp"
#include    "FEObject.h"
#include    "FEWindow.hpp"
#include    "FEAnchor.hpp"
#include    "FESetting.hpp"


namespace   FE
{
    /// <summary>
    /// File format reader
    /// </summary>
    using   FFReader            =   FEKeyValues<String,FEFileFormat>;
    /// <summary>
    /// File format writer
    /// </summary>
    using   FFWriter            =   FEKeyValues<String,FEFileFormat>;
    using   FECreators          =   FEKeyValues<FEUuid,FECreator>;

    #define LOG_DBG(fmt, ...)   _ctx.log().debug(fmt, ##__VA_ARGS__)
    #define LOG_EVT(fmt, ...)   _ctx.log().event(fmt, ##__VA_ARGS__)
    #define LOG_INF(fmt, ...)   _ctx.log().infor(fmt, ##__VA_ARGS__)
    #define LOG_WAR(fmt, ...)   _ctx.log().warning(fmt, ##__VA_ARGS__)
    #define LOG_ERR(fmt, ...)   _ctx.log().error(fmt, ##__VA_ARGS__)
    #define LOG_EXC(fmt, ...)   _ctx.log().exc(fmt, ##__VA_ARGS__)

    /// 流式日志:构造 LogStream 时判定级别,未启用则整条 << 链空转(不格式化/不分配);
    /// 括号保证整体是一个表达式,可安全用于 if/else、三元等位置
    #define LG_DBG   ( _ctx.log().stream(FELog::LEVEL_DEBUG)     )
    #define LG_EVT   ( _ctx.log().stream(FELog::LEVEL_EVENT)     )
    #define LG_INF   ( _ctx.log().stream(FELog::LEVEL_INFOR)     )
    #define LG_WAR   ( _ctx.log().stream(FELog::LEVEL_WARNING)   )
    #define LG_ERR   ( _ctx.log().stream(FELog::LEVEL_ERROR)     )
    #define LG_EXC   ( _ctx.log().stream(FELog::LEVEL_EXCEPTION) )

    namespace   fs  =   std::filesystem;

    class   FEDevice;
    class   FECamera;
    class   FEWindow;
    class   FENodeTree;
    class   FEViewer;
    class   FEEnvironment;
    class   FEMaterialSystem;
    class   FETextureTable;
    /// <summary>
    /// 引擎全局上下文:持有日志、配置、设备/窗口/场景/节点树等全局对象,
    /// 并提供命令行参数、路径解析与帧时间等公共查询入口
    /// </summary>
    class   FE_API  FEContext
    {
    public:
        friend  class   FEScene;
        /// <summary>
        /// 文件格式注册表的访问入口,数据(读取器/写入器格式表)由 FEContext 持有
        /// </summary>
        friend  class   FEFileFormatRegistry;
        /// <summary>
        /// 资源统计:在资源对象的构造函数里自增、析构函数里自减,
        /// 实时反映上下文内当前存活对象数量,取代过去遍历节点树/扫描文件得到统计值的做法。
        /// 计数使用 relaxed 原子操作:后台加载线程同样会创建节点/网格/材质,
        /// 这里只为跨线程正确性,不参与任何同步;单次开销就是一条原子加/减指令。
        /// 需统计新的资源类型时,在此新增计数与 add/remove 接口,并在对应类的构造/析构函数里成对调用
        /// </summary>
        struct  ResourceStats
        {
            /// <summary>
            /// 节点对象 +1:FENode 及其全部子类(几何/相机/光源/骨骼等)的构造函数调用,
            /// 拷贝构造同样计入(拷贝产生的是新的存活对象)
            /// </summary>
            void    addNode()
            {
                _nodes.fetch_add(1,std::memory_order_relaxed);
            }
            /// <summary>
            /// 节点对象 -1:FENode 析构函数调用
            /// </summary>
            void    removeNode()
            {
                _nodes.fetch_sub(1,std::memory_order_relaxed);
            }
            /// <summary>
            /// 网格对象 +1:FEMesh 及其全部子类的构造函数调用
            /// </summary>
            void    addMesh()
            {
                _meshes.fetch_add(1,std::memory_order_relaxed);
            }
            /// <summary>
            /// 网格对象 -1:FEMesh 析构函数调用
            /// </summary>
            void    removeMesh()
            {
                _meshes.fetch_sub(1,std::memory_order_relaxed);
            }
            /// <summary>
            /// 材质对象 +1:FEMaterial 及其全部子类的构造函数调用
            /// </summary>
            void    addMaterial()
            {
                _materials.fetch_add(1,std::memory_order_relaxed);
            }
            /// <summary>
            /// 材质对象 -1:FEMaterial 析构函数调用
            /// </summary>
            void    removeMaterial()
            {
                _materials.fetch_sub(1,std::memory_order_relaxed);
            }
            /// <summary>
            /// 动画组件 +1:FEAnimation 及其全部子类的构造函数调用
            /// </summary>
            void    addAnimation()
            {
                _animations.fetch_add(1,std::memory_order_relaxed);
            }
            /// <summary>
            /// 动画组件 -1:FEAnimation 析构函数调用
            /// </summary>
            void    removeAnimation()
            {
                _animations.fetch_sub(1,std::memory_order_relaxed);
            }
            /// <summary>
            /// 几何体对象 +1:FEGeometry 及其全部子类的构造函数调用
            /// </summary>
            void    addGeometry()
            {
                _geometries.fetch_add(1,std::memory_order_relaxed);
            }
            /// <summary>
            /// 几何体对象 -1:FEGeometry 析构函数调用
            /// </summary>
            void    removeGeometry()
            {
                _geometries.fetch_sub(1,std::memory_order_relaxed);
            }
            /// <summary>
            /// 纹理对象 +1:FETexture 及其全部子类的构造函数调用
            /// </summary>
            void    addTexture()
            {
                _textures.fetch_add(1,std::memory_order_relaxed);
            }
            /// <summary>
            /// 纹理对象 -1:FETexture 析构函数调用
            /// </summary>
            void    removeTexture()
            {
                _textures.fetch_sub(1,std::memory_order_relaxed);
            }
            /// <summary>
            /// 属性组件 +1:FEProperty 及其全部子类的构造函数调用
            /// </summary>
            void    addProperty()
            {
                _properties.fetch_add(1,std::memory_order_relaxed);
            }
            /// <summary>
            /// 属性组件 -1:FEProperty 析构函数调用
            /// </summary>
            void    removeProperty()
            {
                _properties.fetch_sub(1,std::memory_order_relaxed);
            }
            /// <summary>
            /// 当前存活节点总数
            /// </summary>
            /// <returns>节点个数</returns>
            int64   nodes() const
            {
                return  _nodes.load(std::memory_order_relaxed);
            }
            /// <summary>
            /// 当前存活网格总数
            /// </summary>
            /// <returns>网格个数</returns>
            int64   meshes() const
            {
                return  _meshes.load(std::memory_order_relaxed);
            }
            /// <summary>
            /// 当前存活材质总数
            /// </summary>
            /// <returns>材质个数</returns>
            int64   materials() const
            {
                return  _materials.load(std::memory_order_relaxed);
            }
            /// <summary>
            /// 当前存活动画组件总数
            /// </summary>
            /// <returns>动画组件个数</returns>
            int64   animations() const
            {
                return  _animations.load(std::memory_order_relaxed);
            }
            /// <summary>
            /// 当前存活几何体总数
            /// </summary>
            /// <returns>几何体个数</returns>
            int64   geometries() const
            {
                return  _geometries.load(std::memory_order_relaxed);
            }
            /// <summary>
            /// 当前存活纹理总数
            /// </summary>
            /// <returns>纹理个数</returns>
            int64   textures() const
            {
                return  _textures.load(std::memory_order_relaxed);
            }
            /// <summary>
            /// 当前存活属性组件总数
            /// </summary>
            /// <returns>属性组件个数</returns>
            int64   properties() const
            {
                return  _properties.load(std::memory_order_relaxed);
            }
        private:
            /// <summary>
            /// 存活节点数(含全部子类),FENode 构造/析构维护
            /// </summary>
            AtomicInt64     _nodes          =   {0};
            /// <summary>
            /// 存活网格数(含全部子类),FEMesh 构造/析构维护
            /// </summary>
            AtomicInt64     _meshes         =   {0};
            /// <summary>
            /// 存活材质数(含全部子类),FEMaterial 构造/析构维护
            /// </summary>
            AtomicInt64     _materials      =   {0};
            /// <summary>
            /// 存活动画组件数(含全部子类),FEAnimation 构造/析构维护
            /// </summary>
            AtomicInt64     _animations     =   {0};
            /// <summary>
            /// 存活几何体数(含全部子类),FEGeometry 构造/析构维护
            /// </summary>
            AtomicInt64     _geometries     =   {0};
            /// <summary>
            /// 存活纹理数(含全部子类),FETexture 构造/析构维护
            /// </summary>
            AtomicInt64     _textures       =   {0};
            /// <summary>
            /// 存活属性组件数(含全部子类),FEProperty 构造/析构维护
            /// </summary>
            AtomicInt64     _properties     =   {0};
        };
    protected:
        /// <summary>
        /// 构造:由单例接口 instance 创建
        /// </summary>
        FEContext();
        /// <summary>
        /// 析构:释放上下文持有的全局对象
        /// </summary>
        ~FEContext();
    public:
        /// <summary>
        /// 设置命令行参数
        /// </summary>
        /// <param name="argc">命令行参数个数</param>
        /// <param name="argv">命令行参数数组,argv[0] 为程序本身路径</param>
        void       setArg(int argc, char** argv)
        {
            _args.clear();
            for (int i = 0; i < argc; i++)
            {
                _args.push_back(argv[i]);
            }
            /// 参数就绪后按规则加载与应用程序同名的配置(如 test.scene.cfg)
            loadSetting();
        }
        /// <summary>
        /// 获取参数列表,用于解析命令行参数
        /// </summary>
        /// <returns>命令行参数列表,第一个参数是程序本身路径</returns>
        auto&       args() const
        {
            return  _args;
        }
        /// <summary>
        /// 获取全局配置的落盘路径
        /// </summary>
        /// <returns>配置文件路径,空表示未启用持久化</returns>
        const auto& settingPath() const
        {
            return  _settingPath;
        }
        /// <summary>
        /// 获取日志对象,用于输出调试/运行时信息
        /// </summary>
        /// <returns>日志对象引用</returns>
        FELog&      log()
        {
            assert(_log!=nullptr);
            return  *_log;
        }
        /// <summary>
        /// 全局配置
        /// </summary>
        /// <returns>可修改的配置对象引用</returns>
        auto&       setting()
        {
            return  _setting;
        }
        /// <summary>
        /// 全局配置(只读)
        /// </summary>
        /// <returns>常量配置对象引用</returns>
        auto&       setting() const
        {
            return  _setting;
        }
        /// <summary>
        /// 设置工作目录，一般是跟exe同一个目录
        /// </summary>
        /// <param name="path">工作目录路径,可为相对路径</param>
        /// <returns>this,支持链式调用</returns>
        auto&       setWorkPath(const String& path)
        {
            fs::path    abs =   std::filesystem::weakly_canonical(path);
            _workPath       =   abs.string();
            return  *this;
        }
        /// <summary>
        /// 资源目录，一般是exe/../
        /// </summary>
        /// <param name="path">资源根目录路径,可为相对路径</param>
        /// <returns>this,支持链式调用</returns>
        auto&       setResourcePath(const String& path)
        {
            fs::path    abs = std::filesystem::weakly_canonical(path);
            _resourcePath   =   abs.string();
            /// 资源路径就绪后加载系统默认配置(与参数加载先后无关,层标记保证高层优先)
            applySystemSetting();
            /// 同步资源根目录给资源管理器:磁盘绝对路径据此换算内嵌资源的相对 key
            updateAssetsRootPath();
            return  *this;
        }
        /// <summary>
        /// 当前工作路径
        /// </summary>
        /// <returns>工作目录的绝对路径</returns>
        String      workPath() const
        {
            return  _workPath;
        }
        /// <summary>
        /// 资源路径根目录
        /// </summary>
        /// <returns>资源根目录的绝对路径</returns>
        String      resourcePath() const
        {
            return  _resourcePath;
        }
        /// <summary>
        /// 以资源根目录(resourcePath)为基准,把相对路径解析成绝对路径;
        /// 传入的已是绝对路径时直接规范化。
        /// weakly_canonical 不要求目标存在,所以引用未生成的文件也能得到完整路径
        /// </summary>
        /// <param name="relativePath">相对资源根目录的路径,如 "data/fonts/consola.ttf"</param>
        /// <returns>规范化后的绝对路径</returns>
        String      absolutePath(const String& relativePath) const
        {
            fs::path    rel(relativePath);
            fs::path    abs =   rel.is_absolute()
                                ?   rel
                                :   fs::path(_resourcePath) / rel;
            return  fs::weakly_canonical(abs).string();
        }
        /// <summary>
        /// 获取图形设备
        /// </summary>
        /// <returns>设备对象引用</returns>
        FEDevice&   device();
        /// <summary>
        /// 是否已创建图形设备:纯数据加载(离屏/测试)没有设备,不能创建 GPU 资源
        /// </summary>
        /// <returns>true 表示设备可用</returns>
        bool        hasDevice() const;

        /// <summary>
        /// 获取场景对象(显示侧),未创建时为空
        /// </summary>
        /// <returns>场景指针,可能为 nullptr</returns>
        FEScene*    scene();
        /// <summary>
        /// 节点树:与 FEScene 平级,负责数据(节点层级/增删),
        /// FEScene 只负责显示;两者可以独立使用,需要显示的数据再由外部加入场景
        /// </summary>
        /// <returns>节点树对象引用</returns>
        FENodeTree& nodeTree();
        /// <summary>
        /// 全局内建环境(IBL):镜面预滤波/辐照度 cubemap 与 BRDF LUT,
        /// 与场景无关、全局唯一,材质默认引用它
        /// </summary>
        /// <returns>内建环境对象引用</returns>
        FEEnvironment& environment();
        /// <summary>
        /// 材质管理系统:按着色器程序懒创建材质类型,集中持有母版管线与
        /// 趟变体缓存;材质实例通过它取类型,不再各自持有管线
        /// </summary>
        /// <returns>材质管理系统引用</returns>
        FEMaterialSystem& materialSystem();
        /// <summary>
        /// 纹理句柄表:材质参数表用它保存纹理的稳定索引,
        /// 索引不随纹理增删或纹理组内层号变化而失效
        /// </summary>
        /// <returns>纹理句柄表引用</returns>
        FETextureTable& textureTable();
        /// <summary>
        /// 资源统计(节点/网格/材质的存活数量),
        /// 由各对象的构造/析构函数实时维护,查询是 O(1) 的原子读取
        /// </summary>
        /// <returns>统计对象引用</returns>
        auto&       stats()
        {
            return  _resourceStats;
        }
        /// <summary>
        /// 资源统计(只读)
        /// </summary>
        /// <returns>常量统计对象引用</returns>
        const   auto&   stats() const
        {
            return  _resourceStats;
        }
        /// <summary>
        /// 获取当前活动的摄像机
        /// </summary>
        /// <returns>摄像机对象引用</returns>
        FECamera&   activeCamera();
        /// <summary>
        /// 请求下一帧渲染
        /// </summary>
        void        requireNextFrame();
        /// <summary>
        /// 获取当前摄像机的投影视图矩阵
        /// </summary>
        /// <returns>投影视图矩阵</returns>
        mat4r       mvp();

        /// <summary>
        /// 获取 UI 锚点对象
        /// </summary>
        /// <returns>锚点对象引用</returns>
        FEAnchor&   anchor()
        {
            return  *_anchor->as<FEAnchor>();
        }
        /// <summary>
        /// 获取 UI 锚点对象(只读)
        /// </summary>
        /// <returns>常量锚点对象引用</returns>
        const FEAnchor&   anchor() const
        {
            return  *_anchor->as<FEAnchor>();
        }
        /// <summary>
        /// 如果有窗口系统，返回窗口的宽度和高度
        /// 如果没有返回UintMax32
        /// </summary>
        /// <returns>窗口宽度;无窗口时返回 UintMax32</returns>
        uint32      windowsWidth()  const;
        /// <summary>
        /// 获取窗口高度
        /// </summary>
        /// <returns>窗口高度;无窗口时返回 UintMax32</returns>
        uint32      windowsHeight() const;
        /// <summary>
        /// 设置平台窗口
        /// </summary>
        /// <param name="window">平台窗口指针,可为 nullptr</param>
        void        setWindow(FEWindow* window)
        {
            _window =   window;
        }
        /// <summary>
        /// 平台窗口(未创建时为空),用于取原生窗口句柄等
        /// </summary>
        /// <returns>平台窗口指针,可能为 nullptr</returns>
        FEWindow*   window()
        {
            return  _window ? _window->as<FEWindow>() : nullptr;
        }
        /// <summary>
        /// 获取一帧花费的时间
        /// </summary>
        /// <returns>本帧耗时(秒)</returns>
        real        deltaTime() const
        {
            return  _deltaTime;
        }
        /// <summary>
        /// 设置帧时间
        /// </summary>
        /// <param name="tm">本帧耗时(秒)</param>
        /// <returns>this,支持链式调用</returns>
        auto&       setDeltaTime(const real& tm)
        {
            _deltaTime  =   tm;
            return  *this;
        }
        /// <summary>
        /// 单调递增帧序号(每帧 onFrameStart 递增):供材质等按帧缓存/节流查询使用
        /// </summary>
        /// <returns>当前帧序号</returns>
        uint64      frameIndex() const
        {
            return  _frameIndex;
        }
        /// <summary>
        /// 帧序号递增(FEScene::onFrameStart 每帧调用)
        /// </summary>
        void        nextFrame()
        {
            ++_frameIndex;
        }

        /// <summary>
        /// 销毁上下文持有的全部全局对象
        /// </summary>
        void    destroy();
    public:
        /// <summary>
        /// 获取全局唯一的上下文实例
        /// </summary>
        /// <returns>上下文单例引用</returns>
        static  FEContext&  instance();
        /// <summary>
        /// 获取类型创建器表,用于按类型 Id 创建对象
        /// </summary>
        /// <returns>创建器表引用</returns>
        static  FECreators& creators();
    protected:
        /// <summary>
        /// 按应用同名规则加载全局配置,setArg 之后调用
        /// </summary>
        void        loadSetting();
        /// <summary>
        /// 注册代码级默认值(Builtin 层),须先于两层文件加载
        /// </summary>
        void        registerDefaults();
        /// <summary>
        /// 加载系统默认配置(data/config/default.cfg),只执行一次
        /// </summary>
        void        applySystemSetting();
        /// <summary>
        /// 加载应用同名配置(App 层),只执行一次
        /// </summary>
        void        applyAppSetting();
        /// <summary>
        /// 把全局配置写回应用同名文件,destroy 时调用
        /// </summary>
        void        saveSetting();
        /// <summary>
        /// 把资源根目录同步给资源管理器:内嵌资源 key 相对资源根目录下的 data 目录
        /// (如 "pipeline/pbr.xml" 对应 &lt;resourcePath&gt;/data/pipeline/pbr.xml)
        /// </summary>
        void        updateAssetsRootPath();
        /// <summary>
        /// 一帧花费的时间，第一帧肯定是0，
        /// </summary>
        real        _deltaTime  =   0;
        /// <summary>
        /// 单调递增帧序号
        /// </summary>
        uint64      _frameIndex =   0;
        /// <summary>
        /// 日志对象,由上下文创建时初始化
        /// </summary>
        LogPtr      _log;
        /// <summary>
        /// 全局配置(分层:内置默认/系统/应用)
        /// </summary>
        FESetting   _setting;
        /// <summary>
        /// 全局配置的落盘路径,空表示未启用持久化
        /// </summary>
        String      _settingPath;
        /// <summary>
        /// 系统默认配置(可空)是否已加载
        /// </summary>
        bool        _systemSettingLoaded =   false;
        /// <summary>
        /// 应用配置是否已加载
        /// </summary>
        bool        _appSettingLoaded    =   false;
        /// <summary>
        /// 图形设备对象
        /// </summary>
        Object      _device;
        /// <summary>
        /// 渲染系统对象(实例/表面/适配器):设备依赖它,
        /// 由上下文与设备同生命周期持有,保证比设备销毁得更晚
        /// </summary>
        Object      _renderSys;
        /// <summary>
        /// UI 锚点对象
        /// </summary>
        Object      _anchor;
        /// <summary>
        /// 平台窗口对象
        /// </summary>
        Object      _window;
        /// <summary>
        /// 场景对象(显示侧)
        /// </summary>
        Object      _scene;
        /// <summary>
        /// 节点树(数据侧),与 _scene 平级
        /// </summary>
        Object      _nodeTree;
        /// <summary>
        /// 全局内建环境(IBL 贴图),材质默认引用
        /// </summary>
        Object      _environment;
        /// <summary>
        /// 材质管理系统:持有全部材质类型及其 GPU 侧管线缓存,
        /// 必须在设备销毁前释放
        /// </summary>
        std::unique_ptr<FEMaterialSystem>   _materialSystem;
        /// <summary>
        /// 纹理句柄表:为材质参数表提供稳定纹理索引,
        /// 必须在材质实例析构前存活
        /// </summary>
        std::unique_ptr<FETextureTable>     _textureTable;
        /// <summary>
        /// 资源统计实例:节点/网格/材质的构造与析构函数通过所属上下文的 stats() 增减这里的计数,
        /// 因此统计值随上下文生命周期存在,并随对象创建/销毁实时变化
        /// </summary>
        ResourceStats       _resourceStats;
        /// <summary>
        /// 工作目录绝对路径
        /// </summary>
        String      _workPath;
        /// <summary>
        /// 资源根目录绝对路径
        /// </summary>
        String      _resourcePath;
        /// <summary>
        /// 文件格式读取器/写入器注册表,由 FEFileFormatRegistry 注册和查询
        /// </summary>
        FFReader    _readers;
        /// <summary>
        /// 文件格式写入器注册表,与 _readers 配套使用
        /// </summary>
        FFWriter    _writers;
        /// <summary>
        /// 应用程序启动时的命令行参数,第一个参数是程序本身路径
        /// </summary>
        Strings     _args;
    };
}


