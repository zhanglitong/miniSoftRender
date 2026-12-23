#pragma     once

#include    "FEMaterial.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEMaterialWater,"{2C6E9A74-1D58-4F30-B8C7-5A9E3D1F6B42}");
    /// <summary>
    /// 水面材质:采样平面反射纹理(FEPlanarReflection 输出),按菲涅尔混合
    /// 深/浅水色并做双正弦波法线扰动。位于透明队列(alpha 混合)。
    /// 平面反射趟只渲染不透明区间,因此水面不会自我反射。
    /// 参数不再走独立 UBO:与其他材质一样集中到类型共享的参数表
    /// (storage buffer 数组,binding 11),着色器按实例 matId 取本实例参数
    /// </summary>
    class   FE_API  FEMaterialWater : public FEMaterial
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEMaterialWater)
        /// <summary>
        /// 构造函数:创建 water 管线、相机/全局绑定、反射纹理与材质参数表
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FEMaterialWater(FEContext& ctx)
            :FEMaterial(ctx)
            ,_params(ctx)
        {
            setup("water");
            autoAttach();

            auto    cameraUBO   =   ctx.device().queryCache(FEConstUuid::CameraUBOId);
            bindTo(_dsets,0,SB_Camera,  {cameraUBO});
            /// 全局 UBO(binding 3):水面着色器读取反射矩阵/参数
            bindSkyEnvironment();
            /// 参数表必须在 setup 之后绑定:类型由 setup 解析管线 XML 后确定
            bindTypeParams();

            _reflectTex =   ctx.device().defaultTexture(DEFAULT_TEX_BLACK);
            bindTextureTo(_dsets,0,BIND_REFLECT_TEX,_reflectTex);

            _params.update();
            update();
        }
        /// <summary>
        /// 拷贝构造:复制水面参数与反射纹理并重新绑定
        /// </summary>
        /// <param name="other">源材质</param>
        FEMaterialWater(const FEMaterialWater& other)
            :FEMaterial(other)
            ,_params(other._ctx)
            ,_reflectTex(other._reflectTex)
            ,_time(other._time)
            ,_lastFrame(other._lastFrame)
        {
            _params._value  =   other._params._value;
            /// 参数落到本实例自己的槽位(matId 由基类拷贝构造新申请)
            bindTypeParams();
            bindTextureTo(_dsets,0,BIND_REFLECT_TEX,_reflectTex);
            update();
        }
        /// <summary>
        /// 析构:退订参数表缓冲的重建通知,避免缓冲扩容时回调到已析构的 this
        /// </summary>
        virtual ~FEMaterialWater()
        {
            if (_matType != nullptr)
            {
                GPUBuffer   params  =   _matType->paramBuffer();
                if (params != nullptr)
                    params->notify()    -=  this;
            }
        }
        /// <summary>
        /// 着色器程序名:water/shader.frag|vert.spv
        /// </summary>
        String  shaderProgram() const override
        {
            return  "water";
        }
        /// <summary>
        /// 序列化材质属性:水面参数按管线 XML 的 schema 参数名逐项落盘(命名格式 v1)。
        /// 平面反射纹理与累计时间是运行期状态,不落盘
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
        /// 水面属于透明混合段,排在不透明几何之后
        /// </summary>
        uint    renderQueue() const override
        {
            return  RenderQueue::RQ_BLEND;
        }
        /// <summary>
        /// 透明材质标记
        /// </summary>
        bool    isTransparent() const override
        {
            return  true;
        }
        /// <summary>
        /// 每帧刷新波浪时间并提交参数表
        /// </summary>
        void    appDynamicState(CMDPtr cmd,EPrimitive pri) override
        {
            updateTime();
            _params.checkDirty();
            /// 反射纹理可能在 resize 时被重建并触发重绑(仅置脏),
            /// 每帧提交一次描述符,保证水面采样的是最新目标
            update();
            FEMaterial::appDynamicState(cmd,pri);
        }
        /// <summary>
        /// 水面参数(浅水色/深水色/波浪)
        /// </summary>
        WaterData&  data()
        {
            return  _params._value;
        }
        /// <summary>
        /// 手动标记参数已修改,下次绘制时上传
        /// </summary>
        void    submit()
        {
            _params.makeDirty();
        }
        /// <summary>
        /// 绑定平面反射纹理(FEScene::planarReflection()->texture())
        /// </summary>
        /// <param name="tex">反射颜色纹理</param>
        void    setReflectionTexture(TexPtr tex)
        {
            if (tex == nullptr)
                tex =   _ctx.device().defaultTexture(DEFAULT_TEX_BLACK);
            _reflectTex =   tex;
            bindTextureTo(_dsets,0,BIND_REFLECT_TEX,_reflectTex);
            /// 立即提交描述符,避免首帧仍采样占位黑纹理
            update();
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
        /// 按帧号累计时间,避免同一帧多次绘制重复累加
        /// </summary>
        void    updateTime()
        {
            const   uint64  frame   =   _ctx.frameIndex();
            if (frame == _lastFrame)
                return;
            _lastFrame  =   frame;
            _time      +=  float(_ctx.deltaTime());
            _params._value._wave.x   =   _time;
            _params.makeDirty();
        }
    protected:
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
        TMaterialParams<WaterData>  _params;
        TexPtr              _reflectTex;                ///< 平面反射纹理
        float               _time           =   0.0f;   ///< 累计时间(秒)
        uint64              _lastFrame      =   ~uint64(0);  ///< 上次更新时间所在帧
    };
}
