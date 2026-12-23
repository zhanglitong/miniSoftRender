#pragma     once
#include    <vector>
#include    "../FEReference.hpp"
#include    "../FEMutex.hpp"
#include    "../graphic/FEPipeline.h"
#include    "../graphic/FEPassDefine.h"
#include    "../graphic/FERenderState.hpp"
#include    "../graphic/FEShaderDefine.h"
#include    "../graphic/FEGPUBuffer.h"
#include    "FEMaterialSchema.hpp"

namespace   FE
{
    class   FEContext;

    /// <summary>
    /// 材质类型:一个着色器程序对应的全部 GPU 侧资源。
    /// 母版管线按 XML 管线前缀(pbr/pbr2s/pbrBlend/pbrSkin)分别缓存;
    /// 趟变体管线与趟着色器按类型缓存,由该类型下的所有材质实例共享。
    /// 材质实例只保留描述符集与参数,不再各自持有管线
    /// </summary>
    class   FE_API  FEMaterialType:public FEReference<uint32>
    {
    public:
        /// <summary>
        /// 每累计多少次槽位释放尝试一次参数表收缩(收缩需排序已释放槽位)
        /// </summary>
        static  constexpr   uint32  kShrinkFreeStep =   64;
        /// <summary>
        /// 趟着色器缓存:同程序目录的多个管线前缀共用,按 程序/趟/阶段 去重
        /// </summary>
        using   PassShaderMap   =   std::map<String,Shader>;
        /// <summary>
        /// 趟变体管线缓存键:同一类型可被多个前缀、多趟、多状态组合使用
        /// </summary>
        struct  PassPipelineKey
        {
            /// <summary>
            /// XML 管线前缀:pbr/pbr2s/pbrBlend 等母版布局不同,需参与键区分
            /// </summary>
            String          _variant;
            /// <summary>
            /// 趟名:替换片元着色器的趟取 FEPassState::_shaderPass,纯状态变体统一填 "state"
            /// </summary>
            String          _pass;
            /// <summary>
            /// 趟管线模板名(FEPassState::_pipeline),非空时沿用模板的顶点/着色器布局
            /// </summary>
            String          _template;
            /// <summary>
            /// 图元拓扑:一套管线只对应一种拓扑,需参与键区分
            /// </summary>
            EPrimitive      _pri            =   PRI_TRIANGLES;
            /// <summary>
            /// 渲染目标采样数(MSAA);0 表示沿用母版管线采样数
            /// </summary>
            uint            _sampleCount    =   0;
            /// <summary>
            /// 本趟颜色附件数;0 表示无颜色输出(OIT Geometry Pass 等)
            /// </summary>
            uint            _colorCount     =   1;
            /// <summary>
            /// 颜色附件格式覆盖(FEFormat 数值);-1 表示沿用母版
            /// </summary>
            int             _colorFormat    =   -1;
            /// <summary>
            /// 深度附件格式覆盖(FEFormat 数值);-1 表示沿用母版
            /// </summary>
            int             _depthFormat    =   -1;
            /// <summary>
            /// 生效的渲染状态:复用材质状态的三态字段与比较逻辑,
            /// 填键时全部写入具体值(不再保留 -1 继承语义)
            /// </summary>
            FERenderState   _state;

            /// <summary>
            /// 缓存键排序:保证 std::map 稳定查找
            /// </summary>
            bool    operator<(const PassPipelineKey& other) const
            {
                if (_variant    != other._variant)          return  _variant     < other._variant;
                if (_pass       != other._pass)             return  _pass        < other._pass;
                if (_template   != other._template)         return  _template    < other._template;
                if (_pri        != other._pri)              return  _pri         < other._pri;
                if (_sampleCount!= other._sampleCount)      return  _sampleCount < other._sampleCount;
                if (_colorCount != other._colorCount)       return  _colorCount  < other._colorCount;
                if (_colorFormat!= other._colorFormat)      return  _colorFormat < other._colorFormat;
                if (_depthFormat!= other._depthFormat)      return  _depthFormat < other._depthFormat;
                return  _state < other._state;
            }
        };
        using   PassPipelineMap =   std::map<PassPipelineKey,Pipeline>;
        /// <summary>
        /// 一条 XML 管线前缀对应的母版管线组:
        /// vulkan 每一种图元类型是一种管线,显卡不支持动态图元时按图元分别创建
        /// </summary>
        struct  Variant
        {
            /// <summary>
            /// 按图元类型索引的母版管线
            /// </summary>
            Pipeline    _pipelines[PRI_MAX] =   {};
            /// <summary>
            /// 母版管线声明的 push set 位掩码
            /// </summary>
            uint32      _pushSetMask        =   0;
        };
        /// <summary>
        /// 母版管线组缓存表:按 XML 管线前缀索引
        /// </summary>
        using   VariantMap      =   std::map<String,Variant>;
    public:
        /// <summary>
        /// 以渲染上下文构造材质类型
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <param name="program">着色器程序名(类型标识)</param>
        FEMaterialType(FEContext& ctx,const String& program);
        /// <summary>
        /// 析构:持 GPU 锁释放管线与着色器引用
        /// </summary>
        ~FEMaterialType();
        /// <summary>
        /// 类型标识(着色器程序名)
        /// </summary>
        /// <returns>程序名常量引用</returns>
        const   String&     program() const
        {
            return  _program;
        }
        /// <summary>
        /// 类型编号:同程序的实例共用,用于工厂键与实例侧类型索引;
        /// 由材质系统在创建类型时分配,0 表示尚未分配
        /// </summary>
        /// <returns>类型编号</returns>
        uint32      id() const
        {
            return  _id;
        }
        /// <summary>
        /// 设置类型编号(仅由材质系统创建类型时调用)
        /// </summary>
        /// <param name="id">类型编号</param>
        void        setId(uint32 id)
        {
            _id =   id;
        }
        /// <summary>
        /// 分配一个材质实例槽位:实例属性里的 matId 即该槽位下标,
        /// 后续材质参数表按槽位索引;优先复用已释放的槽位
        /// </summary>
        /// <returns>槽位下标</returns>
        uint32      allocInstance();
        /// <summary>
        /// 归还材质实例槽位,供后续实例复用
        /// </summary>
        /// <param name="id">槽位下标</param>
        void        freeInstance(uint32 id);
        /// <summary>
        /// 收缩参数表容量:按仍被占用的最高槽位裁剪,并保留 schema 声明的
        /// 预留容量;容量不超过目标的两倍时不收缩,避免与扩容来回抖动。
        /// 缓冲重建会通知已绑定的材质重新绑定描述符
        /// </summary>
        void        shrinkParams();
        /// <summary>
        /// 设置材质参数表 schema(由首个使用该类型的管线提供,幂等):
        /// 据此建立每类型一份的参数 storage buffer,实例以 matId 作数组下标取参
        /// </summary>
        /// <param name="schema">xml 声明的参数表布局</param>
        void        setSchema(const FEMaterialSchema& schema);
        /// <summary>
        /// 参数表 schema(xml 未声明时 valid 为 false)
        /// </summary>
        /// <returns>参数表布局</returns>
        const   FEMaterialSchema&   schema() const
        {
            return  _schema;
        }
        /// <summary>
        /// 参数表 GPU 缓冲:同类型材质共享,由各材质绑定到自己的描述符集
        /// </summary>
        /// <returns>参数表缓冲;类型未声明参数表时为 nullptr</returns>
        GPUBuffer   paramBuffer() const
        {
            return  _params;
        }
        /// <summary>
        /// 把某个实例槽位的参数写入 CPU 镜像并上传对应区间;
        /// 槽位超出容量时按需扩容(缓冲重建会通知已绑定的材质重新绑定)
        /// </summary>
        /// <param name="matId">实例槽位下标</param>
        /// <param name="data">参数数据</param>
        /// <param name="length">数据字节数</param>
        void        writeParams(uint32 matId,const void* data,uint32 length);
        /// <summary>
        /// 确保某条 XML 管线前缀的母版管线已就绪(幂等,多实例共享)。
        /// 先按完整名查询(计算管线等非前缀命名的管线),未命中再按
        /// "前缀/图元名" 逐个查询图形管线
        /// </summary>
        /// <param name="prefix">XML 管线前缀或完整管线名</param>
        /// <returns>该前缀的母版管线组;查询失败时为 nullptr</returns>
        const   Variant*    ensureVariant(const String& prefix);
        /// <summary>
        /// 按材质级渲染状态取管线:状态全为继承时直接返回母版管线,
        /// 否则以母版为模板创建/复用状态变体(供 WebGPU 等静态后端固化状态)。
        /// </summary>
        /// <param name="prefix">XML 管线前缀(缓存键区分用)</param>
        /// <param name="var">该前缀的母版管线组</param>
        /// <param name="pri">当前图元类型</param>
        /// <param name="state">材质级渲染状态</param>
        /// <returns>本类型该图元使用的管线;不可用时为 nullptr</returns>
        Pipeline            pipelineForState(   const String& prefix
                                            ,   const Variant& var
                                            ,   EPrimitive pri
                                            ,   const FERenderState& state);
        /// <summary>
        /// 按趟取管线:
        /// - 趟状态与母版一致时直接返回母版管线;
        /// - 其余情况从母版克隆,套用趟状态(采样数/颜色附件数/深度/混合/剔除),
        ///   并在趟指定了非 base 的帧元着色器时替换它(如 OIT 收集趟)。
        /// 结果按 (前缀,趟,图元,采样数,颜色附件数,光栅状态) 缓存,
        /// 由该类型下的所有材质实例共享
        /// </summary>
        /// <param name="prefix">XML 管线前缀</param>
        /// <param name="var">该前缀的母版管线组</param>
        /// <param name="pri">当前图元类型</param>
        /// <param name="pass">趟描述(状态与可选材质覆盖)</param>
        /// <param name="swapFs">该趟是否替换片元着色器</param>
        /// <param name="program">趟着色器程序目录名</param>
        /// <param name="state">材质级渲染状态</param>
        /// <returns>本趟实际绘制管线;不可用时为 nullptr</returns>
        Pipeline            pipelineForPass(    const String& prefix
                                            ,   const Variant& var
                                            ,   EPrimitive pri
                                            ,   const FEPassDesc& pass
                                            ,   bool swapFs
                                            ,   const String& program
                                            ,   const FERenderState& state);
        /// <summary>
        /// 加载/缓存某个趟的指定阶段着色器:
        /// 路径为 data/shader/cache/&lt;program&gt;/shader.&lt;pass&gt;.&lt;stage&gt;.spv,
        /// 同程序目录的多个管线前缀共享同一份缓存
        /// </summary>
        /// <param name="program">着色器程序目录名</param>
        /// <param name="pass">趟名</param>
        /// <param name="stage">着色器阶段</param>
        /// <returns>着色器;不可用为 nullptr</returns>
        Shader              passShader(const String& program,const String& pass,ShaderTypes stage) const;
        /// <summary>
        /// 把最终生效的管线创建参数写入变体缓存键
        /// </summary>
        /// <param name="ci">生效的创建参数</param>
        /// <param name="key">输出缓存键</param>
        static  void        fillStateKey(const FEPipeline::CreateInfo& ci,PassPipelineKey& key);
    protected:
        /// <summary>
        /// 查询单条管线:先按完整名,再按 "前缀/图元名" 展开
        /// </summary>
        /// <param name="prefix">XML 管线前缀或完整管线名</param>
        /// <param name="var">输出母版管线组</param>
        /// <returns>true 表示至少命中一条管线</returns>
        bool                queryPipelines(const String& prefix,Variant& var) const;
        /// <summary>
        /// 扩容参数表:重建 GPU 缓冲并整块回传 CPU 镜像,
        /// 缓冲重建会通知已绑定的材质重新绑定描述符
        /// </summary>
        /// <param name="capacity">新的槽位容量</param>
        void                growParams(uint32 capacity);
    private:
        /// <summary>
        /// 所属渲染上下文
        /// </summary>
        FEContext&          _ctx;
        /// <summary>
        /// 类型标识(着色器程序名)
        /// </summary>
        String              _program;
        /// <summary>
        /// 类型编号(材质系统分配,0 表示未分配)
        /// </summary>
        uint32              _id             =   0;
        /// <summary>
        /// 已分配的实例槽位数量(单调递增,槽位释放后不回收该计数)
        /// </summary>
        uint32              _instanceCount  =   0;
        /// <summary>
        /// 已释放的实例槽位,分配时优先复用
        /// </summary>
        uints               _freeInstances  =   {};
        /// <summary>
        /// 自上次尝试收缩后累计释放的槽位数(收缩按次数节流)
        /// </summary>
        uint32              _freeSinceShrink    =   0;
        /// <summary>
        /// 实例槽位分配的并发保护(后台加载线程会随材质实例并发申请)
        /// </summary>
        mutable FEMutex     _instanceMutex;
        /// <summary>
        /// 按 XML 管线前缀缓存的母版管线组
        /// </summary>
        VariantMap                  _variants       =   {};
        /// <summary>
        /// 按 程序/趟/阶段 缓存的趟着色器
        /// </summary>
        mutable PassShaderMap       _passShaders    =   {};
        /// <summary>
        /// 按趟状态缓存的趟变体管线,与母版管线共享描述符集布局
        /// </summary>
        PassPipelineMap             _passPipelines  =   {};
        /// <summary>
        /// 材质参数表 schema(同类型实例参数集中存放的布局)
        /// </summary>
        FEMaterialSchema            _schema;
        /// <summary>
        /// 参数表 GPU 缓冲:每槽 _schema._stride 字节,以 matId 作数组下标
        /// </summary>
        GPUBuffer                   _params;
        /// <summary>
        /// 参数表 CPU 镜像:扩容时整块回传,保证已有槽位数据不丢失
        /// </summary>
        uint8s                      _paramMirror;
        /// <summary>
        /// 参数表槽位容量(以槽位数计)
        /// </summary>
        uint32                      _paramCapacity  =   0;
        /// <summary>
        /// 参数表读写的并发保护(后台加载线程会随材质并发写参)
        /// </summary>
        mutable FEMutex             _paramMutex;
    };
}
