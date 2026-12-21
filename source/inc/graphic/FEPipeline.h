#pragma     once

#include    "RSObject.h"
#include    "FEShader.h"
#include    "FEDSet.h"
#include    "FEDSetPool.h"
#include    "FEDSetLayout.h"
#include    "FERenderPass.h"
#include    "FEGraphicEnums.h"
#include    "FERenderState.hpp"
#include    "../mesh/FEPrimitive.hpp"
#include    "../material/FEMaterialSchema.hpp"
#include    <algorithm>


namespace   FE
{
    /// <summary>
    /// 管线抽象基类,描述图元装配、着色器、动态状态与渲染状态覆盖等配置
    /// </summary>
    class   FE_API  FEPipeline :public RSObject
    {
    public:
        /// <summary>
        /// 图元装配状态
        /// </summary>
        struct  InputAssemblyState
        {
            EPrimitive  _primitive  =   PRI_TRIANGLES;  ///< 图元拓扑类型
        };
        /// <summary>
        /// 管线创建参数
        /// </summary>
        struct  CreateInfo
        {
            RenderPass          _renderPass;            ///< 关联渲染通道
            Shaders             _shaders;               ///< 着色器列表
            InputBinds          _binds;                 ///< 顶点输入绑定
            DynamicStates       _dynamicStates;         ///< 动态状态列表
            InputAssemblyState  _inputAssemblyState;    ///< 图元装配状态
            /// <summary>
            /// 内部填充，不需要外部赋予
            /// </summary>
            ShaderTypes         _pushConstantStage;     ///< 推送常量可见的着色器阶段
            bool                _pushConstant;          ///< 是否使用推送常量
            /// <summary>
            /// 光栅化采样数(MSAA),必须与当前渲染目标一致(1=单采样)
            /// </summary>
            uint                _sampleCount    =   1;
            /// 外部指定的描述符集布局:非空时后端直接复用,不从着色器反射
            /// (用于只替换阶段着色器的 pass 变体,保证与母版材质的描述符集兼容)
            DSetLayouts         _dsLayouts;

            /// <summary>
            /// 渲染状态覆盖:深度/模板/混合/填充/正面/写入掩码等,
            /// 三态字段 -1 表示使用后端默认值
            /// </summary>
            FERenderState       _state;
            /// <summary>
            /// 颜色附件数量;0 表示无颜色输出(OIT Geometry Pass 等)
            /// </summary>
            uint32_t            _colorAttachmentCount = 1;
            /// <summary>
            /// 位掩码:第 N 位为 1 表示 set N 使用 push descriptor 布局
            /// (不分配描述符集,由命令缓冲在绘制前推送,倾斜摄影瓦片材质使用)
            /// </summary>
            uint32_t            _pushSetMask         =   0;
            /// <summary>
            /// 颜色附件格式覆盖:默认由后端决定(渲染到交换链格式)。
            /// 需要渲染到不同格式的目标时(如天空环境烘焙的 RGBA16F cubemap)
            /// 必须在管线创建时声明,否则动态渲染的格式校验会失败
            /// </summary>
            FEFormat            _colorFormat        =   FMT_R8G8B8A8_UNORM;
            bool                _colorFormatOverride =   false;
            /// <summary>
            /// 深度附件格式覆盖:默认 D32S8(与主交换链一致)。
            /// 渲染到其它深度格式的目标时必须覆盖,否则动态渲染的格式校验会失败
            /// </summary>
            FEFormat            _depthFormat        =   FMT_D32_S8_UNORM;
            bool                _depthFormatOverride =   false;
            /// <summary>
            /// 材质参数表 schema(xml 的 materials 段):为空表示该管线不使用材质参数表。
            /// 材质类型据此建立每类型一份的参数 storage buffer,实例以 matId 索引取参
            /// </summary>
            FEMaterialSchema    _materials;
        };
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEPipeline(FEContext& ctx)
            :RSObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源管线</param>
        FEPipeline(const FEPipeline& other)
            :RSObject(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEPipeline()
        {
        }
        /// <summary>
        /// 获取管线名称
        /// </summary>
        /// <returns>管线名称常量引用</returns>
        const String&   name() const
        {
            return  _name;
        }
        /// <summary>
        /// 设置管线名称
        /// </summary>
        /// <param name="name">管线名称</param>
        inline  void    setName(const String& name)
        {
            _name   =   name;
        }
        /// <summary>
        /// 获取管线创建参数
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const   auto&   cInfo() const
        {
            return  _cInfo;
        }
        /// <summary>
        /// 查询管线是否启用了指定动态状态
        /// </summary>
        /// <param name="state">待查询的动态状态</param>
        /// <returns>true 表示管线创建时已启用该动态状态</returns>
        bool    supportsDynamic(DynamicState state) const
        {
            return  std::find(_cInfo._dynamicStates.begin(),_cInfo._dynamicStates.end(),state) != _cInfo._dynamicStates.end();
        }
        /// <summary>
        /// 创建管线
        /// </summary>
        /// <param name="info">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool    create(const CreateInfo& info)  =   0;
        /// <summary>
        /// 获取管线类型
        /// </summary>
        /// <returns>管线类型</returns>
        virtual PLType  type()  const =   0;
        /// <summary>
        /// 获取后端原生管线布局句柄
        /// </summary>
        /// <returns>原生布局句柄</returns>
        virtual Handle  nativeLayout()  const =   0;
        /// <summary>
        /// 创建描述符集
        /// </summary>
        /// <returns>描述符集列表</returns>
        virtual DSets   createDSets()    =   0;
    protected:
        CreateInfo  _cInfo;     ///< 管线创建参数
        String      _name;      ///< 管线名称
    };
    /// <summary>
    /// 管线智能指针别名
    /// </summary>
    using   Pipeline        =   SharedPtr<FEPipeline>;
    /// <summary>
    /// 管线指针列表
    /// </summary>
    using   Pipelines       =   std::vector<Pipeline>;
}
