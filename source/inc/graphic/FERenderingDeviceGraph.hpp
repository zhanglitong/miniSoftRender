#pragma     once

#include    "FEDefine.h"
#include    "FEMath.hpp"
#include    "FEFormat.hpp"
#include    "graphic/FEGImage.h"
#include    "graphic/FEGImageView.h"
#include    "graphic/FEGPUBuffer.h"
#include    "graphic/FECmdBuffer.h"

#include    <vector>
#include    <unordered_set>
#include    <functional>

namespace   FE
{
    /// <summary>
    /// 资源在一次写入后产生的版本号。0 表示该资源在帧内还没有被任何 pass 写入
    /// （import 资源可以直接从 0 读，代表外部已有内容）。
    /// </summary>
    using   RDGResourceVersion  =   uint32;

    /// <summary>
    /// 图内资源句柄：表下标 + 代数。代数用于识别跨帧/槽位复用后的悬空句柄，
    /// 句柄只在创建它的那张图（以及那一帧）内有效。
    /// </summary>
    struct  FERDGResourceId
    {
        static  constexpr   uint32  INVALID_INDEX   =   ~0u;

        uint32  _index      =   INVALID_INDEX;  ///< 资源表下标
        uint32  _generation =   0;              ///< 创建时的代数

        /// <summary>
        /// 判断句柄是否指向有效槽位（只校验下标，不校验代数）
        /// </summary>
        /// <returns>下标不是 INVALID_INDEX 时返回 true</returns>
        inline  bool    isValid()   const
        {
            return  _index != INVALID_INDEX;
        }
        /// <summary>
        /// 比较两个资源句柄是否指向同一槽位且代数一致
        /// </summary>
        /// <param name="rhs">待比较的句柄</param>
        /// <returns>下标与代数都相同时返回 true</returns>
        inline  bool    operator==(const FERDGResourceId& rhs) const
        {
            return  _index == rhs._index && _generation == rhs._generation;
        }
        /// <summary>
        /// 比较两个资源句柄是否不同
        /// </summary>
        /// <param name="rhs">待比较的句柄</param>
        /// <returns>任一字段不同时返回 true</returns>
        inline  bool    operator!=(const FERDGResourceId& rhs) const
        {
            return  !(*this == rhs);
        }
    };

    /// <summary>
    /// pass 句柄，语义同 FERDGResourceId
    /// </summary>
    struct  FERDGPassId
    {
        uint32  _index      =   FERDGResourceId::INVALID_INDEX;
        uint32  _generation =   0;

        /// <summary>
        /// 判断 pass 句柄是否指向有效槽位（只校验下标，不校验代数）
        /// </summary>
        /// <returns>下标不是 INVALID_INDEX 时返回 true</returns>
        inline  bool    isValid()   const
        {
            return  _index != FERDGResourceId::INVALID_INDEX;
        }
        /// <summary>
        /// 比较两个 pass 句柄是否指向同一槽位且代数一致
        /// </summary>
        /// <param name="rhs">待比较的句柄</param>
        /// <returns>下标与代数都相同时返回 true</returns>
        inline  bool    operator==(const FERDGPassId& rhs) const
        {
            return  _index == rhs._index && _generation == rhs._generation;
        }
        /// <summary>
        /// 比较两个 pass 句柄是否不同
        /// </summary>
        /// <param name="rhs">待比较的句柄</param>
        /// <returns>任一字段不同时返回 true</returns>
        inline  bool    operator!=(const FERDGPassId& rhs) const
        {
            return  !(*this == rhs);
        }
    };

    /// <summary>
    /// 资源类别
    /// </summary>
    enum    ERDGResourceKind : uint8
    {
        RDG_RK_NONE     =   0,      ///< 未指定
        RDG_RK_IMAGE    =   1,      ///< 图像资源
        RDG_RK_BUFFER   =   2,      ///< 缓冲资源
    };

    /// <summary>
    /// 资源生命周期类型
    /// </summary>
    enum    ERDGResourceLifetime : uint8
    {
        RDG_RL_IMPORTED     =   0,      ///< 外部持有，图不负责创建/销毁
        RDG_RL_TRANSIENT    =   1,      ///< 帧内临时资源，图负责生命周期
        RDG_RL_PERSISTENT   =   2,      ///< 跨帧资源（阴影 atlas、历史缓冲等）
    };

    /// <summary>
    /// 访问意图
    /// </summary>
    enum    ERDGAccess : uint8
    {
        RDG_ACCESS_READ         =   0,      ///< 只读
        RDG_ACCESS_WRITE        =   1,      ///< 只写
        RDG_ACCESS_READ_WRITE   =   2,      ///< 读写
    };

    /// <summary>
    /// 资源用途位标记。可组合，例如 DEPTH_ATTACHMENT | SHADER_READ 表示
    /// 深度模板在本次 pass 中既作为附件又可被采样（AO/阴影的前置条件）。
    /// </summary>
    enum    ERDGUsage : uint32
    {
        RDG_USAGE_NONE              =   0,          ///< 无用途
        RDG_USAGE_COLOR_ATTACHMENT  =   1u << 0,    ///< 颜色附件
        RDG_USAGE_DEPTH_ATTACHMENT  =   1u << 1,    ///< 深度附件
        RDG_USAGE_SHADER_READ       =   1u << 2,    ///< 着色器采样读取
        RDG_USAGE_UNIFORM_READ      =   1u << 3,    ///< 统一缓冲读取
        RDG_USAGE_STORAGE_READ      =   1u << 4,    ///< 存储缓冲读取
        RDG_USAGE_STORAGE_WRITE     =   1u << 5,    ///< 存储缓冲写入
        RDG_USAGE_VERTEX_READ       =   1u << 6,    ///< 顶点缓冲读取
        RDG_USAGE_INDEX_READ        =   1u << 7,    ///< 索引缓冲读取
        RDG_USAGE_INDIRECT_READ     =   1u << 8,    ///< 间接绘制参数读取
        RDG_USAGE_TRANSFER_SRC      =   1u << 9,    ///< 拷贝源
        RDG_USAGE_TRANSFER_DST      =   1u << 10,   ///< 拷贝目标
        RDG_USAGE_PRESENT           =   1u << 11,   ///< 呈现
    };

    /// <summary>
    /// 组合两个用途标记
    /// </summary>
    /// <param name="lhs">左操作数</param>
    /// <param name="rhs">右操作数</param>
    /// <returns>按位或后的用途标记</returns>
    inline  ERDGUsage   operator|(ERDGUsage lhs, ERDGUsage rhs)
    {
        return  ERDGUsage(uint32(lhs) | uint32(rhs));
    }
    /// <summary>
    /// 提取两个用途标记的公共位
    /// </summary>
    /// <param name="lhs">左操作数</param>
    /// <param name="rhs">右操作数</param>
    /// <returns>按位与后的用途标记</returns>
    inline  ERDGUsage   operator&(ERDGUsage lhs, ERDGUsage rhs)
    {
        return  ERDGUsage(uint32(lhs) & uint32(rhs));
    }
    /// <summary>
    /// 把右侧用途位并入左侧
    /// </summary>
    /// <param name="lhs">被修改的用途标记</param>
    /// <param name="rhs">要并入的用途位</param>
    /// <returns>左侧引用的自身，便于链式调用</returns>
    inline  ERDGUsage&  operator|=(ERDGUsage& lhs, ERDGUsage rhs)
    {
        lhs =   ERDGUsage(uint32(lhs) | uint32(rhs));
        return  lhs;
    }
    /// <summary>
    /// 判断用途标记中是否包含指定位
    /// </summary>
    /// <param name="usage">被检查的用途标记</param>
    /// <param name="bit">要检查的位</param>
    /// <returns>包含该位时返回 true</returns>
    inline  bool    rdgUsageHas(ERDGUsage usage, ERDGUsage bit)
    {
        return  (uint32(usage) & uint32(bit)) != 0;
    }

    /// <summary>
    /// pass 类型
    /// </summary>
    enum    ERDGPassType : uint8
    {
        RDG_PASS_GRAPHIC    =   0,      ///< 图形 pass
        RDG_PASS_COMPUTE    =   1,      ///< 计算 pass
        RDG_PASS_TRANSFER   =   2,      ///< 传输 pass
        RDG_PASS_PRESENT    =   3,      ///< 虚拟终止节点，只做布局转换，不产生 draw
    };

    /// <summary>
    /// 附件加载方式
    /// </summary>
    enum    ERDGLoadOp : uint8
    {
        RDG_LOAD_CLEAR      =   0,      ///< 清空后使用
        RDG_LOAD_LOAD       =   1,      ///< 保留原有内容
        RDG_LOAD_DONT_CARE  =   2,      ///< 不关心原有内容
    };

    /// <summary>
    /// 附件存储方式
    /// </summary>
    enum    ERDGStoreOp : uint8
    {
        RDG_STORE_STORE         =   0,      ///< 存储结果
        RDG_STORE_DONT_CARE     =   1,      ///< 不关心结果
    };

    /// <summary>
    /// 图像描述。后续 Step 1 会由它创建 GImage，因此字段与 GPU 侧保持一一对应。
    /// </summary>
    struct  FERDGImageDesc
    {
        FEFormat    _format     =   FMT_NONE;   ///< 像素格式
        uint32      _width      =   0;          ///< 宽
        uint32      _height     =   0;          ///< 高
        uint32      _depth      =   1;          ///< 深
        uint32      _mips       =   1;          ///< mip 级数
        uint32      _layers     =   1;          ///< 层数
        uint32      _samples    =   1;          ///< 采样数
    };

    /// <summary>
    /// 缓冲描述
    /// </summary>
    struct  FERDGBufferDesc
    {
        uint64      _size       =   0;      ///< 字节数
        uint32      _stride     =   0;      ///< 可选，UBO/结构化缓冲的单元素步长
    };

    /// <summary>
    /// 颜色附件描述：比基础 color() 多出 resolve 目标与清屏色，
    /// 用于在 Step 1 由 RDG 直接生成 FECmdBuffer::RenderInfo
    /// </summary>
    struct  FERDGColorAttachmentDesc
    {
        FERDGResourceId _resource;                              ///< 颜色附件资源
        FERDGResourceId _resolve;                               ///< MSAA 解析目标，无效表示不解析
        ERDGLoadOp      _load   =   RDG_LOAD_CLEAR;             ///< 加载方式
        ERDGStoreOp     _store  =   RDG_STORE_STORE;            ///< 存储方式
        float4          _clear  =   float4(0.0f,0.0f,0.0f,1.0f);///< CLEAR 时使用的清屏色
    };

    /// <summary>
    /// 深度附件描述：在基础 depth() 之上补充清屏深度/模板值
    /// </summary>
    struct  FERDGDepthAttachmentDesc
    {
        FERDGResourceId _resource;                              ///< 深度附件资源
        ERDGLoadOp      _load           =   RDG_LOAD_CLEAR;     ///< 加载方式
        ERDGStoreOp     _store          =   RDG_STORE_STORE;    ///< 存储方式
        float           _clearDepth     =   1.0f;               ///< CLEAR 时使用的深度值
        uint            _clearStencil   =   0;                  ///< CLEAR 时使用的模板值
    };

    /// <summary>
    /// 渲染设备图（Step 0：仅资源/依赖模型，不涉及 GPU 命令）。
    ///
    /// 使用方式：
    ///   graph.beginFrame(frameIndex);
    ///   auto color = graph.importImage(desc, view, "color");
    ///   auto depth = graph.createImage(desc, "depth");
    ///   auto pass  = graph.addPass("main", RDG_PASS_GRAPHIC);
    ///   graph.read(pass, cameraUBO, RDG_USAGE_UNIFORM_READ);
    ///   graph.color(pass, color);
    ///   graph.depth(pass, depth);
    ///   graph.compile();
    /// </summary>
    class   FE_API  FERenderingDeviceGraph
    {
    protected:
        struct  AccessRecord
        {
            uint32              _resource       =   FERDGResourceId::INVALID_INDEX;    ///< 资源表下标
            ERDGAccess          _access         =   RDG_ACCESS_READ;        ///< 访问意图
            ERDGUsage           _usage          =   RDG_USAGE_NONE;         ///< 用途位标记
            RDGResourceVersion  _readVersion    =   0;                      ///< 读取的版本（WRITE 时无意义）
            RDGResourceVersion  _writeVersion   =   0;                      ///< 写出的版本（READ 时为 0）
            ERDGLoadOp          _loadOp         =   RDG_LOAD_DONT_CARE;     ///< 附件加载方式
            ERDGStoreOp         _storeOp        =   RDG_STORE_STORE;        ///< 附件存储方式
        };

        /// <summary>
        /// 访问记录列表
        /// </summary>
        using   Accesses    =   std::vector<AccessRecord>;

        /// <summary>
        /// 附件声明状态：与 AccessRecord 分开保存，供 execute 生成 RenderInfo。
        /// 依赖边仍由 addAccess 负责，这里只记录附件绑定所需的参数。
        /// </summary>
        struct  AttachmentState
        {
            FERDGResourceId _resource;                                      ///< 附件资源
            FERDGResourceId _resolve;                                       ///< 解析目标,无效表示不解析
            ERDGLoadOp      _load           =   RDG_LOAD_CLEAR;             ///< 加载方式
            ERDGStoreOp     _store          =   RDG_STORE_STORE;            ///< 存储方式
            float4          _clear          =   float4(0.0f,0.0f,0.0f,1.0f);///< 清屏色
            bool            _isDepth        =   false;                      ///< 是否为深度附件
            float           _clearDepth     =   1.0f;                       ///< 清屏深度
            uint            _clearStencil   =   0;                          ///< 清屏模板值
        };

        /// <summary>
        /// 附件状态列表
        /// </summary>
        using   Attachments =   std::vector<AttachmentState>;

        /// <summary>
        /// 单个 pass 的声明项
        /// </summary>
        struct  PassEntry
        {
            String              _name;                                  ///< pass 名称
            ERDGPassType        _type           =   RDG_PASS_GRAPHIC;   ///< pass 类型
            bool                _implicit       =   false;              ///< 是否为隐式 pass
            bool                _alive          =   false;              ///< 槽位是否存活
            uint32              _generation     =   0;                  ///< 槽位代数
            Accesses            _accesses;                              ///< 资源访问记录
            Attachments         _attachments;                           ///< 附件声明
            RectU32             _rect;                                  ///< 渲染矩形
            bool                _hasRect        =   false;              ///< 是否显式设置过矩形

            /// <summary>
            /// 编译期由附件声明解析出的执行契约;执行阶段直接使用,不再重算
            /// </summary>
            FECmdBuffer::RenderInfo _renderInfo;
            FERenderTargetKey       _targetKey;                         ///< 由 RenderInfo 派生的目标键
            bool                    _renderInfoBuilt =   false;         ///< 是否已构造执行契约
        };

        /// <summary>
        /// pass 声明列表
        /// </summary>
        using   Passes      =   std::vector<PassEntry>;

        /// <summary>
        /// 单个资源的声明项
        /// </summary>
        struct  ResourceEntry
        {
            String              _name;                              ///< 资源名称
            ERDGResourceKind    _kind           =   RDG_RK_NONE;    ///< 资源类别
            ERDGResourceLifetime _lifetime      =   RDG_RL_IMPORTED;///< 生命周期类型
            bool                _alive          =   false;          ///< 槽位是否存活
            uint32              _generation     =   0;              ///< 槽位代数

            RDGResourceVersion  _version        =   0;              ///< 当前版本号
            uint32              _producerPass   =   FERDGResourceId::INVALID_INDEX; ///< 生产该版本的 pass
            uints               _readers;                           ///< 当前版本之后读过该资源的 pass

            FERDGImageDesc      _imageDesc;                         ///< 图像描述
            FERDGBufferDesc     _bufferDesc;                        ///< 缓冲描述
            GImgView            _view;                              ///< 关联图像视图
            GPUBuffer           _buffer;                            ///< 关联 GPU 缓冲

            uint32              _firstPass      =   ~0u;            ///< 首次使用下标
            uint32              _lastPass       =   ~0u;            ///< 最后使用下标
        };

        /// <summary>
        /// 资源声明列表
        /// </summary>
        using   Resources   =   std::vector<ResourceEntry>;

        /// <summary>
        /// 依赖边
        /// </summary>
        struct  Edge
        {
            uint32  _from   =   0;      ///< 生产者 pass 下标
            uint32  _to     =   0;      ///< 消费者 pass 下标
        };

        /// <summary>
        /// 依赖边列表
        /// </summary>
        using   Edges       =   std::vector<Edge>;
        /// <summary>
        /// 依赖边集合(去重用)
        /// </summary>
        using   EdgeSet     =   std::unordered_set<uint64>;
    public:
        /// <summary>
        /// 构造渲染图，并以帧序号 0 初始化第一帧的声明状态
        /// </summary>
        FERenderingDeviceGraph();
        /// <summary>
        /// 析构渲染图；Step 0 不持有 GPU 资源所有权，仅释放内部声明数据
        /// </summary>
        ~FERenderingDeviceGraph();

        /// <summary>
        /// 禁止拷贝：句柄代数与资源表绑定在单个图实例上，拷贝会破坏句柄有效性语义
        /// </summary>
        FERenderingDeviceGraph(const FERenderingDeviceGraph&) = delete;
        /// <summary>
        /// 禁止赋值：原因同拷贝构造
        /// </summary>
        FERenderingDeviceGraph& operator=(const FERenderingDeviceGraph&) = delete;
    public:
        /// <summary>
        /// 开始新一帧：清空上一帧的全部声明，递增代数并使所有旧句柄失效
        /// </summary>
        /// <param name="frameIndex">帧序号，仅用于调试输出与外部关联</param>
        void    beginFrame(uint64 frameIndex = 0);
        /// <summary>
        /// 获取当前帧序号
        /// </summary>
        /// <returns>最近一次 beginFrame 传入的值</returns>
        uint64  frameIndex()    const   { return  _frameIndex; }

        // ===== 资源声明 =====
        /// <summary>
        /// 导入外部已创建的图像（swapchain、材质贴图等），图不负责其生命周期
        /// </summary>
        /// <param name="desc">格式/尺寸/采样数等描述，应与 view 背后的 GImage 一致</param>
        /// <param name="view">访问入口，后续 pass 通过它解析具体图像；Step 0 允许为空</param>
        /// <param name="name">调试名称，dump 与错误信息中显示</param>
        /// <returns>资源句柄；描述非法时返回无效句柄并记录错误</returns>
        FERDGResourceId     importImage(const FERDGImageDesc& desc, GImgView view, const char* name);
        /// <summary>
        /// 导入外部已创建的缓冲（UBO/SSBO/VBO 等），图不负责其生命周期
        /// </summary>
        /// <param name="desc">缓冲大小与可选步长</param>
        /// <param name="buffer">实际 GPU 缓冲对象；Step 0 允许为空</param>
        /// <param name="name">调试名称</param>
        /// <returns>资源句柄；描述非法时返回无效句柄并记录错误</returns>
        FERDGResourceId     importBuffer(const FERDGBufferDesc& desc, GPUBuffer buffer, const char* name);
        /// <summary>
        /// 声明帧内临时图像，创建与销毁由图统一负责
        /// </summary>
        /// <param name="desc">图像描述（格式、尺寸、mip、层数、采样数）</param>
        /// <param name="name">调试名称</param>
        /// <returns>资源句柄；描述非法时返回无效句柄并记录错误</returns>
        FERDGResourceId     createImage(const FERDGImageDesc& desc, const char* name);
        /// <summary>
        /// 声明帧内临时缓冲，创建与销毁由图统一负责
        /// </summary>
        /// <param name="desc">缓冲大小与可选步长</param>
        /// <param name="name">调试名称</param>
        /// <returns>资源句柄；描述非法时返回无效句柄并记录错误</returns>
        FERDGResourceId     createBuffer(const FERDGBufferDesc& desc, const char* name);

        // ===== pass 声明 =====
        /// <summary>
        /// 新增一个 pass 声明节点；声明顺序用于没有显式依赖时的稳定排序
        /// </summary>
        /// <param name="name">pass 名称，dump 与错误信息中使用；为空时自动生成</param>
        /// <param name="type">pass 类型，决定执行阶段与后续屏障推导</param>
        /// <returns>pass 句柄，供 read/write/color/depth 等接口引用</returns>
        FERDGPassId         addPass(const char* name, ERDGPassType type);

        /// <summary>
        /// 声明 pass 读取资源，绑定到调用时刻该资源的最新版本，并与生产该版本的 pass 建立依赖
        /// </summary>
        /// <param name="pass">目标 pass 句柄</param>
        /// <param name="resource">被读取的资源句柄</param>
        /// <param name="usage">读取用途，必须为只读用途且与资源类型匹配</param>
        /// <returns>声明成功返回 true；句柄失效或用途非法时记录错误并返回 false</returns>
        bool                read(FERDGPassId pass, FERDGResourceId resource, ERDGUsage usage);
        /// <summary>
        /// 声明 pass 写入资源并产生新版本，同时建立 WAW/WAR 依赖以保证访问顺序
        /// </summary>
        /// <param name="pass">目标 pass 句柄</param>
        /// <param name="resource">被写入的资源句柄</param>
        /// <param name="usage">写入用途，必须包含至少一个写标志且与资源类型匹配</param>
        /// <returns>声明成功返回 true；句柄失效或用途非法时记录错误并返回 false</returns>
        bool                write(FERDGPassId pass, FERDGResourceId resource, ERDGUsage usage);
        /// <summary>
        /// 声明 pass 既读又写资源：读侧绑定旧版本，写侧生成新版本，并建立 RAW/WAW/WAR 依赖
        /// </summary>
        /// <param name="pass">目标 pass 句柄</param>
        /// <param name="resource">读写的资源句柄</param>
        /// <param name="usage">组合用途，必须同时包含读标志与写标志</param>
        /// <returns>声明成功返回 true；句柄失效或用途非法时记录错误并返回 false</returns>
        bool                readWrite(FERDGPassId pass, FERDGResourceId resource, ERDGUsage usage);
        /// <summary>
        /// 声明 pass 的 color 附件写入，等价于带 COLOR_ATTACHMENT 用途的 write
        /// </summary>
        /// <param name="pass">目标 pass 句柄</param>
        /// <param name="resource">color 附件资源，必须是图像</param>
        /// <param name="load">附件加载方式：CLEAR / LOAD / DONT_CARE</param>
        /// <param name="store">附件存储方式：STORE / DONT_CARE</param>
        /// <returns>声明成功返回 true；资源类型或句柄非法时返回 false</returns>
        bool                color(FERDGPassId     pass
                                , FERDGResourceId resource
                                , ERDGLoadOp      load = RDG_LOAD_CLEAR
                                , ERDGStoreOp     store = RDG_STORE_STORE);
        /// <summary>
        /// 声明 pass 的 depth 附件写入，等价于带 DEPTH_ATTACHMENT 用途的 write
        /// </summary>
        /// <param name="pass">目标 pass 句柄</param>
        /// <param name="resource">depth 附件资源，必须是图像</param>
        /// <param name="load">附件加载方式：CLEAR / LOAD / DONT_CARE</param>
        /// <param name="store">附件存储方式：STORE / DONT_CARE</param>
        /// <returns>声明成功返回 true；资源类型或句柄非法时返回 false</returns>
        bool                depth(FERDGPassId     pass
                                , FERDGResourceId resource
                                , ERDGLoadOp      load = RDG_LOAD_CLEAR
                                , ERDGStoreOp     store = RDG_STORE_STORE);
        /// <summary>
        /// 声明 color 附件（带 resolve 与清屏色），并记录为 execute 生成 RenderInfo 的依据
        /// </summary>
        /// <param name="pass">目标 pass 句柄</param>
        /// <param name="desc">颜色附件描述</param>
        /// <returns>声明成功返回 true；句柄或资源非法时返回 false</returns>
        bool                color(FERDGPassId pass, const FERDGColorAttachmentDesc& desc);
        /// <summary>
        /// 声明 depth 附件（带清屏深度/模板值）
        /// </summary>
        /// <param name="pass">目标 pass 句柄</param>
        /// <param name="desc">深度附件描述</param>
        /// <returns>声明成功返回 true；句柄或资源非法时返回 false</returns>
        bool                depth(FERDGPassId pass, const FERDGDepthAttachmentDesc& desc);
        /// <summary>
        /// 设置 pass 的渲染矩形（viewport/scissor 目标区域）；未设置时由首个附件尺寸推导
        /// </summary>
        /// <param name="pass">目标 pass 句柄</param>
        /// <param name="rect">矩形区域</param>
        /// <returns>句柄有效时返回 true</returns>
        bool                setRect(FERDGPassId pass, const RectU32& rect);
        /// <summary>
        /// 把 pass 声明的附件转换为 FECmdBuffer::RenderInfo，供执行期使用或单元测试校验；
        /// 纯数据操作，不录制任何 GPU 命令
        /// </summary>
        /// <param name="pass">目标 pass 句柄</param>
        /// <param name="out">输出的渲染趟信息</param>
        /// <returns>句柄有效时返回 true</returns>
        bool                buildRenderInfo(FERDGPassId pass, FECmdBuffer::RenderInfo& out);
        /// <summary>
        /// 声明虚拟 Present 终止节点：把图像标记为 PRESENT 用途，编译期据此生成最终布局转换
        /// </summary>
        /// <param name="pass">PRESENT 类型 pass 句柄</param>
        /// <param name="resource">需要呈现的图像资源</param>
        /// <returns>声明成功返回 true；句柄或用途非法时返回 false</returns>
        bool                present(FERDGPassId pass, FERDGResourceId resource);

        /// <summary>
        /// 资源更新原语（对应 vkCmdUpdateBuffer）：内部生成隐式 TRANSFER pass，
        /// 把“图外写、图内读”变成图内可排序的版本边
        /// </summary>
        /// <param name="resource">被更新的资源句柄（缓冲或图像）</param>
        /// <param name="name">隐式 pass 名称；为空时使用 "update:资源名"</param>
        /// <returns>声明成功返回 true；资源句柄失效或用途不兼容时返回 false</returns>
        bool                update(FERDGResourceId resource, const char* name = nullptr);

        // ===== 编译 =====
        /// <summary>
        /// 编译当前声明：校验访问、构建依赖边、拓扑排序并计算资源生命周期。
        /// 可重复调用，每次会先清除上一次的编译期错误
        /// </summary>
        /// <returns>没有任何错误时返回 true</returns>
        bool                compile();
        /// <summary>
        /// 判断最近一次 compile() 是否成功
        /// </summary>
        /// <returns>编译成功且无错误时返回 true</returns>
        inline  bool        compiled()  const   { return  _compiled; }
        /// <summary>
        /// 获取声明与编译阶段累计的错误信息
        /// </summary>
        /// <returns>错误文本列表，空表示无错误</returns>
        const   Strings&    errors()    const   { return  _errors; }
        /// <summary>
        /// 生成文本形式的图描述：pass 顺序、访问版本、用途、生命周期与错误；
        /// 未编译时按声明顺序输出
        /// </summary>
        /// <returns>可直接打印的调试文本</returns>
        String              dump() const;

        /// <summary>
        /// pass 执行回调:参数为目标 pass 句柄与编译期构造好的只读执行契约。
        /// 回调内部负责录制该 pass 的 GPU 命令,不需要也不允许自行 begin/endRender
        /// </summary>
        using   PassCallback    =   std::function<void(FERDGPassId pass,const FECmdBuffer::RenderInfo& info)>;

        /// <summary>
        /// 按编译结果顺序执行各 pass，并在每个 pass 前后写入 GPU 调试标签：
        /// 标签形如 "rdg[f=帧号] pass名"，颜色按 pass 类型区分。
        /// 图形 pass 的 RenderInfo 在 compile() 阶段已构造完成,这里直接复用
        /// </summary>
        /// <param name="cmd">接收调试标签与 pass 命令的命令缓冲</param>
        /// <param name="callback">pass 回调；为空时只写标签不录制具体命令</param>
        /// <returns>未编译时记录错误并返回 false；否则返回 true</returns>
        bool                execute(FECmdBuffer& cmd,const PassCallback& callback);

        /// <summary>
        /// 获取 pass 在编译期构造好的执行契约
        /// </summary>
        /// <param name="pass">pass 句柄</param>
        /// <returns>执行契约指针;未编译、句柄失效或非图形 pass 时返回 nullptr</returns>
        const   FECmdBuffer::RenderInfo*    compiledRenderInfo(FERDGPassId pass) const;
        /// <summary>
        /// 获取 pass 的渲染目标键
        /// </summary>
        /// <param name="pass">pass 句柄</param>
        /// <param name="out">输出的目标键</param>
        /// <returns>编译期已构造时返回 true</returns>
        bool                compiledTargetKey(FERDGPassId pass,FERenderTargetKey& out) const;
        /// <summary>
        /// 解析资源句柄对应的图像视图(执行期按句柄取资源)
        /// </summary>
        /// <param name="resource">资源句柄</param>
        /// <returns>图像视图;句柄失效或非图像资源时返回 nullptr</returns>
        GImgView            imageView(FERDGResourceId resource) const;

        /// <summary>
        /// 写入 pass 的调试标签开始；供需要把外部代码夹在标签内的调用方使用
        /// </summary>
        /// <param name="cmd">接收标签的命令缓冲</param>
        /// <param name="pass">pass 句柄</param>
        /// <returns>未编译或句柄失效时返回 false</returns>
        bool                beginPassLabel(FECmdBuffer& cmd,FERDGPassId pass);
        /// <summary>
        /// 结束最近一次 beginPassLabel 写入的调试标签
        /// </summary>
        /// <param name="cmd">接收标签的命令缓冲</param>
        /// <returns>始终返回 true</returns>
        bool                endPassLabel(FECmdBuffer& cmd);
        /// <summary>
        /// 为虚拟 pass（如 Present）插入独立调试标记，不形成分组
        /// </summary>
        /// <param name="cmd">接收标记的命令缓冲</param>
        /// <param name="pass">pass 句柄</param>
        /// <returns>未编译或句柄失效时返回 false</returns>
        bool                insertPassMarker(FECmdBuffer& cmd,FERDGPassId pass);

        // ===== 只读查询（调试/自测） =====
        /// <summary>
        /// 获取本帧声明的 pass 数量
        /// </summary>
        /// <returns>包含隐式 update pass 在内的总数</returns>
        uint32              passCount() const;
        /// <summary>
        /// 获取本帧声明的资源数量
        /// </summary>
        /// <returns>导入资源与临时资源的总数</returns>
        uint32              resourceCount() const;
        /// <summary>
        /// 获取 pass 名称
        /// </summary>
        /// <param name="pass">pass 句柄</param>
        /// <returns>名称；句柄失效时返回空字符串</returns>
        const   String&     passName(FERDGPassId pass) const;
        /// <summary>
        /// 获取资源名称
        /// </summary>
        /// <param name="resource">资源句柄</param>
        /// <returns>名称；句柄失效时返回空字符串</returns>
        const   String&     resourceName(FERDGResourceId resource) const;
        /// <summary>
        /// 获取资源当前最新版本号
        /// </summary>
        /// <param name="resource">资源句柄</param>
        /// <returns>版本号；句柄失效时返回 0</returns>
        RDGResourceVersion  resourceVersion(FERDGResourceId resource) const;
        /// <summary>
        /// 获取 pass 在本次编译结果中的执行下标
        /// </summary>
        /// <param name="pass">pass 句柄</param>
        /// <returns>执行下标；未编译或句柄失效时返回 ~0u</returns>
        uint32              passExecuteIndex(FERDGPassId pass) const;
        /// <summary>
        /// 获取资源在本次编译结果中的生命周期区间（执行下标）
        /// </summary>
        /// <param name="resource">资源句柄</param>
        /// <param name="first">输出首次使用下标</param>
        /// <param name="last">输出最后一次使用下标</param>
        /// <returns>资源有效且至少被使用一次时返回 true</returns>
        bool                resourceLifetime(FERDGResourceId resource, uint32& first, uint32& last) const;
    protected:
        /// <summary>
        /// 记录一条错误信息；编译期调用不计入声明错误数，便于重复编译时清理
        /// </summary>
        /// <param name="message">错误描述</param>
        /// <returns>始终返回 false，便于调用处直接 return error(...)</returns>
        bool                error(const String& message);
        /// <summary>
        /// 校验 pass 句柄：下标在范围内、槽位存活且代数一致
        /// </summary>
        /// <param name="pass">待校验的句柄</param>
        /// <returns>有效时返回 true</returns>
        bool                validatePass(FERDGPassId pass) const;
        /// <summary>
        /// 校验资源句柄：下标在范围内、槽位存活且代数一致
        /// </summary>
        /// <param name="resource">待校验的句柄</param>
        /// <returns>有效时返回 true</returns>
        bool                validateResource(FERDGResourceId resource) const;
        /// <summary>
        /// 统一的访问录入口：校验用途、绑定版本、建立 RAW/WAW/WAR 依赖并更新生产者状态
        /// </summary>
        /// <param name="pass">目标 pass 句柄</param>
        /// <param name="resource">被访问的资源句柄</param>
        /// <param name="access">读/写/读写意图</param>
        /// <param name="usage">资源用途位标记</param>
        /// <param name="load">附件加载方式，仅附件用途有效</param>
        /// <param name="store">附件存储方式，仅附件用途有效</param>
        /// <returns>声明成功返回 true；句柄失效或用途非法时记录错误并返回 false</returns>
        bool                addAccess(FERDGPassId     pass
                                    , FERDGResourceId resource
                                    , ERDGAccess      access
                                    , ERDGUsage       usage
                                    , ERDGLoadOp      load = RDG_LOAD_DONT_CARE
                                    , ERDGStoreOp     store = RDG_STORE_STORE);
        /// <summary>
        /// 添加一条 from → to 的依赖边；自环与重复边会被忽略
        /// </summary>
        /// <param name="from">生产者 pass 下标</param>
        /// <param name="to">消费者 pass 下标</param>
        void                addEdge(uint32 from, uint32 to);
        /// <summary>
        /// 把 pass 记入资源当前版本的读者列表（去重），供后续写入建立 WAR 边
        /// </summary>
        /// <param name="entry">目标资源项</param>
        /// <param name="pass">读者 pass 下标</param>
        void                addReader(ResourceEntry& entry, uint32 pass);
        /// <summary>
        /// 把资源项写入资源表，填充代数与存活标记并返回新句柄
        /// </summary>
        /// <param name="entry">待登记的资源项</param>
        /// <returns>新资源句柄</returns>
        FERDGResourceId     addResource(const ResourceEntry& entry);
        /// <summary>
        /// 把用途位标记转换为可读字符串（多标志以 | 连接）
        /// </summary>
        /// <param name="usage">用途位标记</param>
        /// <returns>dump 使用的文本</returns>
        String              usageToString(ERDGUsage usage) const;
        /// <summary>
        /// 把附件加载方式转换为可读字符串
        /// </summary>
        /// <param name="op">加载方式</param>
        /// <returns>dump 使用的文本</returns>
        String              loadOpToString(ERDGLoadOp op) const;
        /// <summary>
        /// 把附件存储方式转换为可读字符串
        /// </summary>
        /// <param name="op">存储方式</param>
        /// <returns>dump 使用的文本</returns>
        String              storeOpToString(ERDGStoreOp op) const;
        /// <summary>
        /// 生成 "rdg[f=帧号] pass名" 形式的调试标签文本
        /// </summary>
        /// <param name="pass">目标 pass 项</param>
        /// <returns>用于 GPU 调试标签的文本</returns>
        String              passDebugLabel(const PassEntry& pass) const;
    protected:
        uint64      _frameIndex     =   0;      ///< 当前帧序号
        uint32      _generation     =   0;      ///< 当前槽位代数

        Passes      _passes;                    ///< pass 声明列表
        Resources   _resources;                 ///< 资源声明列表
        Edges       _edges;                     ///< 依赖边列表
        EdgeSet     _edgeSet;                   ///< 依赖边去重集合
        uints       _order;                     ///< 编译后的 pass 执行顺序
        uints       _orderIndex;                ///< pass 下标到执行下标的反查表
        Strings     _errors;                    ///< 错误信息列表
        size_t      _declErrorCount  =   0;     ///< 声明阶段错误数量
        bool        _compiling       =   false; ///< 是否正在编译
        bool        _compiled        =   false; ///< 最近一次编译是否成功
    };
}
