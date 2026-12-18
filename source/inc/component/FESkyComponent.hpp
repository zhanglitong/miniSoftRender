#pragma     once

#include    "../FEComponent.hpp"
#include    "../FEMath.hpp"
#include    "../graphic/FEConstUuid.h"
#include    "../graphic/FEDevice.h"
#include    "../graphic/FEShaderDefine.h"
#include    "../node/FENode.hpp"
#include    "../geometry/FEGeometryBox.hpp"
#include    "../material/FEMaterialSky.hpp"
#include    "../graphic/FELightMgr.h"

namespace   FE
{
    /// <summary>
    /// 天空盒组件:实时程序化天空(移植 three.js webgl_shaders_sky 的
    /// Preetham 大气散射模型),不加载任何图片。
    /// 组件的职责:
    ///   1. 持有天空参数(turbidity/rayleigh/mie/luminance/太阳方向...)并写入
    ///      引擎全局 UBO(绑定槽 SB_Global)的 _sky 部分,供 sky 管线实时求值;
    ///   2. 组装天空盒节点(立方体壳 + FEMaterialSky);
    ///   3. 每帧 update() 可自动推进太阳,模拟日升日落。
    /// 用法:
    ///   Component  sky  =   new FESkyComponent(ctx);
    ///   Node       node =   sky->createNode();
    ///   node->addComponent(sky);
    ///   scene->dispatchNodesToSystem({node});
    ///   sky->setSunElevationAzimuth(15.0f, 180.0f);   // 写入 UBO
    /// </summary>
    class   FESkyComponent:public FEComponent
    {
    public:
        /// <summary>
        /// 构造:缓存引擎全局 UBO(绑定槽 SB_Global 的 _sky 段),解析场景主方向光并首次同步到 GPU
        /// </summary>
        /// <param name="ctx">引擎上下文,提供设备与光照管理器</param>
        FESkyComponent(FEContext& ctx)
            :FEComponent(ctx)
        {
            /// 天空参数属于渲染末端,优先级最低、最后执行
            _priority.setPriority(EPriority::EP_Last);
            _priority.setOrder(MaxInt16);
            /// 缓存引擎注册的全局 UBO(由 FEScene::initializeUBO 写入 device cache)
            auto    obj =   ctx.device().queryCache(FEConstUuid::GlobalUBOId);
            _ubo        =   (obj != nullptr) ? obj->as<FEGPUBuffer>() : nullptr;
            /// 解析场景主方向光,随后 apply() 会把太阳同步过去
            resolveSunLight();
            apply();
        }
        /// <summary>
        /// 拷贝构造:复制全部天空参数、云参数和调试开关(UBO 指针与光照指针按浅拷贝共享)
        /// </summary>
        /// <param name="other">被拷贝的天空组件</param>
        FESkyComponent(const FESkyComponent& other)
            :FEComponent(other)
        {
            _value      =   other._value;
            _autoSun    =   other._autoSun;
            _elevation  =   other._elevation;
            _azimuth    =   other._azimuth;
            _elevSpeed  =   other._elevSpeed;
            _cloudCoverage  =   other._cloudCoverage;
            _cloudDensity   =   other._cloudDensity;
            _cloudElevation =   other._cloudElevation;
            _cloudSpeed     =   other._cloudSpeed;
            _ubo        =   other._ubo;
            _sunLight   =   other._sunLight;
            _syncSunLight   =   other._syncSunLight;
            _sunLightIntensity  =   other._sunLightIntensity;
            _sunLightColor      =   other._sunLightColor;
            _darkWhenSunHidden  =   other._darkWhenSunHidden;
            _panelVisible       =   other._panelVisible;
            _skyVisible         =   other._skyVisible;
            _envDirty           =   other._envDirty;
        }
        /// <summary>
        /// 析构:天空组件不持有 GPU 资源所有权,仅负责写入 UBO,无需额外释放
        /// </summary>
        virtual ~FESkyComponent()
        {}
        /// <summary>
        /// 组装天空盒节点:立方体壳(pos+uv)+ FEMaterialSky
        /// 尺寸无关紧要(裁剪空间 z 被强制到远平面),返回节点需加入场景
        /// </summary>
        /// <returns>新建的天空盒节点(未挂入场景,需自行挂载并派发)</returns>
        Node    createNode()
        {
            FEGeometryBox   geo(_ctx);
            /// 天空盒以相机为中心,壳尺寸只影响采样方向,取单位立方体即可
            geo.param()._size   =   float3(2.0f, 2.0f, 2.0f);
            geo.param()._segs   =   uint3(1, 1, 1);

            Mesh    mesh    =   geo.triangular({
                {IS_VERTEX_POS,       FMT_R32G32B32_FLOAT},
                {IS_VERTEX_TEXCOORD0, FMT_R32G32_FLOAT} });

            Node    node    =   new FENode(_ctx);
            node->setMesh(mesh);
            node->setMaterial(new FEMaterialSky(_ctx));
            node->makeDirty();
            node->update();
            return  node;
        }
        /// <summary>
        /// ===== 参数设置(立即写入 SkyUBO) =====
        /// 设置大气浊度(无单位):值越大天空越浑浊偏灰,越小越清透
        /// </summary>
        /// <param name="v">浊度值,典型范围 0~20</param>
        void    setTurbidity(float v)
        {
            _value._params.x    =   v;
            touch();
        }
        /// <summary>
        /// 设置瑞利散射系数(无单位):越大天空越蓝、蓝色饱和度越高
        /// </summary>
        /// <param name="v">瑞利系数,典型范围 0~4</param>
        void    setRayleigh(float v)
        {
            _value._params.y    =   v;
            touch();
        }
        /// <summary>
        /// 设置米氏散射系数(无单位):越大天空越亮、雾感与太阳周围光晕越强
        /// </summary>
        /// <param name="v">米氏系数,典型范围 0~0.1</param>
        void    setMieCoefficient(float v)
        {
            _value._params.z    =   v;
            touch();
        }
        /// <summary>
        /// 设置米氏散射方向性因子(无单位):越接近 1 太阳周围光晕越集中、越锐利
        /// </summary>
        /// <param name="v">方向性因子,范围 0~1,常用 0.8</param>
        void    setMieDirectionalG(float v)
        {
            _value._params.w    =   v;
            touch();
        }
        /// <summary>
        /// 设置天空亮度系数(无单位):整体缩放天空辐亮度,控制曝光前的明暗
        /// </summary>
        /// <param name="v">亮度系数,典型范围 0~1</param>
        void    setLuminance(float v)
        {
            _value._sunDirection.w  =   v;
            touch();
        }
        /// <summary>
        /// ===== 云参数(对齐 three.js SkyMesh 的 uniforms)=====
        /// 云量:0 表示无云(着色器内直接跳过云的计算)
        /// </summary>
        /// <param name="v">云量,范围 0~1,0 为无云</param>
        void    setCloudCoverage(float v)
        {
            _cloudCoverage  =   v;
            _value._cloud.x =   v;
            touch();
        }
        /// <summary>
        /// 云密度:越大云越厚实、越不透明
        /// </summary>
        /// <param name="v">云密度,范围 0~1</param>
        void    setCloudDensity(float v)
        {
            _cloudDensity   =   v;
            _value._cloud.y =   v;
            touch();
        }
        /// <summary>
        /// 云层高度:越大云看起来越低、越靠近地平线
        /// </summary>
        /// <param name="v">云层高度,范围 0~1</param>
        void    setCloudElevation(float v)
        {
            _cloudElevation =   v;
            _value._cloud.z =   v;
            touch();
        }
        /// <summary>
        /// 云速:驱动云流动与翻涌的速度(单位/秒)
        /// </summary>
        /// <param name="v">云动画速度,单位 1/秒(乘到累计时间上驱动噪声采样偏移)</param>
        void    setCloudSpeed(float v)
        {
            _cloudSpeed     =   v;
            _value._anim.z  =   v;
            touch();
        }
        /// <summary>
        /// 设置世界空间"上"方向(归一化后参与太阳可见度门控计算),默认 +Z 朝上
        /// </summary>
        /// <param name="up">上方向向量(世界空间,未归一化也可)</param>
        void    setUp(const float3& up)
        {
            _value._up  =   float4(up.x, up.y, up.z, 0.0f);
            touch();
        }
        /// <summary>
        /// 直接设置太阳方向(世界空间指向太阳的向量),保留原有亮度系数
        /// </summary>
        /// <param name="dir">太阳方向(指向光源,内部按长度归一化)</param>
        void    setSunDirection(const float3& dir)
        {
            _value._sunDirection    =   float4(dir.x, dir.y, dir.z, _value._sunDirection.w);
            touch();
        }
        /// <summary>
        /// 由太阳高度角 / 方位角(角度制)设置太阳方向
        /// 引擎默认 Z 朝上:elevation 0=地平线, 90=天顶(+Z);azimuth 绕 Z 轴(0=+Y, 90=+X)
        /// </summary>
        /// <param name="elevationDeg">太阳高度角(度),范围通常 -90~90</param>
        /// <param name="azimuthDeg">太阳方位角(度),绕 Z 轴,0=+Y,90=+X</param>
        void    setSunElevationAzimuth(float elevationDeg,float azimuthDeg)
        {
            _elevation  =   elevationDeg;
            _azimuth    =   azimuthDeg;
            const float theta   =   elevationDeg * (float(PI) / 180.0f);
            const float phi     =   azimuthDeg   * (float(PI) / 180.0f);
            const float ct      =   cosf(theta);
            const float st      =   sinf(theta);
            /// 高度角映射到 +Z(引擎 up),方位角绕 Z 轴
            setSunDirection(float3(ct * sinf(phi), ct * cosf(phi), st));
        }
        /// <summary>
        /// 自动推进太阳(日升日落):timeScale 单位 度/秒
        /// </summary>
        /// <param name="enable">true 开启自动推进,false 关闭</param>
        /// <param name="elevationStartDeg">起始太阳高度角(度)</param>
        /// <param name="timeScaleDegPerSec">太阳高度角推进速度(度/秒)</param>
        void    setAutoSun(bool enable,float elevationStartDeg = 10.0f,float timeScaleDegPerSec = 6.0f)
        {
            _autoSun    =   enable;
            _elevation  =   elevationStartDeg;
            _elevSpeed  =   timeScaleDegPerSec;
            setSunElevationAzimuth(_elevation, _azimuth);
        }
        /// <summary>
        /// 是否把太阳位置/强度同步为场景主方向光(默认开启)。
        /// 方向直接取太阳方向;颜色按太阳高度角在 -2°~+8° 间平滑衰减,
        /// 地平线以下完全熄灭,实现"天黑模型也黑"。
        /// </summary>
        /// <param name="enable">true 同步太阳到主方向光,false 保持光照不变</param>
        void    setSunAsLight(bool enable)
        {
            _syncSunLight   =   enable;
            if (_syncSunLight)
                syncSunLight();
        }
        /// <summary>
        /// 太阳光白天最大强度系数(默认 1)
        /// </summary>
        /// <param name="intensity">白天光强系数,1.0 为基准亮度</param>
        void    setSunLightIntensity(float intensity)
        {
            _sunLightIntensity  =   intensity;
            syncSunLight();
        }
        /// <summary>
        /// 太阳光白天基准颜色(默认白色)
        /// </summary>
        /// <param name="color">基准光色(线性 RGB,默认 1,1,1)</param>
        void    setSunLightColor(const float3& color)
        {
            _sunLightColor  =   color;
            syncSunLight();
        }
        /// <summary>
        /// 太阳不可见时是否压暗 PBR 环境光(解析天空与 HDR 环境贴图)。
        /// 压暗曲线与太阳方向光一致(-2°~+8° smoothstep),夜间保留约 2% 微光。
        /// 默认开启;关闭后环境光不随太阳高度角变化
        /// </summary>
        /// <param name="enable">true 夜间压暗环境光,false 环境光恒定</param>
        void    setDarkWhenSunHidden(bool enable)
        {
            _darkWhenSunHidden  =   enable;
            touch();
        }
        /// <summary>
        /// 查询当前是否启用"太阳不可见时压暗环境光"
        /// </summary>
        /// <returns>true 表示启用压暗</returns>
        bool    darkWhenSunHidden() const   {   return  _darkWhenSunHidden;    }
        /// <summary>
        /// 查询当前是否启用自动太阳推进(日升日落)
        /// </summary>
        /// <returns>true 表示自动推进</returns>
        bool    isAutoSun() const   {   return  _autoSun;   }
        /// <summary>
        /// 查询太阳高度角(度)
        /// </summary>
        /// <returns>当前太阳高度角</returns>
        float   elevation() const   {   return  _elevation; }
        /// <summary>
        /// 查询太阳方位角(度)
        /// </summary>
        /// <returns>当前太阳方位角</returns>
        float   azimuth() const     {   return  _azimuth;   }
        /// <summary>
        /// 查询自动太阳推进速度(度/秒)
        /// </summary>
        /// <returns>当前速度</returns>
        float   elevationSpeed() const  {   return  _elevSpeed; }
        /// <summary>
        /// 查询是否把太阳同步为主方向光
        /// </summary>
        /// <returns>true 表示同步</returns>
        bool    isSunAsLight() const    {   return  _syncSunLight; }
        /// <summary>
        /// 查询白天最大光强系数
        /// </summary>
        /// <returns>强度系数</returns>
        float   sunLightIntensity() const   {   return  _sunLightIntensity; }
        /// <summary>
        /// 查询白天基准光色
        /// </summary>
        /// <returns>光色</returns>
        const   float3&     sunLightColor() const  {   return  _sunLightColor; }
        /// <summary>
        /// 设置自动太阳推进速度(度/秒)。只有 autoSun=true 时逐帧累加才生效
        /// </summary>
        /// <param name="speedDegPerSec">推进速度</param>
        void    setElevationSpeed(float speedDegPerSec)
        {
            _elevSpeed  =   speedDegPerSec;
        }
        /// <summary>
        /// 控制天空参数调试面板是否显示(宿主/测试通过此接口开关)。
        /// 仅影响调试 UI 的绘制,不影响天空本身与 PBR 的解析天空 IBL
        /// </summary>
        /// <param name="visible">true 显示调试面板,false 隐藏</param>
        void    setPanelVisible(bool visible)
        {
            _panelVisible   =   visible;
        }
        /// <summary>
        /// 查询天空参数调试面板是否显示
        /// </summary>
        /// <returns>true 表示显示</returns>
        bool    panelVisible() const    {   return  _panelVisible;    }
        /// <summary>
        /// 天空盒开关:false 时隐藏天空绘制,并把 SkyUBO 开关置 0,
        /// 使 PBR 的解析天空 IBL(漫反射/镜面)一并停止计算
        /// </summary>
        /// <param name="visible">true 绘制天空并计入 IBL,false 关闭</param>
        void    setSkyVisible(bool visible)
        {
            _skyVisible =   visible;
            touch();
        }
        /// <summary>
        /// 查询天空盒是否可见(含解析天空 IBL 是否计入)
        /// </summary>
        /// <returns>true 表示天空可见</returns>
        bool    skyVisible() const      {   return  _skyVisible;     }
        /// <summary>
        /// 只读访问天空参数块(SkyUBO),用于调试面板读取当前值
        /// </summary>
        /// <returns>天空参数块的常量引用</returns>
        const   UBOSky& sky() const     {   return  _value;    }
        /// <summary>
        /// 读写访问天空参数块(SkyUBO),外部修改后需自行调用 apply 才会生效
        /// </summary>
        /// <returns>天空参数块的可写引用</returns>
        UBOSky&         sky()           {   return  _value;    }
        /// <summary>
        /// 取出并清除"天空外观参数已变化"标记。FEScene 据此立即重烘天空 cubemap;
        /// 云动画时间(update 每帧推进)不置位,由重烘限频负责
        /// </summary>
        /// <returns>true 表示自上次消费后天空外观参数发生变化,需要重烘</returns>
        bool    consumeEnvDirty()
        {
            const   bool    dirty   =   _envDirty;
            _envDirty   =   false;
            return  dirty;
        }
        /// <summary>
        /// 组件每一帧更新:推进云动画时间并写回 UBO;自动模式下同时推进太阳
        /// </summary>
        /// <param name="deltaTm">距上一帧的时间间隔(秒)</param>
        /// <returns>始终 false,表示无需引擎额外传播状态变更</returns>
        virtual bool    update(const real& deltaTm) override
        {
            /// 云动画:每帧累计时间(着色器用它驱动云流动与翻涌)
            _timeAccum      +=  float(deltaTm);
            _value._anim.x  =   _timeAccum;
            if  (_autoSun)
            {
                _elevation  +=  _elevSpeed * float(deltaTm);
                if  (_elevation > 90.0f)
                    _elevation  =   -10.0f;
                /// 内部会 apply(),一并写入上面的云时间
                setSunElevationAzimuth(_elevation, _azimuth);
            }
            else
            {
                apply();
            }
            return  false;
        }
    protected:
        /// <summary>
        /// 天空参数变化:写入 UBO 并置重烘标记(外观参数改变,烘焙 cubemap 需要立即失效)。
        /// update() 每帧推进云时间只调 apply(),不置位——云动画由重烘限频覆盖
        /// </summary>
        void    touch()
        {
            _envDirty   =   true;
            apply();
        }
        /// <summary>
        /// 同步天空参数到 GPU
        /// </summary>
        void    apply()
        {
            /// w 分量作为着色器开关:1=太阳不可见时压暗环境光
            _value._anim.w  =   _darkWhenSunHidden ? 1.0f : 0.0f;
            /// 环境光门控在 CPU 侧统一算好写入 SkyUBO,供所有材质直接消费:
            /// 与主方向光共用同一条 -2°~+8° 曲线,夜间保留约 2% 微光;
            /// 关闭"夜间环境压暗"时恒为 1(环境光不随太阳高度角变化)
            const   float   gate    =   sunGate();
            _value._env.x   =   _darkWhenSunHidden ? (0.02f + 0.98f * gate) : 1.0f;
            _value._env.y   =   _darkWhenSunHidden ? 1.0f : 0.0f;
            _value._env.z   =   _value._sunDirection.w;
            /// w 分量作为天空开关:0 时 PBR 的解析天空 IBL 停止计入
            _value._env.w   =   _skyVisible ? 1.0f : 0.0f;
            if  (_ubo != nullptr)
            {
                /// _sky 位于全局 UBO 起始处,只覆盖天空段(后面的 EngineState 段由其它写入方维护)
                _ubo->update(&_value, sizeof(_value), 0);
            }
            /// 天空参数变化(含太阳方向)后,同步驱动场景主方向光
            syncSunLight();
        }
        /// <summary>
        /// 查找场景主方向光:优先 "main",否则取第一个可见方向光
        /// </summary>
        void    resolveSunLight()
        {
            auto&   lights  =   _ctx.device().lights();
            Light*  main    =   lights.isExist("main");
            if  (main != nullptr && *main != nullptr)
            {
                auto*   dirLight    =   (*main)->as<FELightDir>();
                if  (dirLight != nullptr)
                {
                    _sunLight   =   dirLight;
                    return;
                }
            }
            for (auto& var : lights.data())
            {
                if  (var.second == nullptr)
                    continue;
                if  (var.second->type() != FELight::LT_Dir)
                    continue;
                if  (!var.second->flags().hasFlag(FLAG_VISIBLE))
                    continue;
                _sunLight   =   var.second->as<FELightDir>();
                return;
            }
        }
        /// <summary>
        /// 太阳可见度门控:方向与天顶夹角在 -2°~+8° 之间平滑过渡,
        /// 地平线以下为 0。主方向光与环境光共用此值,保证衰减完全一致
        /// </summary>
        /// <returns>太阳可见度门控系数,0=完全不可见,1=完全可见</returns>
        float   sunGate() const
        {
            const   float3  raw =   float3(_value._sunDirection.x,
                                           _value._sunDirection.y,
                                           _value._sunDirection.z);
            const   float   len =   length(raw);
            if  (len <= 1e-6f)
                return  1.0f;
            const   float3  dir =   raw / len;
            float3  up  =   float3(_value._up.x, _value._up.y, _value._up.z);
            const   float   upLen   =   length(up);
            if  (upLen <= 1e-6f)
                up  =   float3(0.0f, 0.0f, 1.0f);
            else
                up  =   up / upLen;
            const   float   nd  =   dir.x * up.x + dir.y * up.y + dir.z * up.z;
            const   float   lo  =   sinf(-2.0f * float(PI) / 180.0f);
            const   float   hi  =   sinf( 8.0f * float(PI) / 180.0f);
            float   t   =   FE::clamp((nd - lo) / (hi - lo), 0.0f, 1.0f);
            return  t * t * (3.0f - 2.0f * t);
        }
        /// <summary>
        /// 太阳 -> 主方向光:方向直接复用太阳方向(指向光源);
        /// 亮度按太阳仰角在 -2°~+8° 间 smoothstep 过渡,地平线以下为 0。
        /// </summary>
        void    syncSunLight()
        {
            if  (!_syncSunLight || _sunLight == nullptr)
                return;
            auto*   light   =   _sunLight->as<FELightDir>();
            if  (light == nullptr)
                return;
            const   float3  raw =   float3(_value._sunDirection.x,
                                           _value._sunDirection.y,
                                           _value._sunDirection.z);
            const   float   len =   length(raw);
            if  (len <= 1e-6f)
                return;
            light->_dir =   raw / len;
            light->_color   =   _sunLightColor * (sunGate() * _sunLightIntensity);
        }
    protected:
        /// <summary>
        /// 天空参数块(SkyUBO):太阳方向+亮度、大气散射参数、云参数、环境光门控与开关,
        /// 位于全局 UBO 起始处,由 apply() 整体写回 GPU
        /// </summary>
        UBOSky          _value;
        /// <summary>
        /// 引擎全局 UBO(FEConstUuid::GlobalUBOId);nullptr 表示尚未注册,此时参数只留在 CPU 侧
        /// </summary>
        GPUBuffer       _ubo        =   nullptr;
        /// <summary>
        /// 同步目标:场景主方向光(由 resolveSunLight 解析)
        /// </summary>
        Light           _sunLight   =   nullptr;
        /// <summary>
        /// 是否把太阳同步为主方向光(默认开启)
        /// </summary>
        bool            _syncSunLight       =   true;
        /// <summary>
        /// 白天最大光强系数
        /// </summary>
        float           _sunLightIntensity  =   1.0f;
        /// <summary>
        /// 白天基准光色
        /// </summary>
        float3          _sunLightColor      =   float3(1.0f,1.0f,1.0f);
        /// <summary>
        /// 太阳不可见时压暗 PBR 环境光(默认开启,夜间保留约 2% 微光)
        /// </summary>
        bool            _darkWhenSunHidden  =   true;
        /// <summary>
        /// 是否自动推进太阳(日升日落),默认关闭
        /// </summary>
        bool            _autoSun    =   false;
        /// <summary>
        /// 太阳高度角(度):0=地平线,90=天顶(+Z),自动模式下逐帧累加
        /// </summary>
        float           _elevation  =   10.0f;
        /// <summary>
        /// 太阳方位角(度):绕 Z 轴,0=+Y,90=+X
        /// </summary>
        float           _azimuth    =   180.0f;
        /// <summary>
        /// 自动模式太阳推进速度(度/秒),默认 6 度/秒
        /// </summary>
        float           _elevSpeed  =   6.0f;
        /// <summary>
        /// 云量(0~1):0 表示无云,着色器直接跳过云计算;默认值取自 three.js webgpu_sky 示例面板
        /// </summary>
        float           _cloudCoverage  =   0.4f;
        /// <summary>
        /// 云密度(0~1):越大云越厚实、越不透明,默认 0.4
        /// </summary>
        float           _cloudDensity   =   0.4f;
        /// <summary>
        /// 云层高度(0~1):越大云层看起来越低、越靠近地平线,默认 0.5
        /// </summary>
        float           _cloudElevation =   0.5f;
        /// <summary>
        /// 云流动速度(1/秒,乘到累计动画时间上),默认 0.00002
        /// </summary>
        float           _cloudSpeed     =   0.00002f;
        /// <summary>
        /// 云动画累计时间(秒)
        /// </summary>
        float           _timeAccum      =   0.0f;
        /// <summary>
        /// 调试面板显隐(默认显示,供宿主/测试通过 setPanelVisible 控制)
        /// </summary>
        bool            _panelVisible   =   true;
        /// <summary>
        /// 天空盒开关(默认开启),false 时天空不绘制且解析天空 IBL 不计入
        /// </summary>
        bool            _skyVisible     =   true;
        /// <summary>
        /// 天空外观参数已变化,需要重烘环境 cubemap(由 FEScene 消费)
        /// </summary>
        bool            _envDirty       =   true;
    };
}
