#pragma     once
#include    "../FEDefine.h"
#include    "../FEFlags.hpp"
#include    "../FEStringHelper.hpp"
#include    "../FEFormat.hpp"


namespace   FE
{
    /// <summary>
    /// GPU 缓冲类别
    /// </summary>
    enum  GBType
    {
        GPUBufferType_Vertex    ,   ///< 顶点缓冲
        GPUBufferType_Index     ,   ///< 索引缓冲
        GPUBufferType_Uniform   ,   ///< 统一缓冲
    };

    /// <summary>
    /// 管线类型
    /// </summary>
    enum    PLType
    {
        PL_GRAPIC       ,   ///< 图形管线
        PL_COMPUTE      ,   ///< 计算管线
        PL_RAY_TRACING  ,   ///< 光线追踪管线
    };

    /// <summary>
    /// 管线输出位:描述本趟有哪些输出。材质据此选择管线变体,
    /// 工厂不需要知道"无颜色附件"具体代表哪种效果。
    /// 定义放在底层枚举头中,便于执行契约 RenderInfo 与消息层共同引用
    /// </summary>
    namespace   FEPipelineOutput
    {
        constexpr   uint    FE_PO_COLOR         =   1u << 0;    ///< 颜色附件
        constexpr   uint    FE_PO_DEPTH         =   1u << 1;    ///< 深度附件
        constexpr   uint    FE_PO_OIT_STORAGE   =   1u << 2;    ///< OIT 透明层 SSBO
    }

    /// <summary>
    /// 深度比较操作(数值与 Vulkan 枚举顺序一致)
    /// </summary>
    enum    FEDepthCompare
    {
        FEDC_INHERIT            =   -1,     ///< 沿用母版
        FEDC_NEVER              =   0,
        FEDC_LESS               =   1,
        FEDC_EQUAL              =   2,
        FEDC_LESS_EQUAL         =   3,
        FEDC_GREATER            =   4,
        FEDC_NOT_EQUAL          =   5,
        FEDC_GREATER_EQUAL      =   6,
        FEDC_ALWAYS             =   7,
    };

    /// <summary>
    /// 模板操作(数值与 Vulkan 枚举顺序一致)
    /// </summary>
    enum    FEStencilOp
    {
        FESO_KEEP               =   0,
        FESO_ZERO               =   1,
        FESO_REPLACE            =   2,
        FESO_INCREMENT_CLAMP    =   3,
        FESO_DECREMENT_CLAMP    =   4,
        FESO_INVERT             =   5,
        FESO_INCREMENT_WRAP     =   6,
        FESO_DECREMENT_WRAP     =   7,
    };

    /// <summary>
    /// 模板测试状态
    /// 成员按对齐大小从大到小排列,枚举/开关使用最小可表达类型,
    /// 结构体由 24 字节压缩到 12 字节
    /// </summary>
    struct  FEStencilState
    {
        /// <summary>
        /// 模板参考值(Vulkan/WebGPU 均为 32 位无符号)
        /// </summary>
        uint32      _reference  =   0;
        /// <summary>
        /// 模板比较函数(FEDepthCompare,取值 0~7)
        /// </summary>
        uint8       _compare    =   FEDC_ALWAYS;
        /// <summary>
        /// 模板测试失败时的操作(FEStencilOp,取值 0~7)
        /// </summary>
        uint8       _failOp     =   FESO_KEEP;
        /// <summary>
        /// 模板测试通过但深度测试失败时的操作(FEStencilOp,取值 0~7)
        /// </summary>
        uint8       _depthFailOp=   FESO_KEEP;
        /// <summary>
        /// 模板测试与深度测试均通过时的操作(FEStencilOp,取值 0~7)
        /// </summary>
        uint8       _passOp     =   FESO_KEEP;
        uint8       _readMask   =   0xFF;
        uint8       _writeMask  =   0xFF;
        bool        _enable     =   false;
        /// <summary>
        /// 逐字段比较,不比较结构体填充字节
        /// </summary>
        /// <param name="rhs">比较对象</param>
        /// <returns>全部字段一致时返回 true</returns>
        bool    operator==(const FEStencilState& rhs) const
        {
            return  _reference  ==  rhs._reference
                &&  _compare    ==  rhs._compare
                &&  _failOp     ==  rhs._failOp
                &&  _depthFailOp==  rhs._depthFailOp
                &&  _passOp     ==  rhs._passOp
                &&  _readMask   ==  rhs._readMask
                &&  _writeMask  ==  rhs._writeMask
                &&  _enable     ==  rhs._enable;
        }
        /// <summary>
        /// 逐字段字典序比较,用作管线变体缓存键
        /// </summary>
        /// <param name="rhs">比较对象</param>
        /// <returns>本对象严格小于 rhs 时返回 true</returns>
        bool    operator<(const FEStencilState& rhs) const
        {
            if (_reference  !=  rhs._reference)     return  _reference  <   rhs._reference;
            if (_compare    !=  rhs._compare)       return  _compare    <   rhs._compare;
            if (_failOp     !=  rhs._failOp)        return  _failOp     <   rhs._failOp;
            if (_depthFailOp!=  rhs._depthFailOp)   return  _depthFailOp<   rhs._depthFailOp;
            if (_passOp     !=  rhs._passOp)        return  _passOp     <   rhs._passOp;
            if (_readMask   !=  rhs._readMask)      return  _readMask   <   rhs._readMask;
            if (_writeMask  !=  rhs._writeMask)     return  _writeMask  <   rhs._writeMask;
            return  _enable <   rhs._enable;
        }
        /// <summary>
        /// 逐字段比较的取反
        /// </summary>
        bool    operator!=(const FEStencilState& rhs) const
        {
            return  !(*this == rhs);
        }
    };

    /// <summary>
    /// 填充模式(数值与 Vulkan 枚举顺序一致)
    /// </summary>
    enum    FEFillMode
    {
        FEFM_FILL               =   0,      ///< 实体填充
        FEFM_LINE               =   1,      ///< 线框
        FEFM_POINT              =   2,      ///< 点
    };

    /// <summary>
    /// 正面朝向(数值与 Vulkan 枚举顺序一致)
    /// </summary>
    enum    FEFrontFace
    {
        FEFF_COUNTER_CLOCKWISE  =   0,      ///< 逆时针为正面
        FEFF_CLOCKWISE          =   1,      ///< 顺时针为正面
    };

    /// <summary>
    /// 混合因子(数值与 Vulkan 枚举顺序一致)
    /// </summary>
    enum    FEBlendFactor
    {
        FEBF_ZERO                       =   0,
        FEBF_ONE                        =   1,
        FEBF_SRC_COLOR                  =   2,
        FEBF_ONE_MINUS_SRC_COLOR        =   3,
        FEBF_DST_COLOR                  =   4,
        FEBF_ONE_MINUS_DST_COLOR        =   5,
        FEBF_SRC_ALPHA                  =   6,
        FEBF_ONE_MINUS_SRC_ALPHA        =   7,
        FEBF_DST_ALPHA                  =   8,
        FEBF_ONE_MINUS_DST_ALPHA        =   9,
        FEBF_CONSTANT_COLOR             =   10,
        FEBF_ONE_MINUS_CONSTANT_COLOR   =   11,
        FEBF_CONSTANT_ALPHA             =   12,
        FEBF_ONE_MINUS_CONSTANT_ALPHA   =   13,
        FEBF_SRC_ALPHA_SATURATE         =   14,
    };

    /// <summary>
    /// 混合运算(数值与 Vulkan 枚举顺序一致)
    /// </summary>
    enum    FEBlendOp
    {
        FEBO_ADD                        =   0,
        FEBO_SUBTRACT                   =   1,
        FEBO_REVERSE_SUBTRACT           =   2,
        FEBO_MIN                        =   3,
        FEBO_MAX                        =   4,
    };

    /// <summary>
    /// 索引数据类型(仅渲染输出使用:8 位索引在存储层,上传 GPU 前统一展开为 16 位)
    /// </summary>
    enum    FEIndexType
    {
        INDEX_UINT16    =   0,      ///< 16 位无符号索引
        INDEX_UINT32    =   1,      ///< 32 位无符号索引
    };

    /// <summary>
    /// 内存使用类型
    /// </summary>
    enum    MemoryUsage :uint32_t
    {
        DEVICE_DEFAULT_BIT      =   0x00000000,     ///< 由设备默认决定
        /// <summary>
        /// GPU端内存
        /// </summary>
        DEVICE_LOCAL_BIT        =   0x00000001,
        /// <summary>
        /// CPU端内存
        /// </summary>
        HOST_VISIBLE_BIT        =   0x00000002,
        /// <summary>
        /// CPU/GPU都可见
        /// </summary>
        HOST_COHERENT_BIT       =   0x00000004,
        /// <summary>
        /// HOST_CACHED
        /// </summary>
        HOST_CACHED_BIT         =   0x00000008,
        /// <summary>
        /// GPU 懒加载
        /// </summary>
        LAZILY_ALLOCATED_BIT    =   0x00000010,
    } ;
    /// <summary>
    /// 内存使用类型位标志集合
    /// </summary>
    using   MemoryUsages        =  FEFlags<MemoryUsage,uint>;


    /// <summary>
    /// 缓冲用途位标志
    /// </summary>
    enum    BufferUsage :uint32_t
    {
        TRANSFER_SRC_BIT                                =   0x00000001,     ///< 可作为拷贝源
        TRANSFER_DST_BIT                                =   0x00000002,     ///< 可作为拷贝目标
        UNIFORM_TEXEL_BUFFER_BIT                        =   0x00000004,     ///< 统一纹素缓冲
        STORAGE_TEXEL_BUFFER_BIT                        =   0x00000008,     ///< 存储纹素缓冲
        UNIFORM_BUFFER_BIT                              =   0x00000010,     ///< 统一缓冲
        STORAGE_BUFFER_BIT                              =   0x00000020,     ///< 存储缓冲
        INDEX_BUFFER_BIT                                =   0x00000040,     ///< 索引缓冲
        VERTEX_BUFFER_BIT                               =   0x00000080,     ///< 顶点缓冲
        INDIRECT_BUFFER_BIT                             =   0x00000100,     ///< 间接绘制缓冲
        SHADER_DEVICE_ADDRESS_BIT                       =   0x00020000,     ///< 可获取设备地址
        VIDEO_DECODE_SRC_BIT                            =   0x00002000,     ///< 视频解码源
        VIDEO_DECODE_DST_BIT                            =   0x00004000,     ///< 视频解码目标
        TRANSFORM_FEEDBACK_BUFFER_BIT                   =   0x00000800,     ///< 变换反馈缓冲
        TRANSFORM_FEEDBACK_COUNTER_BUFFER_BIT           =   0x00001000,     ///< 变换反馈计数缓冲
        CONDITIONAL_RENDERING_BIT                       =   0x00000200,     ///< 条件渲染缓冲
        ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY    =   0x00080000,     ///< 加速结构构建输入(只读)
        ACCELERATION_STRUCTURE_STORAGE_BIT              =   0x00100000,     ///< 加速结构存储
        SHADER_BINDING_TABLE_BIT                        =   0x00000400,     ///< 着色器绑定表
        VIDEO_ENCODE_DST_BIT                            =   0x00008000,     ///< 视频编码目标
        VIDEO_ENCODE_SRC_BIT                            =   0x00010000,     ///< 视频编码源
        SAMPLER_DESCRIPTOR_BUFFER_BIT                   =   0x00200000,     ///< 采样器描述符缓冲
        RESOURCE_DESCRIPTOR_BUFFER_BIT                  =   0x00400000,     ///< 资源描述符缓冲
        PUSH_DESCRIPTORS_DESCRIPTOR_BUFFER_BIT          =   0x04000000,     ///< 推送描述符缓冲
        MICROMAP_BUILD_INPUT_READ_ONLY_BIT              =   0x00800000,     ///< 微图构建输入(只读)
        MICROMAP_STORAGE_BIT                            =   0x01000000,     ///< 微图存储
    };

    /// <summary>
    /// 缓冲用途位标志集合
    /// </summary>
    using   BufferUsages        =  FEFlags<BufferUsage,uint>;


    /// <summary>
    /// 纹理过滤模式
    /// </summary>
    enum    FEFilter : uint8_t
    {
        FILTER_NEAREST  =   0,      ///< 最近点采样
        FILTER_LINEAR   =   1,      ///< 线性插值采样
    };
    /// <summary>
    /// 纹理寻址模式
    /// </summary>
    enum    FEAddressMode : uint8_t
    {
        ADDRESS_REPEAT              =   0,      ///< 平铺重复
        ADDRESS_MIRRORED_REPEAT     =   1,      ///< 镜像重复
        ADDRESS_CLAMP_TO_EDGE       =   2,      ///< 边缘钳制
        ADDRESS_CLAMP_TO_BORDER     =   3,      ///< 边界钳制
    };

    /// <summary>
    /// 描述符类型
    /// </summary>
    enum    FEDescType :uint16_t
    {
        DT_SAMPLER                          =   0,      ///< 采样器
        DT_COMBINED_IMAGE_SAMPLER           =   1,      ///< 图像采样器组合
        DT_SAMPLED_IMAGE                    =   2,      ///< 采样图像
        DT_STORAGE_IMAGE                    =   3,      ///< 存储图像
        DT_UNIFORM_TEXEL_BUFFER             =   4,      ///< 统一纹素缓冲
        DT_STORAGE_TEXEL_BUFFER             =   5,      ///< 存储纹素缓冲
        DT_UNIFORM_BUFFER                   =   6,      ///< 统一缓冲
        DT_STORAGE_BUFFER                   =   7,      ///< 存储缓冲
        DT_UNIFORM_BUFFER_DYNAMIC           =   8,      ///< 动态统一缓冲
        DT_STORAGE_BUFFER_DYNAMIC           =   9,      ///< 动态存储缓冲
        DT_INPUT_ATTACHMENT                 =   10,     ///< 输入附件
        /// read-only storage buffer (WebGPU var<storage,read>),
        /// Vulkan maps this to VK_DESCRIPTOR_TYPE_STORAGE_BUFFER same as DT_STORAGE_BUFFER
        DT_STORAGE_BUFFER_READ              =   11,     ///< 只读存储缓冲
    };
    /// <summary>
    /// 着色器阶段位标志
    /// </summary>
    enum    FEShaderType :uint32
    {
        ST_VERTEX_BIT                   =   (1<<0),     ///< 顶点着色器
        ST_TESSELLATION_CONTROL_BIT     =   ((ST_VERTEX_BIT                  )<<1),     ///< 细分控制着色器
        ST_TESSELLATION_EVALUATION_BIT  =   ((ST_TESSELLATION_CONTROL_BIT    )<<1),     ///< 细分评估着色器
        ST_GEOMETRY_BIT                 =   ((ST_TESSELLATION_EVALUATION_BIT )<<1),     ///< 几何着色器
        ST_FRAGMENT_BIT                 =   ((ST_GEOMETRY_BIT                )<<1),     ///< 像素/片元着色器
        ST_COMPUTE_BIT                  =   ((ST_FRAGMENT_BIT                )<<1),     ///< 计算着色器
        ST_RAYGEN_BIT                   =   ((ST_COMPUTE_BIT                 )<<1),     ///< 光线生成着色器
        ST_ANY_HIT_BIT                  =   ((ST_RAYGEN_BIT                  )<<1),     ///< 任意命中着色器
        ST_CLOSEST_HIT_BIT              =   ((ST_ANY_HIT_BIT                 )<<1),     ///< 最近命中着色器
        ST_MISS_BIT                     =   ((ST_CLOSEST_HIT_BIT             )<<1),     ///< 未命中着色器
        ST_INTERSECTION_BIT             =   ((ST_MISS_BIT                    )<<1),     ///< 求交着色器
        ST_CALLABLE_BIT                 =   ((ST_INTERSECTION_BIT            )<<1),     ///< 可调用着色器
        ST_TASK_BIT                     =   ((ST_CALLABLE_BIT                )<<1),     ///< 任务着色器
        ST_MESH_BIT                     =   ((ST_TASK_BIT                    )<<1),     ///< 网格着色器
    };

    /// <summary>
    /// 着色器阶段位标志集合
    /// </summary>
    using   ShaderTypes                 =   FEFlags<FEShaderType,uint>;

    /// <summary>
    /// 输入槽信息
    /// </summary>
    enum    FEInputSlot :uint32
    {
        IS_VERTEX_POS               =   1,                                      ///< 顶点位置
        IS_VERTEX_NOR               =   (IS_VERTEX_POS          ) << 1,         ///< 顶点法线
        IS_VERTEX_COLOR0            =   (IS_VERTEX_NOR          ) << 1,         ///< 顶点颜色 0
        IS_VERTEX_COLOR1            =   (IS_VERTEX_COLOR0       ) << 1,         ///< 顶点颜色 1
        IS_VERTEX_LOD               =   (IS_VERTEX_COLOR1       ) << 1,         ///< 顶点 LOD 参数
        IS_VERTEX_TEXCOORD0         =   (IS_VERTEX_LOD          ) << 1,         ///< 顶点纹理坐标 0
        IS_VERTEX_TEXCOORD1         =   (IS_VERTEX_TEXCOORD0    ) << 1,         ///< 顶点纹理坐标 1
        IS_VERTEX_TEXCOORD2         =   (IS_VERTEX_TEXCOORD1    ) << 1,         ///< 顶点纹理坐标 2
        IS_VERTEX_TEXCOORD3         =   (IS_VERTEX_TEXCOORD2    ) << 1,         ///< 顶点纹理坐标 3
        IS_VERTEX_TANGENT           =   (IS_VERTEX_TEXCOORD3    ) << 1,         ///< 顶点切线
        IS_VERTEX_BONE_INDEX        =   (IS_VERTEX_TANGENT      ) << 1,         ///< 骨骼索引
        IS_VERTEX_BONE_WEIGHT       =   (IS_VERTEX_BONE_INDEX   ) << 1,         ///< 骨骼权重
        IS_VERTEX_TARGET0           =   (IS_VERTEX_BONE_WEIGHT  ) << 1,         ///< 顶点变形目标 0
        IS_VERTEX_TARGET1           =   (IS_VERTEX_TARGET0      ) << 1,         ///< 顶点变形目标 1
        IS_VERTEX_TARGET2           =   (IS_VERTEX_TARGET1      ) << 1,         ///< 顶点变形目标 2
        IS_VERTEX_TARGET3           =   (IS_VERTEX_TARGET2      ) << 1,         ///< 顶点变形目标 3
        IS_INSTANCE_TRANSLATE       =   (IS_VERTEX_TARGET3      ) << 1,         ///< 实例平移
        IS_INSTANCE_ITRANSLATE      =   (IS_INSTANCE_TRANSLATE  ) << 1,         ///< 实例逆平移
        IS_INSTANCE_SCALE           =   (IS_INSTANCE_ITRANSLATE ) << 1,         ///< 实例缩放
        IS_INSTANCE_ROTATE          =   (IS_INSTANCE_SCALE      ) << 1,         ///< 实例旋转
        IS_INSTANCE_BOUNDSPHERE     =   (IS_INSTANCE_ROTATE     ) << 1,         ///< 实例包围球
        IS_INSTANCE_INSTANCE        =   (IS_INSTANCE_BOUNDSPHERE) << 1,         ///< 实例附加数据
        IS_INSTANCE_LOD_INDEX       =   (IS_INSTANCE_INSTANCE   ) << 1,         ///< 实例 LOD 索引
        IS_INSTANCE_FLAG            =   (IS_INSTANCE_LOD_INDEX  ) << 1,         ///< 实例标志
        IS_INSTANCE_MAT_C0          =   (IS_INSTANCE_FLAG       ) << 1,         ///< 实例矩阵列 0
        IS_INSTANCE_MAT_C1          =   (IS_INSTANCE_MAT_C0     ) << 1,         ///< 实例矩阵列 1
        IS_INSTANCE_MAT_C2          =   (IS_INSTANCE_MAT_C1     ) << 1,         ///< 实例矩阵列 2
        IS_INSTANCE_MAT_C3          =   (IS_INSTANCE_MAT_C2     ) << 1,         ///< 实例矩阵列 3
        IS_INSTANCE_COLOR           =   (IS_INSTANCE_MAT_C3     ) << 1,         ///< 实例颜色
        IS_INSTANCE_MATERIAL        =   (IS_INSTANCE_COLOR      ) << 1,         ///< 实例材质索引
    };

    /// <summary>
    /// 输入槽位标志集合
    /// </summary>
    using   InputSlotBits   =    FEFlags<FEInputSlot,uint32>;

    /// <summary>
    /// 动态渲染状态
    /// </summary>
    enum    DynamicState:uint16
    {
        VIEWPORT                               ,   ///< 视口
        SCISSOR                                ,   ///< 裁剪矩形
        LINE_WIDTH                             ,   ///< 线宽
        DEPTH_BIAS                             ,   ///< 深度偏移
        BLEND_CONSTANTS                        ,   ///< 混合常量
        DEPTH_BOUNDS                           ,   ///< 深度边界
        STENCIL_COMPARE_MASK                   ,   ///< 模板比较掩码
        STENCIL_WRITE_MASK                     ,   ///< 模板写掩码
        STENCIL_REFERENCE                      ,   ///< 模板参考值
        CULL_MODE                              ,   ///< 面剔除模式
        FRONT_FACE                             ,   ///< 正面朝向
        PRIMITIVE_TOPOLOGY                     ,   ///< 图元拓扑
        VIEWPORT_WITH_COUNT                    ,   ///< 带数量的视口
        SCISSOR_WITH_COUNT                     ,   ///< 带数量的裁剪矩形
        VERTEX_INPUT_BINDING_STRIDE            ,   ///< 顶点输入绑定步长
        DEPTH_TEST_ENABLE                      ,   ///< 深度测试开关
        DEPTH_WRITE_ENABLE                     ,   ///< 深度写开关
        DEPTH_COMPARE_OP                       ,   ///< 深度比较操作
        DEPTH_BOUNDS_TEST_ENABLE               ,   ///< 深度边界测试开关
        STENCIL_TEST_ENABLE                    ,   ///< 模板测试开关
        STENCIL_OP                             ,   ///< 模板操作
        RASTERIZER_DISCARD_ENABLE              ,   ///< 光栅化丢弃开关
        DEPTH_BIAS_ENABLE                      ,   ///< 深度偏移开关
        PRIMITIVE_RESTART_ENABLE               ,   ///< 图元重启开关
        VIEWPORT_W_SCALING                     ,   ///< 视口 W 缩放
        DISCARD_RECTANGLE                      ,   ///< 丢弃矩形
        DISCARD_RECTANGLE_ENABLE               ,   ///< 丢弃矩形开关
        DISCARD_RECTANGLE_MODE                 ,   ///< 丢弃矩形模式
        SAMPLE_LOCATIONS                       ,   ///< 采样位置
        RAY_TRACING_PIPELINE_STACK_SIZE        ,   ///< 光追管线栈大小
        VIEWPORT_SHADING_RATE_PALETTE          ,   ///< 视口着色率调色板
        VIEWPORT_COARSE_SAMPLE_ORDER           ,   ///< 视口粗采样顺序
        EXCLUSIVE_SCISSOR_ENABLE               ,   ///< 独立裁剪开关
        EXCLUSIVE_SCISSOR                      ,   ///< 独立裁剪矩形
        FRAGMENT_SHADING_RATE                  ,   ///< 片元着色率
        LINE_STIPPLE                           ,   ///< 线型虚线
        VERTEX_INPUT                           ,   ///< 顶点输入
        PATCH_CONTROL_POINTS                   ,   ///< 面片控制点数量
        LOGIC_OP                               ,   ///< 逻辑操作
        COLOR_WRITE_ENABLE                     ,   ///< 颜色写开关
        TESSELLATION_DOMAIN_ORIGIN             ,   ///< 细分区原点
        DEPTH_CLAMP_ENABLE                     ,   ///< 深度钳制开关
        POLYGON_MODE                           ,   ///< 多边形模式
        RASTERIZATION_SAMPLES                  ,   ///< 光栅化采样数
        SAMPLE_MASK                            ,   ///< 采样掩码
        ALPHA_TO_COVERAGE_ENABLE               ,   ///< alpha 转覆盖率开关
        ALPHA_TO_ONE_ENABLE                    ,   ///< alpha 置一开关
        LOGIC_OP_ENABLE                        ,   ///< 逻辑操作开关
        COLOR_BLEND_ENABLE                     ,   ///< 颜色混合开关
        COLOR_BLEND_EQUATION                   ,   ///< 颜色混合方程
        COLOR_WRITE_MASK                       ,   ///< 颜色写掩码
        RASTERIZATION_STREAM                   ,   ///< 光栅化流
        CONSERVATIVE_RASTERIZATION_MODE        ,   ///< 保守光栅化模式
        EXTRA_PRIMITIVE_OVERESTIMATION_SIZE    ,   ///< 图元额外高估尺寸
        DEPTH_CLIP_ENABLE                      ,   ///< 深度裁剪开关
        SAMPLE_LOCATIONS_ENABLE                ,   ///< 采样位置开关
        COLOR_BLEND_ADVANCED                   ,   ///< 高级颜色混合
        PROVOKING_VERTEX_MODE                  ,   ///< 激发顶点模式
        LINE_RASTERIZATION_MODE                ,   ///< 线光栅化模式
        LINE_STIPPLE_ENABLE                    ,   ///< 线型虚线开关
        DEPTH_CLIP_NEGATIVE_ONE_TO_ONE         ,   ///< 深度裁剪 -1..1 映射
        VIEWPORT_W_SCALING_ENABLE              ,   ///< 视口 W 缩放开关
        VIEWPORT_SWIZZLE                       ,   ///< 视口通道重排
        COVERAGE_TO_COLOR_ENABLE               ,   ///< 覆盖率转颜色开关
        COVERAGE_TO_COLOR_LOCATION             ,   ///< 覆盖率转颜色位置
        COVERAGE_MODULATION_MODE               ,   ///< 覆盖率调制模式
        COVERAGE_MODULATION_TABLE_ENABLE       ,   ///< 覆盖率调制表开关
        COVERAGE_MODULATION_TABLE              ,   ///< 覆盖率调制表
        SHADING_RATE_IMAGE_ENABLE              ,   ///< 着色率图像开关
        REPRESENTATIVE_FRAGMENT_TEST_ENABLE    ,   ///< 代表片元测试开关
        COVERAGE_REDUCTION_MODE                ,   ///< 覆盖率归约模式
        ATTACHMENT_FEEDBACK_LOOP_ENABLE        ,   ///< 附件反馈环路开关
    };

    /// <summary>
    /// 动态状态列表
    /// </summary>
    using   DynamicStates   =   std::vector<DynamicState>;

    /// <summary>
    /// 获取动态状态的字符串名称
    /// </summary>
    /// <param name="state">动态状态</param>
    /// <returns>状态名称,未知状态返回空串</returns>
    inline  auto    nameOfState(DynamicState state)
    {
        switch(state)
        {
        case VIEWPORT                               :   return  "VIEWPORT";
        case SCISSOR                                :   return  "SCISSOR";
        case LINE_WIDTH                             :   return  "LINE_WIDTH";
        case DEPTH_BIAS                             :   return  "DEPTH_BIAS";
        case BLEND_CONSTANTS                        :   return  "BLEND_CONSTANTS";
        case DEPTH_BOUNDS                           :   return  "DEPTH_BOUNDS";
        case STENCIL_COMPARE_MASK                   :   return  "STENCIL_COMPARE_MASK";
        case STENCIL_WRITE_MASK                     :   return  "STENCIL_WRITE_MASK";
        case STENCIL_REFERENCE                      :   return  "STENCIL_REFERENCE";
        case CULL_MODE                              :   return  "CULL_MODE";
        case FRONT_FACE                             :   return  "FRONT_FACE";
        case PRIMITIVE_TOPOLOGY                     :   return  "PRIMITIVE_TOPOLOGY";
        case VIEWPORT_WITH_COUNT                    :   return  "VIEWPORT_WITH_COUNT";
        case SCISSOR_WITH_COUNT                     :   return  "SCISSOR_WITH_COUNT";
        case VERTEX_INPUT_BINDING_STRIDE            :   return  "VERTEX_INPUT_BINDING_STRIDE";
        case DEPTH_TEST_ENABLE                      :   return  "DEPTH_TEST_ENABLE";
        case DEPTH_WRITE_ENABLE                     :   return  "DEPTH_WRITE_ENABLE";
        case DEPTH_COMPARE_OP                       :   return  "DEPTH_COMPARE_OP";
        case DEPTH_BOUNDS_TEST_ENABLE               :   return  "DEPTH_BOUNDS_TEST_ENABLE";
        case STENCIL_TEST_ENABLE                    :   return  "STENCIL_TEST_ENABLE";
        case STENCIL_OP                             :   return  "STENCIL_OP";
        case RASTERIZER_DISCARD_ENABLE              :   return  "RASTERIZER_DISCARD_ENABLE";
        case DEPTH_BIAS_ENABLE                      :   return  "DEPTH_BIAS_ENABLE";
        case PRIMITIVE_RESTART_ENABLE               :   return  "PRIMITIVE_RESTART_ENABLE";
        case VIEWPORT_W_SCALING                     :   return  "VIEWPORT_W_SCALING";
        case DISCARD_RECTANGLE                      :   return  "DISCARD_RECTANGLE";
        case DISCARD_RECTANGLE_ENABLE               :   return  "DISCARD_RECTANGLE_ENABLE";
        case DISCARD_RECTANGLE_MODE                 :   return  "DISCARD_RECTANGLE_MODE";
        case SAMPLE_LOCATIONS                       :   return  "SAMPLE_LOCATIONS";
        case RAY_TRACING_PIPELINE_STACK_SIZE        :   return  "RAY_TRACING_PIPELINE_STACK_SIZE";
        case VIEWPORT_SHADING_RATE_PALETTE          :   return  "VIEWPORT_SHADING_RATE_PALETTE";
        case VIEWPORT_COARSE_SAMPLE_ORDER           :   return  "VIEWPORT_COARSE_SAMPLE_ORDER";
        case EXCLUSIVE_SCISSOR_ENABLE               :   return  "EXCLUSIVE_SCISSOR_ENABLE";
        case EXCLUSIVE_SCISSOR                      :   return  "EXCLUSIVE_SCISSOR";
        case FRAGMENT_SHADING_RATE                  :   return  "FRAGMENT_SHADING_RATE";
        case LINE_STIPPLE                           :   return  "LINE_STIPPLE";
        case VERTEX_INPUT                           :   return  "VERTEX_INPUT";
        case PATCH_CONTROL_POINTS                   :   return  "PATCH_CONTROL_POINTS";
        case LOGIC_OP                               :   return  "LOGIC_OP";
        case COLOR_WRITE_ENABLE                     :   return  "COLOR_WRITE_ENABLE";
        case TESSELLATION_DOMAIN_ORIGIN             :   return  "TESSELLATION_DOMAIN_ORIGIN";
        case DEPTH_CLAMP_ENABLE                     :   return  "DEPTH_CLAMP_ENABLE";
        case POLYGON_MODE                           :   return  "POLYGON_MODE";
        case RASTERIZATION_SAMPLES                  :   return  "RASTERIZATION_SAMPLES";
        case SAMPLE_MASK                            :   return  "SAMPLE_MASK";
        case ALPHA_TO_COVERAGE_ENABLE               :   return  "ALPHA_TO_COVERAGE_ENABLE";
        case ALPHA_TO_ONE_ENABLE                    :   return  "ALPHA_TO_ONE_ENABLE";
        case LOGIC_OP_ENABLE                        :   return  "LOGIC_OP_ENABLE";
        case COLOR_BLEND_ENABLE                     :   return  "COLOR_BLEND_ENABLE";
        case COLOR_BLEND_EQUATION                   :   return  "COLOR_BLEND_EQUATION";
        case COLOR_WRITE_MASK                       :   return  "COLOR_WRITE_MASK";
        case RASTERIZATION_STREAM                   :   return  "RASTERIZATION_STREAM";
        case CONSERVATIVE_RASTERIZATION_MODE        :   return  "CONSERVATIVE_RASTERIZATION_MODE";
        case EXTRA_PRIMITIVE_OVERESTIMATION_SIZE    :   return  "EXTRA_PRIMITIVE_OVERESTIMATION_SIZE";
        case DEPTH_CLIP_ENABLE                      :   return  "DEPTH_CLIP_ENABLE";
        case SAMPLE_LOCATIONS_ENABLE                :   return  "SAMPLE_LOCATIONS_ENABLE";
        case COLOR_BLEND_ADVANCED                   :   return  "COLOR_BLEND_ADVANCED";
        case PROVOKING_VERTEX_MODE                  :   return  "PROVOKING_VERTEX_MODE";
        case LINE_RASTERIZATION_MODE                :   return  "LINE_RASTERIZATION_MODE";
        case LINE_STIPPLE_ENABLE                    :   return  "LINE_STIPPLE_ENABLE";
        case DEPTH_CLIP_NEGATIVE_ONE_TO_ONE         :   return  "DEPTH_CLIP_NEGATIVE_ONE_TO_ONE";
        case VIEWPORT_W_SCALING_ENABLE              :   return  "VIEWPORT_W_SCALING_ENABLE";
        case VIEWPORT_SWIZZLE                       :   return  "VIEWPORT_SWIZZLE";
        case COVERAGE_TO_COLOR_ENABLE               :   return  "COVERAGE_TO_COLOR_ENABLE";
        case COVERAGE_TO_COLOR_LOCATION             :   return  "COVERAGE_TO_COLOR_LOCATION";
        case COVERAGE_MODULATION_MODE               :   return  "COVERAGE_MODULATION_MODE";
        case COVERAGE_MODULATION_TABLE_ENABLE       :   return  "COVERAGE_MODULATION_TABLE_ENABLE";
        case COVERAGE_MODULATION_TABLE              :   return  "COVERAGE_MODULATION_TABLE";
        case SHADING_RATE_IMAGE_ENABLE              :   return  "SHADING_RATE_IMAGE_ENABLE";
        case REPRESENTATIVE_FRAGMENT_TEST_ENABLE    :   return  "REPRESENTATIVE_FRAGMENT_TEST_ENABLE";
        case COVERAGE_REDUCTION_MODE                :   return  "COVERAGE_REDUCTION_MODE";
        case ATTACHMENT_FEEDBACK_LOOP_ENABLE        :   return  "ATTACHMENT_FEEDBACK_LOOP_ENABLE";
        }
        return  "";
    }

    /// <summary>
    /// 根据字符串名称解析动态状态
    /// </summary>
    /// <param name="name">状态名称</param>
    /// <returns>解析出的动态状态,未知名称返回 VIEWPORT</returns>
    inline  auto    stateFromName(const char* name)
    {
        if(     _stricmp(name,nameOfState(VIEWPORT                               )) == 0)    return  VIEWPORT                               ;
        else if(_stricmp(name,nameOfState(SCISSOR                                )) == 0)    return  SCISSOR                                ;
        else if(_stricmp(name,nameOfState(LINE_WIDTH                             )) == 0)    return  LINE_WIDTH                             ;
        else if(_stricmp(name,nameOfState(DEPTH_BIAS                             )) == 0)    return  DEPTH_BIAS                             ;
        else if(_stricmp(name,nameOfState(BLEND_CONSTANTS                        )) == 0)    return  BLEND_CONSTANTS                        ;
        else if(_stricmp(name,nameOfState(DEPTH_BOUNDS                           )) == 0)    return  DEPTH_BOUNDS                           ;
        else if(_stricmp(name,nameOfState(STENCIL_COMPARE_MASK                   )) == 0)    return  STENCIL_COMPARE_MASK                   ;
        else if(_stricmp(name,nameOfState(STENCIL_WRITE_MASK                     )) == 0)    return  STENCIL_WRITE_MASK                     ;
        else if(_stricmp(name,nameOfState(STENCIL_REFERENCE                      )) == 0)    return  STENCIL_REFERENCE                      ;
        else if(_stricmp(name,nameOfState(CULL_MODE                              )) == 0)    return  CULL_MODE                              ;
        else if(_stricmp(name,nameOfState(FRONT_FACE                             )) == 0)    return  FRONT_FACE                             ;
        else if(_stricmp(name,nameOfState(PRIMITIVE_TOPOLOGY                     )) == 0)    return  PRIMITIVE_TOPOLOGY                     ;
        else if(_stricmp(name,nameOfState(VIEWPORT_WITH_COUNT                    )) == 0)    return  VIEWPORT_WITH_COUNT                    ;
        else if(_stricmp(name,nameOfState(SCISSOR_WITH_COUNT                     )) == 0)    return  SCISSOR_WITH_COUNT                     ;
        else if(_stricmp(name,nameOfState(VERTEX_INPUT_BINDING_STRIDE            )) == 0)    return  VERTEX_INPUT_BINDING_STRIDE            ;
        else if(_stricmp(name,nameOfState(DEPTH_TEST_ENABLE                      )) == 0)    return  DEPTH_TEST_ENABLE                      ;
        else if(_stricmp(name,nameOfState(DEPTH_WRITE_ENABLE                     )) == 0)    return  DEPTH_WRITE_ENABLE                     ;
        else if(_stricmp(name,nameOfState(DEPTH_COMPARE_OP                       )) == 0)    return  DEPTH_COMPARE_OP                       ;
        else if(_stricmp(name,nameOfState(DEPTH_BOUNDS_TEST_ENABLE               )) == 0)    return  DEPTH_BOUNDS_TEST_ENABLE               ;
        else if(_stricmp(name,nameOfState(STENCIL_TEST_ENABLE                    )) == 0)    return  STENCIL_TEST_ENABLE                    ;
        else if(_stricmp(name,nameOfState(STENCIL_OP                             )) == 0)    return  STENCIL_OP                             ;
        else if(_stricmp(name,nameOfState(RASTERIZER_DISCARD_ENABLE              )) == 0)    return  RASTERIZER_DISCARD_ENABLE              ;
        else if(_stricmp(name,nameOfState(DEPTH_BIAS_ENABLE                      )) == 0)    return  DEPTH_BIAS_ENABLE                      ;
        else if(_stricmp(name,nameOfState(PRIMITIVE_RESTART_ENABLE               )) == 0)    return  PRIMITIVE_RESTART_ENABLE               ;
        else if(_stricmp(name,nameOfState(VIEWPORT_W_SCALING                     )) == 0)    return  VIEWPORT_W_SCALING                     ;
        else if(_stricmp(name,nameOfState(DISCARD_RECTANGLE                      )) == 0)    return  DISCARD_RECTANGLE                      ;
        else if(_stricmp(name,nameOfState(DISCARD_RECTANGLE_ENABLE               )) == 0)    return  DISCARD_RECTANGLE_ENABLE               ;
        else if(_stricmp(name,nameOfState(DISCARD_RECTANGLE_MODE                 )) == 0)    return  DISCARD_RECTANGLE_MODE                 ;
        else if(_stricmp(name,nameOfState(SAMPLE_LOCATIONS                       )) == 0)    return  SAMPLE_LOCATIONS                       ;
        else if(_stricmp(name,nameOfState(RAY_TRACING_PIPELINE_STACK_SIZE        )) == 0)    return  RAY_TRACING_PIPELINE_STACK_SIZE        ;
        else if(_stricmp(name,nameOfState(VIEWPORT_SHADING_RATE_PALETTE          )) == 0)    return  VIEWPORT_SHADING_RATE_PALETTE          ;
        else if(_stricmp(name,nameOfState(VIEWPORT_COARSE_SAMPLE_ORDER           )) == 0)    return  VIEWPORT_COARSE_SAMPLE_ORDER           ;
        else if(_stricmp(name,nameOfState(EXCLUSIVE_SCISSOR_ENABLE               )) == 0)    return  EXCLUSIVE_SCISSOR_ENABLE               ;
        else if(_stricmp(name,nameOfState(EXCLUSIVE_SCISSOR                      )) == 0)    return  EXCLUSIVE_SCISSOR                      ;
        else if(_stricmp(name,nameOfState(FRAGMENT_SHADING_RATE                  )) == 0)    return  FRAGMENT_SHADING_RATE                  ;
        else if(_stricmp(name,nameOfState(LINE_STIPPLE                           )) == 0)    return  LINE_STIPPLE                           ;
        else if(_stricmp(name,nameOfState(VERTEX_INPUT                           )) == 0)    return  VERTEX_INPUT                           ;
        else if(_stricmp(name,nameOfState(PATCH_CONTROL_POINTS                   )) == 0)    return  PATCH_CONTROL_POINTS                   ;
        else if(_stricmp(name,nameOfState(LOGIC_OP                               )) == 0)    return  LOGIC_OP                               ;
        else if(_stricmp(name,nameOfState(COLOR_WRITE_ENABLE                     )) == 0)    return  COLOR_WRITE_ENABLE                     ;
        else if(_stricmp(name,nameOfState(TESSELLATION_DOMAIN_ORIGIN             )) == 0)    return  TESSELLATION_DOMAIN_ORIGIN             ;
        else if(_stricmp(name,nameOfState(DEPTH_CLAMP_ENABLE                     )) == 0)    return  DEPTH_CLAMP_ENABLE                     ;
        else if(_stricmp(name,nameOfState(POLYGON_MODE                           )) == 0)    return  POLYGON_MODE                           ;
        else if(_stricmp(name,nameOfState(RASTERIZATION_SAMPLES                  )) == 0)    return  RASTERIZATION_SAMPLES                  ;
        else if(_stricmp(name,nameOfState(SAMPLE_MASK                            )) == 0)    return  SAMPLE_MASK                            ;
        else if(_stricmp(name,nameOfState(ALPHA_TO_COVERAGE_ENABLE               )) == 0)    return  ALPHA_TO_COVERAGE_ENABLE               ;
        else if(_stricmp(name,nameOfState(ALPHA_TO_ONE_ENABLE                    )) == 0)    return  ALPHA_TO_ONE_ENABLE                    ;
        else if(_stricmp(name,nameOfState(LOGIC_OP_ENABLE                        )) == 0)    return  LOGIC_OP_ENABLE                        ;
        else if(_stricmp(name,nameOfState(COLOR_BLEND_ENABLE                     )) == 0)    return  COLOR_BLEND_ENABLE                     ;
        else if(_stricmp(name,nameOfState(COLOR_BLEND_EQUATION                   )) == 0)    return  COLOR_BLEND_EQUATION                   ;
        else if(_stricmp(name,nameOfState(COLOR_WRITE_MASK                       )) == 0)    return  COLOR_WRITE_MASK                       ;
        else if(_stricmp(name,nameOfState(RASTERIZATION_STREAM                   )) == 0)    return  RASTERIZATION_STREAM                   ;
        else if(_stricmp(name,nameOfState(CONSERVATIVE_RASTERIZATION_MODE        )) == 0)    return  CONSERVATIVE_RASTERIZATION_MODE        ;
        else if(_stricmp(name,nameOfState(EXTRA_PRIMITIVE_OVERESTIMATION_SIZE    )) == 0)    return  EXTRA_PRIMITIVE_OVERESTIMATION_SIZE    ;
        else if(_stricmp(name,nameOfState(DEPTH_CLIP_ENABLE                      )) == 0)    return  DEPTH_CLIP_ENABLE                      ;
        else if(_stricmp(name,nameOfState(SAMPLE_LOCATIONS_ENABLE                )) == 0)    return  SAMPLE_LOCATIONS_ENABLE                ;
        else if(_stricmp(name,nameOfState(COLOR_BLEND_ADVANCED                   )) == 0)    return  COLOR_BLEND_ADVANCED                   ;
        else if(_stricmp(name,nameOfState(PROVOKING_VERTEX_MODE                  )) == 0)    return  PROVOKING_VERTEX_MODE                  ;
        else if(_stricmp(name,nameOfState(LINE_RASTERIZATION_MODE                )) == 0)    return  LINE_RASTERIZATION_MODE                ;
        else if(_stricmp(name,nameOfState(LINE_STIPPLE_ENABLE                    )) == 0)    return  LINE_STIPPLE_ENABLE                    ;
        else if(_stricmp(name,nameOfState(DEPTH_CLIP_NEGATIVE_ONE_TO_ONE         )) == 0)    return  DEPTH_CLIP_NEGATIVE_ONE_TO_ONE         ;
        else if(_stricmp(name,nameOfState(VIEWPORT_W_SCALING_ENABLE              )) == 0)    return  VIEWPORT_W_SCALING_ENABLE              ;
        else if(_stricmp(name,nameOfState(VIEWPORT_SWIZZLE                       )) == 0)    return  VIEWPORT_SWIZZLE                       ;
        else if(_stricmp(name,nameOfState(COVERAGE_TO_COLOR_ENABLE               )) == 0)    return  COVERAGE_TO_COLOR_ENABLE               ;
        else if(_stricmp(name,nameOfState(COVERAGE_TO_COLOR_LOCATION             )) == 0)    return  COVERAGE_TO_COLOR_LOCATION             ;
        else if(_stricmp(name,nameOfState(COVERAGE_MODULATION_MODE               )) == 0)    return  COVERAGE_MODULATION_MODE               ;
        else if(_stricmp(name,nameOfState(COVERAGE_MODULATION_TABLE_ENABLE       )) == 0)    return  COVERAGE_MODULATION_TABLE_ENABLE       ;
        else if(_stricmp(name,nameOfState(COVERAGE_MODULATION_TABLE              )) == 0)    return  COVERAGE_MODULATION_TABLE              ;
        else if(_stricmp(name,nameOfState(SHADING_RATE_IMAGE_ENABLE              )) == 0)    return  SHADING_RATE_IMAGE_ENABLE              ;
        else if(_stricmp(name,nameOfState(REPRESENTATIVE_FRAGMENT_TEST_ENABLE    )) == 0)    return  REPRESENTATIVE_FRAGMENT_TEST_ENABLE    ;
        else if(_stricmp(name,nameOfState(COVERAGE_REDUCTION_MODE                )) == 0)    return  COVERAGE_REDUCTION_MODE                ;
        else if(_stricmp(name,nameOfState(ATTACHMENT_FEEDBACK_LOOP_ENABLE        )) == 0)    return  ATTACHMENT_FEEDBACK_LOOP_ENABLE        ;
        else                                                                                 return  VIEWPORT;
    }


}
