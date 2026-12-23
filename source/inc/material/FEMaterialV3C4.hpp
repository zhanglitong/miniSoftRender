#pragma     once
#include    "../graphic/FEConstUuid.h"
#include    "../graphic/FEDevice.h"
#include    "FEMaterial.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEMaterialV3C4,"{8C072784-4024-4D67-9215-65744DB266FC}");
    /// <summary>
    /// v3c4 材质参数表项,对应 v3c4/shader.frag 的 V3C4ParamBlock。
    /// 参数不再是独立 UBO:同类型材质共用一块 storage buffer(binding 11),
    /// 着色器按实例 matId 作数组下标取本实例的这一份,因此本结构的 sizeof
    /// 必须等于管线 XML materials 段声明的 stride。
    /// 必须使用纯标量/向量成员:std430 下 vec4 偏移为 0,与 C++ 紧凑布局一致
    /// </summary>
    struct  V3C4Params
    {
        /// <summary>
        /// 基础色系数:乘到顶点色/实例色上,默认 (1,1,1,1) 表示不改色
        /// </summary>
        float4  _tint;
        /// <summary>
        /// 构造:颜色系数取白色(不影响顶点色/实例色)
        /// </summary>
        V3C4Params()
            :_tint(1.0f,1.0f,1.0f,1.0f)
        {}
    };
    /// <summary>
    /// 顶点色三角形材质:v3c4 管线,适用于线框/纯色三角形等简单几何
    /// </summary>
    class   FE_API  FEMaterialV3C4:public FEMaterial
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEMaterialV3C4)
    public:
        /// <summary>
        /// 以渲染上下文构造 v3c4 材质并完成管线初始化
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FEMaterialV3C4(FEContext& ctx)
            :FEMaterial(ctx)
            ,_params(ctx)
        {
            setup("v3c4");
            /// <summary>
            /// 自动将系统数据与材质所需数据关联起来
            /// </summary>
            autoAttach();
            /// 显式绑定相机 UBO:v3c4 着色器的 CameraBlock 经反射得到的块名为
            /// "CameraBlock" 而非 "_camera",autoAttach 的名称匹配覆盖不到,
            /// 缺少此绑定会导致所有 v3c4 绘制(线框/纯色三角形等)因相机
            /// VP 矩阵未定义而整体不可见
            auto    cameraUBO   =   ctx.device().queryCache(FEConstUuid::CameraUBOId);
            bind(0,SB_Camera,   {cameraUBO});
            /// 天空环境(昼夜门控):与其他非 UI 材质共用同一份 SkyUBO
            bindSkyEnvironment();
            /// 参数表必须在 setup 之后绑定:类型由 setup 解析管线 XML 后确定
            bindTypeParams();
            /// <summary>
            /// 更新数据
            /// </summary>
            update();
        }
        /// <summary>
        /// 着色器程序名:按趟加载片元着色器时使用(如 selection 描边趟)
        /// </summary>
        /// <returns>固定返回 "v3c4"</returns>
        String      shaderProgram() const override
        {
            return  "v3c4";
        }
        /// <summary>
        /// 序列化材质属性:参数块按管线 XML 的 schema 参数名逐项落盘(命名格式 v1)
        /// </summary>
        /// <param name="writer">写入器</param>
        /// <param name="chunk">当前数据块信息</param>
        /// <param name="version">数据版本</param>
        /// <param name="ctx">序列化上下文</param>
        virtual void        serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const override;
        /// <summary>
        /// 反序列化材质属性:只接受参数块 v1(命名格式),旧格式拒绝
        /// </summary>
        /// <param name="reader">读取器</param>
        /// <param name="chunk">当前数据块信息</param>
        /// <param name="version">数据版本</param>
        /// <param name="ctx">序列化上下文</param>
        virtual void        deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx) override;
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源材质</param>
        FEMaterialV3C4(const FEMaterialV3C4& other)
            :FEMaterial(other)
            ,_params(other._ctx)
        {
            _params._value  =   other._params._value;
            /// 参数落到本实例自己的槽位(matId 由基类拷贝构造新申请)
            bindTypeParams();
        }
        /// <summary>
        /// 析构
        /// </summary>
        virtual ~FEMaterialV3C4()
        {
            /// 退订参数表缓冲的重建通知,避免缓冲扩容时回调到已析构的 this
            if (_matType != nullptr)
            {
                GPUBuffer   params  =   _matType->paramBuffer();
                if (params != nullptr)
                    params->notify()    -=  this;
            }
        }
        /// <summary>
        /// 材质参数表块(基础色系数)
        /// </summary>
        /// <returns>参数表块引用</returns>
        inline  auto&   data()
        {
            return  _params;
        }
        /// <summary>
        /// 只读材质参数表块
        /// </summary>
        /// <returns>参数表块引用</returns>
        const   auto&   data() const
        {
            return  _params;
        }
        /// <summary>
        /// 设置基础色系数(乘到顶点色/实例色上)
        /// </summary>
        /// <param name="tint">RGBA 系数,白色表示不改色</param>
        void    setTint(const float4& tint)
        {
            _params._value._tint    =   tint;
            _params.makeDirty();
            _params.checkDirty();
        }
        /// <summary>
        /// 基础色系数
        /// </summary>
        /// <returns>当前 RGBA 系数</returns>
        const   float4& tint() const
        {
            return  _params._value._tint;
        }
    protected:
        /// <summary>
        /// 绑定材质参数表:把类型共享的参数 storage buffer 绑到 schema 声明的槽位,
        /// 订阅其重建通知(扩容会重建缓冲),并把本实例参数写入 matId 对应槽位
        /// </summary>
        void    bindTypeParams()
        {
            if (_matType == nullptr || !_matType->schema().valid())
                return;
            GPUBuffer   params  =   _matType->paramBuffer();
            if (params == nullptr)
                return;
            const   FEMaterialSchema&   schema  =   _matType->schema();
            bindTo(_dsets,schema._set,schema._binding,{params.get()});
            /// 扩容会重建 GPU 缓冲(句柄变化),收到通知后按原槽位重新绑定。
            /// 重复 setup 会多次走到这里,先按对象移除旧回调避免重复注册
            params->notify()    -=  this;
            params->notify()    +=  {this,[this](Object sender)
            {
                if (sender == nullptr)
                    return;
                const   FEMaterialSchema&   info    =   _matType->schema();
                bindTo(_dsets,info._set,info._binding,{sender});
            }};
            /// 参数写入本实例槽位(重新 setup 后也要回写,避免旧值残留)
            _params.attach(_matType,_matId);
            _params.update();
        }
        /// <summary>
        /// 归还段:参数块解绑(槽位交回类型后不能再写)
        /// </summary>
        void    onReleaseSegments() override
        {
            _params.attach(_matType,-1);
        }
        /// <summary>
        /// 重新占用段:参数块挂回新槽位并回写
        /// </summary>
        void    onRetainSegments() override
        {
            _params.attach(_matType,_matId);
            _params.update();
        }
        /// <summary>
        /// 材质参数表块:写入材质类型共享的参数表(matId 槽位),
        /// 着色器按实例 matId 索引读取
        /// </summary>
        TMaterialParams<V3C4Params> _params;
    };
}
