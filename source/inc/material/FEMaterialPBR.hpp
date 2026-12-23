#pragma     once

#include    "../graphic/FEConstUuid.h"
#include    "../graphic/FEDevice.h"
#include    "../graphic/FEEnvironment.hpp"
#include    "../graphic/FETextureSys.hpp"
#include    "../FELog.hpp"
#include    "FEMaterial.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEMaterialPBR,"{C253DF90-EA68-44D6-9558-68D244EE0066}");
    /// <summary>
    /// PBR 贴图参数,对应 shader.frag 中的 PBRParamBlock。
    /// 参数不再是独立 UBO:同类型材质共用一块 storage buffer(binding 11),
    /// 着色器按实例 matId 作数组下标取本实例的这一份,因此本结构的 sizeof
    /// 必须等于管线 XML materials 段声明的 stride。
    /// 必须使用纯标量成员:std430 下偏移为 0/4/8/12,与 C++ 紧凑布局一致。
    /// 早期实现把这些参数放进 PBRData._reserver*:PBRData 在 C++ 下是紧凑布局
    /// (glm::vec4 对齐为 4,结构共 128 字节),而 GLSL 的 std140 会把其中的嵌套
    /// 结构体对齐到 16 字节,_reserver* 实际落在 144 之后;而 UBO 只有 128 字节,
    /// 着色器读取越界恒为 0,导致贴图标志/强度全部失效。
    /// </summary>
    struct  PBRParams
    {
        /// <summary>
        /// 贴图存在标志位(见 PBRTexFlag)
        /// </summary>
        uint    _flags;
        /// <summary>
        /// 法线贴图强度
        /// </summary>
        float   _normalScale;
        /// <summary>
        /// AO 强度
        /// </summary>
        float   _occlusionStrength;
        /// <summary>
        /// 自发光强度
        /// </summary>
        float   _emissiveStrength;
        /// <summary>
        /// ===== KHR 材质扩展参数(尾部追加,前 4 字段偏移不变,兼容旧数据)=====
        /// KHR_materials_transmission 透射因子(>0 时材质走 blend 管线,shader 中漫反射衰减)
        /// </summary>
        float   _transmissionFactor;
        /// <summary>
        /// KHR_materials_clearcoat 清漆强度与粗糙度
        /// </summary>
        float   _clearcoatStrength;
        float   _clearcoatRoughness;
        /// <summary>
        /// KHR_materials_iridescence 虹彩参数(强度/IOR/薄膜厚度范围)
        /// </summary>
        float   _iriFactor;
        float   _iriIor;
        float   _iriTmin;
        float   _iriTmax;
        /// <summary>
        /// AO 采样所用 UV 集(>0.5 表示用 TEXCOORD_1,对应 glTF occlusionTexture.texCoord)
        /// </summary>
        float   _aoTexCoord;
        /// <summary>
        /// ===== KHR_texture_transform(UV 变换,尾部追加)=====
        /// 6 类贴图各一套 2x2 矩阵 + 平移,每槽 8 floats:
        /// [m00,m01,m10,m11,ox,oy,0,0],与 shader 侧 vec4 _pbrUvTr[12] 逐字节一致
        /// (std140 下 vec4 数组从偏移 48 开始、元素步长 16 字节;前 12 标量占 48 字节;
        /// 槽序 0~5 = baseColor/mr/normal/ao/emissive/iriThickness,同 PBRTexSlot)
        /// </summary>
        float   _uvTransform[6 * 8];
        /// <summary>
        /// ===== KHR_materials_volume(尾部追加;2 个 vec4,保持总尺寸为 16 字节
        /// 倍数——WGSL uniform 结构尺寸必须 16 对齐,std140 vec4 数组天然对齐)=====
        /// [0]: x=thickness 折射厚度(米,0=薄壁无偏移),yzw=attenuationColor 吸收色 RGB
        /// [1]: x=attenuationDistance 吸收距离(<=0 视为无穷大=不吸收),yzw 保留
        /// 与 shader 侧 vec4 _pbrVolume[2] 逐字节一致(偏移 240/256)
        /// </summary>
        float   _volume[2 * 4];
        /// <summary>
        /// ===== 纹理描述符索引(尾部追加;descriptor index 模式)=====
        /// 六个可编辑贴图槽在全局纹理描述符数组中的下标(FETextureTable 分配),
        /// 0 表示未登记,着色器按 0 号槽位(默认白图)取样。
        /// 槽序同 PBRTexSlot:baseColor/mr/normal/ao/emissive/iriThickness
        /// </summary>
        uint    _texHandle[6];
        /// <summary>
        /// 对齐填充:std430 下数组元素步长必须是 16 的倍数,
        /// 6 个 uint(24 字节)后补 8 字节使本结构步长保持 16 对齐
        /// </summary>
        uint    _texPad[2];
        /// <summary>
        /// ===== 基础 PBR 因子(尾部追加)=====
        /// 原先单独占用 binding 4 的 PBRData UBO,现统一并入本参数表:
        /// 同一材质类型的所有实例共用一块 storage buffer,按实例 matId 取参,
        /// 不再为每个材质额外分配一个常量缓冲。
        /// 字段名与类型沿用原 PBRData,外部读取代码(data()._value._diffuse 等)无需改动。
        /// 基色因子 rgba
        /// </summary>
        float4  _diffuse;
        /// <summary>
        /// 自发光因子 rgb + 强度占位 w
        /// </summary>
        float4  _emissive;
        /// <summary>
        /// 高光因子 rgb + 保留 w
        /// </summary>
        float4  _spacular;
        /// <summary>
        /// 粗糙度
        /// </summary>
        float   _roughness;
        /// <summary>
        /// 金属度
        /// </summary>
        float   _metallic;
        /// <summary>
        /// 对齐填充:保持单实例步长为 16 的倍数(368 字节)
        /// </summary>
        float   _pbrPad[2];
        /// <summary>
        /// 构造:贴图标志清零,各强度取默认值,UV 变换置单位矩阵,体积参数置零
        /// </summary>
        PBRParams()
            :_flags(0)
            ,_normalScale(1.0f)
            ,_occlusionStrength(1.0f)
            ,_emissiveStrength(1.0f)
            ,_transmissionFactor(0.0f)
            ,_clearcoatStrength(0.0f)
            ,_clearcoatRoughness(0.0f)
            ,_iriFactor(0.0f)
            ,_iriIor(1.3f)
            ,_iriTmin(100.0f)
            ,_iriTmax(400.0f)
            ,_aoTexCoord(0.0f)
        {
            /// 默认单位变换(无 UV 变换)
            for (uint slot = 0; slot < 6; ++slot)
                setUvIdentity(slot);
            /// 默认无体积(薄壁、不吸收)
            for (uint i = 0; i < 8; ++i)
                _volume[i] = 0.0f;
            /// 纹理描述符索引默认无效:0 号槽位由设备预留为默认白图
            for (uint i = 0; i < 6; ++i)
                _texHandle[i]   =   0;
            for (uint i = 0; i < 2; ++i)
                _texPad[i]      =   0;
            /// 基础 PBR 因子默认值与并入前的 PBRData 完全一致,保证画面不变
            _diffuse    =   float4(1.0f,0.0f,0.0f,1.0f);
            _emissive   =   float4(0.1f,0.1f,0.1f,1.0f);
            _spacular   =   float4(0.1f,0.1f,0.1f,1.0f);
            _roughness  =   0.5f;
            _metallic   =   0.5f;
            for (uint i = 0; i < 2; ++i)
                _pbrPad[i]  =   0.0f;
        }
        /// <summary>
        /// 把某贴图槽位的变换重置为单位矩阵
        /// </summary>
        /// <param name="slot">贴图槽位(PBRTexSlot)</param>
        void    setUvIdentity(uint slot)
        {
            float*  p   =   _uvTransform + slot * 8;
            p[0] = 1.0f; p[1] = 0.0f; p[2] = 0.0f; p[3] = 1.0f;
            p[4] = 0.0f; p[5] = 0.0f; p[6] = 0.0f; p[7] = 0.0f;
        }
    };
    /// <summary>
    /// PBR(金属度-粗糙度工作流)材质,支持 glTF 规范的全套贴图:
    ///   baseColor / metallicRoughness / normal / occlusion / emissive
    /// 贴图绑定到描述符 binding 6~10(与 pbr/shader.frag 中 layout(binding=N) 一致):
    ///   6=baseColor  7=metallicRoughness  8=normal  9=occlusion  10=emissive
    /// 未显式设置的贴图槽位使用 1x1 默认纹理(不影响 baseColor/roughness/metallic
    /// 的因子取值;法线为平面法线;AO=1;自发光=0)。
    /// 贴图存在标志与法线缩放/AO 强度/自发光强度等参数放进材质类型共享的参数表
    /// (binding 11 的 storage buffer,按实例 matId 索引),避免复用 PBRData._reserver*
    /// 造成的 std140 布局错位,也避免每个实例各持一份参数 UBO。
    /// 基础 PBR 因子(基色/自发光/高光/粗糙度/金属度)同样并入该参数表,
    /// 不再单独占用 binding 4 的 PBRData UBO,材质参数只有一条下发通路。
    /// 六个贴图槽同时记录纹理描述符索引,着色器按索引从全局描述符数组采样。
    /// </summary>
    class   FE_API  FEMaterialPBR:public FEMaterial
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEMaterialPBR)
        /// <summary>
        /// 贴图存在标志位,与 pbr/shader.frag 中的 PBR_TEX_* 宏一致
        /// </summary>
        enum    PBRTexFlag : uint
        {
            /// <summary>
            /// 基础色贴图存在
            /// </summary>
            PBR_TEX_BASECOLOR      =   0x00000001u,
            /// <summary>
            /// 金属度-粗糙度贴图存在
            /// </summary>
            PBR_TEX_METALLICROUGH  =   0x00000002u,
            /// <summary>
            /// 法线贴图存在
            /// </summary>
            PBR_TEX_NORMAL         =   0x00000004u,
            /// <summary>
            /// AO 贴图存在
            /// </summary>
            PBR_TEX_OCCLUSION      =   0x00000008u,
            /// <summary>
            /// 自发光贴图存在
            /// </summary>
            PBR_TEX_EMISSIVE       =   0x00000010u,
            /// <summary>
            /// 环境贴图存在
            /// </summary>
            PBR_TEX_ENVIRONMENT    =   0x00000020u,
            /// <summary>
            /// 虹彩薄膜厚度贴图(KHR_materials_iridescence iridescenceThicknessTexture)
            /// </summary>
            PBR_TEX_IRITHICKNESS   =   0x00000040u,
            /// <summary>
            /// 卡片几何(树叶/纸片):片元着色器忽略顶点法线,改用屏幕空间
            /// 导数求出的几何面法线。树叶网格的顶点法线常是整片树冠的平滑法线,
            /// 与叶片真实朝向偏差很大,直接参与 PBR 会让掠射角整片叶子变成
            /// 天空环境的白色镜面反射
            /// </summary>
            PBR_TEX_FLATNORMAL     =   0x00000080u,
        };
        /// <summary>
        /// 贴图描述符绑定号,须与 shader 中 layout(binding=N) 严格一致
        /// (WGSL 侧:12/13 为 cubemap,采样器挪到 14,由已绑定纹理自动合成)
        /// </summary>
        enum    PBRTexBinding : uint16
        {
            /// <summary>
            /// 基础色贴图
            /// </summary>
            BIND_BASECOLOR         =   6,
            /// <summary>
            /// 金属度-粗糙度贴图
            /// </summary>
            BIND_METALLICROUGH     =   7,
            /// <summary>
            /// 法线贴图
            /// </summary>
            BIND_NORMAL            =   8,
            /// <summary>
            /// AO 贴图
            /// </summary>
            BIND_OCCLUSION         =   9,
            /// <summary>
            /// 自发光贴图
            /// </summary>
            BIND_EMISSIVE          =   10,
            /// <summary>
            /// PBR 贴图参数 UBO
            /// </summary>
            BIND_TEX_PARAMS        =   11,
            /// <summary>
            /// 镜面环境 cubemap
            /// </summary>
            BIND_ENVIRONMENT       =   12,
            /// <summary>
            /// 漫反射辐照度 cubemap
            /// </summary>
            BIND_IRRADIANCE        =   13,
            /// <summary>
            /// IBL split-sum BRDF 积分 LUT(WGSL 侧 14 为统一 sampler,此槽与 GLSL 一致)
            /// </summary>
            BIND_BRDF_LUT          =   15,
            /// <summary>
            /// 虹彩薄膜厚度贴图(G 通道;WGSL 复用 14 的统一 sampler)
            /// </summary>
            BIND_IRI_THICKNESS     =   16,
            /// <summary>
            /// transmission 场景折射纹理(不透明场景预渲染结果,屏幕空间采样)
            /// </summary>
            BIND_SCENE_TEX         =   17,
        };
        /// <summary>
        /// UV 变换槽位(KHR_texture_transform per-texture),
        /// 与 PBRParams::_uvTransform 的 8-float 分组一一对应
        /// </summary>
        enum    PBRTexSlot : uint
        {
            /// <summary>
            /// 基础色贴图槽
            /// </summary>
            SLOT_BASECOLOR      =   0,
            /// <summary>
            /// 金属度-粗糙度贴图槽
            /// </summary>
            SLOT_METALLICROUGH  =   1,
            /// <summary>
            /// 法线贴图槽
            /// </summary>
            SLOT_NORMAL         =   2,
            /// <summary>
            /// AO 贴图槽
            /// </summary>
            SLOT_OCCLUSION      =   3,
            /// <summary>
            /// 自发光贴图槽
            /// </summary>
            SLOT_EMISSIVE       =   4,
            /// <summary>
            /// 虹彩薄膜厚度贴图(iridescenceThicknessTexture)
            /// </summary>
            SLOT_IRITHICKNESS   =   5,
        };
    public:
        /// <summary>
        /// 以渲染上下文构造 PBR 材质:初始化管线、默认贴图与灯光通知
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <param name="pipelinePrefix">管线前缀(默认 "pbr")</param>
        FEMaterialPBR(FEContext& ctx,const String& pipelinePrefix = "pbr")
            :FEMaterial(ctx)
            ,_texParams(ctx)
            ,_pipelinePrefix(pipelinePrefix)
        {
            setup(_pipelinePrefix);
            autoAttach();

            auto    lightSBO    =   ctx.device().queryCache(FEConstUuid::LightsId);

            /// 默认强度(标志位默认 0,即无贴图)
            _texParams._value._flags    =   0;
            setNormalScale(1.0f);
            setOcclusionStrength(1.0f);
            setEmissiveStrength(1.0f);
            _texParams.update();

            /// 创建并绑定默认贴图(未设置时的安全占位,采样结果等价于"无贴图")
            _baseColorMap       =   _ctx.device().defaultTexture(DEFAULT_TEX_WHITE);
            _mrMap              =   _ctx.device().defaultTexture(DEFAULT_TEX_WHITE);        /// G=roughness=1,B=metallic=1 → 取因子值
            _normalMap          =   _ctx.device().defaultTexture(DEFAULT_TEX_NORMAL);       /// 平面法线(0,0,1)
            _occlusionMap       =   _ctx.device().defaultTexture(DEFAULT_TEX_WHITE);        /// AO=1
            _emissiveMap        =   _ctx.device().defaultTexture(DEFAULT_TEX_BLACK);        /// 自发光=0
            _environmentMap     =   _ctx.device().defaultTexture(DEFAULT_TEX_BLACK_CUBE);   /// 默认黑环境(标志位默认关)
            _irradianceMap      =   _environmentMap;
            /// 默认 BRDF LUT:R=1/G=0 → F*1+0 = F,与未挂 LUT 的旧行为一致
            _brdfLUT            =   _ctx.device().defaultTexture(DEFAULT_TEX_BRDF);
            /// 默认虹彩厚度贴图:G=1(标志位默认关,仅作占位;置位时等效厚度取 tmax)
            _iriThicknessMap    =   _ctx.device().defaultTexture(DEFAULT_TEX_WHITE);
            /// 默认场景折射纹理:1x1 白(占位,由 FEScene 创建场景后挂真纹理)
            _sceneTexMap        =   _ctx.device().defaultTexture(DEFAULT_TEX_WHITE);
            /// 占位白图(不透明材质专用,永不被替换;见 _sceneTexWhite 注释)
            _sceneTexWhite      =   _sceneTexMap;
            _shadowMap          =   _ctx.device().defaultTexture(DEFAULT_TEX_SHADOW_ARRAY);
            /// 全局内建环境(若已就绪):默认直接引用,免去逐材质注入;
            /// 环境稍后才就绪时,由下面的环境通知回调自动切换
            FEEnvironment&  builtinEnv  =   ctx.environment();
            if (builtinEnv.ready())
            {
                _environmentMap =   builtinEnv.environment();
                _irradianceMap  =   builtinEnv.irradiance();
                if (builtinEnv.brdfLUT() != nullptr)
                    _brdfLUT    =   builtinEnv.brdfLUT();
                setTexFlag(PBR_TEX_ENVIRONMENT,true);
                _texParams.update();
            }
            bindResources();

            /// 注册到灯光对象的通知链:需与主线程派发互斥,并记录指针供析构注销
            FEMutex::ScopeLock  lock(ctx.device().gpuMutex());
            _lightNotify    =   lightSBO->as<FENotify>();
            _lightNotify->notify()  +=  {this,[this](Object object)
            {
                if (object->flags().hasFlag(FLAG_NEEDS_UPDATE))
                {
                    bind(0,SB_Light,{object});
                }
            }};
            /// 内建环境变更通知:未显式指定环境贴图的材质跟随更新;
            /// 内建环境优先于场景烘焙天空,setSkyEnvironment 内部负责去重与绑定
            _envNotify  =   &builtinEnv;
            _envNotify->notify()    +=  {this,[this](Object)
            {
                if (_envUserSet)
                    return;
                FEEnvironment&  env =   _ctx.environment();
                if (!env.ready())
                    return;
                setSkyEnvironment(env.environment(),env.irradiance());
                if (env.brdfLUT() != nullptr && _brdfLUT != env.brdfLUT())
                    setBRDFLUT(env.brdfLUT());
            }};
            update();
        }

        /// <summary>
        /// 拷贝构造:复制 PBR 参数与全部贴图引用并重新绑定
        /// </summary>
        /// <param name="other">源材质</param>
        FEMaterialPBR(const FEMaterialPBR& other)
            :FEMaterial(other)
            ,_texParams(other._ctx)
            ,_pipelinePrefix(other._pipelinePrefix)
            ,_doubleSided(other._doubleSided)
            ,_alphaBlend(other._alphaBlend)
        {
            _texParams._value   =   other._texParams._value;
            /// 参数落到本实例自己的槽位(matId 由基类拷贝构造新申请)
            bindTypeParams();

            _baseColorMap    =   other._baseColorMap;
            _mrMap           =   other._mrMap;
            _normalMap       =   other._normalMap;
            _occlusionMap    =   other._occlusionMap;
            _emissiveMap     =   other._emissiveMap;
            _environmentMap  =   other._environmentMap;
            _irradianceMap   =   other._irradianceMap;
            _envUserSet      =   other._envUserSet;
            _brdfLUT         =   other._brdfLUT;
            _iriThicknessMap =   other._iriThicknessMap;
            _sceneTexMap     =   other._sceneTexMap;
            _sceneTexWhite   =   other._sceneTexWhite;
            _shadowMap       =   other._shadowMap;
            if (_shadowMap == nullptr)
                _shadowMap  =   _ctx.device().defaultTexture(DEFAULT_TEX_SHADOW_ARRAY);
            _hasRealSceneTex =   other._hasRealSceneTex;
            _autoSceneTex    =   other._autoSceneTex;
            bindAllTextures();
            /// 纹理句柄按引用计数共享:拷贝出的实例重新取一次描述符索引
            refreshTextureRefs();
            update();
        }
        /// <summary>
        /// 析构:注销灯光通知并持锁释放 GPU 资源与贴图引用
        /// </summary>
        virtual ~FEMaterialPBR()
        {
            FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
            /// 注销灯光通知,避免通知链里残留悬空 this
            if (_lightNotify != nullptr)
            {
                _lightNotify->notify()  -=  this;
                _lightNotify    =   nullptr;
            }
            /// 注销内建环境通知,避免通知链里残留悬空 this
            if (_envNotify != nullptr)
            {
                _envNotify->notify()    -=  this;
                _envNotify  =   nullptr;
            }
            /// 成员析构发生在本体之后,这里持锁把 GPU 资源显式释放掉
            /// (材质参数只有参数表一条下发通路,本类不再持有独立常量缓冲)
            /// 退订参数表缓冲的重建通知,避免缓冲扩容时回调到已析构的 this
            if (_matType != nullptr)
            {
                GPUBuffer   params  =   _matType->paramBuffer();
                if (params != nullptr)
                    params->notify()    -=  this;
            }
            _baseColorMap   =   nullptr;
            /// 归还纹理句柄:同纹理按引用计数共享,引用归零后句柄才失效
            for (uint i = 0; i < 6; ++i)
            {
                if (_texSlots[i]._slot != 0)
                    _ctx.textureTable().release(_texSlots[i]);
                _texSlots[i]    =   TexsSlot{};
                _texParams._value._texHandle[i] =   0;
            }
            _mrMap           =   nullptr;
            _normalMap       =   nullptr;
            _occlusionMap    =   nullptr;
            _emissiveMap     =   nullptr;
            _environmentMap  =   nullptr;
            _irradianceMap   =   nullptr;
            _brdfLUT         =   nullptr;
            _iriThicknessMap =   nullptr;
            _sceneTexMap     =   nullptr;
            _sceneTexWhite   =   nullptr;
            _shadowMap       =   nullptr;
        }

        /// <summary>
        /// ===== 贴图设置接口 =====
        /// </summary>
        /// <summary>
        /// 设置基础色贴图,并更新贴图标志与描述符绑定
        /// </summary>
        /// <param name="tex">基础色贴图,传 nullptr 恢复默认白图</param>
        inline  void    setBaseColorMap(TexPtr tex)
        {
            TexPtr  old             =   _baseColorMap;
            _baseColorMap = (tex != nullptr) ? tex : _ctx.device().defaultTexture(DEFAULT_TEX_WHITE);
            if (old.get() != _baseColorMap.get())
                unwatchTexture(old.get());
            setTexFlag(PBR_TEX_BASECOLOR, tex != nullptr);
            bindTexture(0,BIND_BASECOLOR,_baseColorMap);
            refreshTextureRefs();
            _texParams.update(); update();
        }
        /// <summary>
        /// 设置金属度-粗糙度贴图,并更新贴图标志与描述符绑定
        /// </summary>
        /// <param name="tex">MR 贴图(G=粗糙度,B=金属度),传 nullptr 恢复默认白图</param>
        inline  void    setMetallicRoughnessMap(TexPtr tex)
        {
            TexPtr  old     =   _mrMap;
            _mrMap = (tex != nullptr) ? tex : _ctx.device().defaultTexture(DEFAULT_TEX_WHITE);
            if (old.get() != _mrMap.get())
                unwatchTexture(old.get());
            setTexFlag(PBR_TEX_METALLICROUGH, tex != nullptr);
            bindTexture(0,BIND_METALLICROUGH,_mrMap);
            refreshTextureRefs();
            _texParams.update(); update();
        }
        /// <summary>
        /// 设置法线贴图,并更新贴图标志与描述符绑定
        /// </summary>
        /// <param name="tex">法线贴图,传 nullptr 恢复默认平面法线</param>
        inline  void    setNormalMap(TexPtr tex)
        {
            TexPtr  old     =   _normalMap;
            _normalMap = (tex != nullptr) ? tex : _ctx.device().defaultTexture(DEFAULT_TEX_NORMAL);
            if (old.get() != _normalMap.get())
                unwatchTexture(old.get());
            setTexFlag(PBR_TEX_NORMAL, tex != nullptr);
            bindTexture(0,BIND_NORMAL,_normalMap);
            refreshTextureRefs();
            _texParams.update(); update();
        }
        /// <summary>
        /// 设置 AO 贴图,并更新贴图标志与描述符绑定
        /// </summary>
        /// <param name="tex">AO 贴图,传 nullptr 恢复默认白图(AO=1)</param>
        inline  void    setOcclusionMap(TexPtr tex)
        {
            TexPtr  old     =   _occlusionMap;
            _occlusionMap = (tex != nullptr) ? tex : _ctx.device().defaultTexture(DEFAULT_TEX_WHITE);
            if (old.get() != _occlusionMap.get())
                unwatchTexture(old.get());
            setTexFlag(PBR_TEX_OCCLUSION, tex != nullptr);
            bindTexture(0,BIND_OCCLUSION,_occlusionMap);
            refreshTextureRefs();
            _texParams.update(); update();
        }
        /// <summary>
        /// 设置自发光贴图,并更新贴图标志与描述符绑定
        /// </summary>
        /// <param name="tex">自发光贴图,传 nullptr 恢复默认黑图(自发光=0)</param>
        inline  void    setEmissiveMap(TexPtr tex)
        {
            TexPtr  old     =   _emissiveMap;
            _emissiveMap = (tex != nullptr) ? tex : _ctx.device().defaultTexture(DEFAULT_TEX_BLACK);
            if (old.get() != _emissiveMap.get())
                unwatchTexture(old.get());
            setTexFlag(PBR_TEX_EMISSIVE, tex != nullptr);
            bindTexture(0,BIND_EMISSIVE,_emissiveMap);
            refreshTextureRefs();
            _texParams.update(); update();
        }
        /// <summary>
        /// 设置环境贴图(cubemap,用于 IBL):
        ///   env         镜面预滤波 cubemap(带 mip 链,按 roughness 采样)
        ///   irradiance  漫反射辐照度 cubemap(可选,缺省复用 env —— 行为与旧版
        ///               "最低 mip 近似 irradiance" 兼容;建议传入
        ///               FETextureHelper::createIrradianceCube 的球谐预卷积结果)
        /// </summary>
        /// <param name="tex">镜面预滤波 cubemap,传 nullptr 恢复默认黑环境</param>
        /// <param name="irradiance">漫反射辐照度 cubemap,缺省复用 tex</param>
        inline  void    setEnvironmentMap(TexPtr tex,TexPtr irradiance = nullptr)
        {
            TexPtr  oldEnv  =   _environmentMap;
            TexPtr  oldIrr  =   _irradianceMap;
            _environmentMap = (tex != nullptr) ? tex : _ctx.device().defaultTexture(DEFAULT_TEX_BLACK_CUBE);
            _irradianceMap  = (irradiance != nullptr) ? irradiance : _environmentMap;
            /// 用户显式挂接环境贴图后,不再被场景烘焙的天空环境覆盖
            _envUserSet     = (tex != nullptr);
            if (oldEnv.get() != _environmentMap.get())
                unwatchTexture(oldEnv.get());
            if (oldIrr.get() != _irradianceMap.get())
                unwatchTexture(oldIrr.get());
            setTexFlag(PBR_TEX_ENVIRONMENT, tex != nullptr);
            bindTexture(0,BIND_ENVIRONMENT,_environmentMap);
            bindTexture(0,BIND_IRRADIANCE,_irradianceMap);
            _texParams.update(); update();
        }
        /// <summary>
        /// 场景烘焙的天空环境贴图(由 FEScene 在重烘后统一分发):
        /// 仅在用户未显式 setEnvironmentMap 时生效。烘焙贴图是线性 HDR
        /// (已乘曝光与天空开关),与解析天空 IBL 同量级,PBR 只需采样,不再逐像素求值。
        /// 各 pass 变体与主管线共享同一套 PBR 贴图槽位(binding 10~17),
        /// 环境贴图照常下发
        /// </summary>
        /// <param name="tex">烘焙得到的镜面环境 cubemap</param>
        /// <param name="irradiance">烘焙得到的漫反射辐照度 cubemap,缺省复用 tex</param>
        virtual inline  void    setSkyEnvironment(TexPtr tex,TexPtr irradiance = nullptr)
        {
            if (_envUserSet)
                return;
            TexPtr  irr =   (irradiance != nullptr) ? irradiance : tex;
            /// 已生效时直接返回:重烘每帧都会调用,避免重复绑定描述符
            if (_environmentMap == tex && _irradianceMap == irr
                && (_texParams._value._flags & PBR_TEX_ENVIRONMENT) != 0u)
                return;
            TexPtr  oldEnv  =   _environmentMap;
            TexPtr  oldIrr  =   _irradianceMap;
            _environmentMap = tex;
            _irradianceMap  = irr;
            if (oldEnv.get() != _environmentMap.get())
                unwatchTexture(oldEnv.get());
            if (oldIrr.get() != _irradianceMap.get())
                unwatchTexture(oldIrr.get());
            setTexFlag(PBR_TEX_ENVIRONMENT, tex != nullptr);
            bindTexture(0,BIND_ENVIRONMENT,_environmentMap);
            bindTexture(0,BIND_IRRADIANCE,_irradianceMap);
            _texParams.update(); update();
        }
        /// <summary>
        /// 单独设置漫反射辐照度 cubemap(球谐预卷积结果)
        /// </summary>
        /// <param name="tex">辐照度 cubemap,传 nullptr 复用当前环境贴图</param>
        inline  void    setIrradianceMap(TexPtr tex)
        {
            TexPtr  old     =   _irradianceMap;
            _irradianceMap  =   (tex != nullptr) ? tex : _environmentMap;
            if (old.get() != _irradianceMap.get())
                unwatchTexture(old.get());
            bindTexture(0,BIND_IRRADIANCE,_irradianceMap);
            update();
        }
        /// <summary>
        /// 获取当前环境贴图
        /// </summary>
        inline  TexPtr  environmentMap() const
        {
            return  _environmentMap;
        }
        /// <summary>
        /// 获取当前漫反射辐照度贴图
        /// </summary>
        inline  TexPtr  irradianceMap() const
        {
            return  _irradianceMap;
        }
        /// <summary>
        /// 设置 IBL split-sum BRDF 积分 LUT(FETextureHelper::createBRDFLUT 生成,
        /// 全局一份共享给所有 PBR 材质即可;缺省为 (1,0) 常量纹理,行为同旧版 F*prefiltered)
        /// </summary>
        /// <param name="tex">BRDF 积分 LUT 纹理,传 nullptr 恢复默认常量纹理</param>
        inline  void    setBRDFLUT(TexPtr tex)
        {
            TexPtr  old     =   _brdfLUT;
            _brdfLUT    = (tex != nullptr) ? tex : _ctx.device().defaultTexture(DEFAULT_TEX_BRDF);
            if (old.get() != _brdfLUT.get())
                unwatchTexture(old.get());
            bindTexture(0,BIND_BRDF_LUT,_brdfLUT);
            update();
        }
        /// <summary>
        /// 设置虹彩薄膜厚度贴图(KHR_materials_iridescence iridescenceThicknessTexture,
        /// G 通道在 [thicknessMin,thicknessMax] 内插值;缺省 G=1 占位,标志位关闭时
        /// shader 取厚度范围中值,不采样贴图)
        /// </summary>
        /// <param name="tex">虹彩厚度贴图,传 nullptr 恢复默认白图</param>
        inline  void    setIriThicknessMap(TexPtr tex)
        {
            TexPtr  old     =   _iriThicknessMap;
            _iriThicknessMap = (tex != nullptr) ? tex : _ctx.device().defaultTexture(DEFAULT_TEX_WHITE);
            if (old.get() != _iriThicknessMap.get())
                unwatchTexture(old.get());
            setTexFlag(PBR_TEX_IRITHICKNESS, tex != nullptr);
            bindTexture(0,BIND_IRI_THICKNESS,_iriThicknessMap);
            refreshTextureRefs();
            _texParams.update(); update();
        }

        /// <summary>
        /// ===== 标量参数 =====
        /// </summary>
        /// <summary>
        /// 设置法线贴图强度
        /// </summary>
        /// <param name="s">强度系数(1 为原始强度)</param>
        inline  void    setNormalScale(float s)
        {
            _texParams._value._normalScale  =   s;
            _texParams.update();
        }
        /// <summary>
        /// 设置 AO 强度
        /// </summary>
        /// <param name="s">AO 强度(0~1,1 为贴图原始效果)</param>
        inline  void    setOcclusionStrength(float s)
        {
            _texParams._value._occlusionStrength    =   s;
            _texParams.update();
        }
        /// <summary>
        /// 设置自发光强度
        /// </summary>
        /// <param name="s">自发光强度系数</param>
        inline  void    setEmissiveStrength(float s)
        {
            _texParams._value._emissiveStrength     =   s;
            _texParams.update();
        }

        /// <summary>
        /// ===== KHR 材质扩展参数(对应 shader.frag 的 PBRParamBlock 扩展字段)=====
        /// KHR_materials_clearcoat 清漆层
        /// </summary>
        /// <param name="strength">清漆强度</param>
        /// <param name="roughness">清漆粗糙度</param>
        inline  void    setClearcoat(float strength,float roughness)
        {
            _texParams._value._clearcoatStrength    =   strength;
            _texParams._value._clearcoatRoughness   =   roughness;
            _texParams.update();
        }
        /// <summary>
        /// KHR_materials_transmission 透射(>0 时建议配合 setAlphaBlend(true))
        /// </summary>
        /// <param name="factor">透射因子(0 表示不透射)</param>
        inline  void    setTransmission(float factor)
        {
            _texParams._value._transmissionFactor   =   factor;
            _texParams.update();
            /// <summary>
            /// 透射因子跨 0 时切换 BIND_SCENE_TEX 绑定(真纹理↔占位白图)
            /// </summary>
            bindSceneTex();
        }
        /// <summary>
        /// 挂接 transmission 场景折射纹理(手动模式:外部渲染器接管绑定,
        /// 自动刷新随之关闭)。标准场景内无需调用——transmission>0 的材质
        /// 会在渲染时自动从 device cache(FEConstUuid::SceneTexId)自取。
        /// </summary>
        /// <param name="tex">场景折射纹理,传 nullptr 保持占位</param>
        inline  void    setSceneTexture(TexPtr tex)
        {
            _autoSceneTex   =   false;
            if (tex != nullptr)
            {
                _sceneTexMap        =   tex;
                _hasRealSceneTex    =   true;
            }
            bindSceneTex();
            update();
        }
        /// <summary>
        /// 当前 KHR_materials_transmission 透射因子
        /// </summary>
        inline  float   transmission() const
        {
            return  _texParams._value._transmissionFactor;
        }
        /// <summary>
        /// 是否为透射材质(因子>0 时需要场景折射双趟渲染;
        /// FEScene 通过工厂组扫描查询,不再使用全局静态计数)
        /// </summary>
        virtual bool    isTransmission() const override
        {
            return  _texParams._value._transmissionFactor > 0.0f;
        }
        /// <summary>
        /// KHR_materials_volume 体积参数(需配合 transmission>0 才有视觉效果):
        ///   thickness > 0 时折射光线按 IOR=1.5 折射并沿折射向量偏移厚度后再投影
        ///   采样 sceneTex(对标 glTF-Sample-Viewer getIBLVolumeRefraction);
        ///   attDist > 0 时按 Beer-Lambert 吸收:att = pow(attColor, thickness/attDist),
        ///   attDist <= 0 视为无穷大(不吸收);attColor 默认应为白(不吸收)。
        /// </summary>
        /// <param name="thickness">折射厚度(米,0 表示薄壁无偏移)</param>
        /// <param name="attColor">吸收颜色 RGB</param>
        /// <param name="attDist">吸收距离(<=0 视为无穷大)</param>
        inline  void    setVolume(float thickness,const float3& attColor,float attDist)
        {
            float*  v   =   _texParams._value._volume;
            v[0] = thickness;
            v[1] = attColor.x; v[2] = attColor.y; v[3] = attColor.z;
            v[4] = attDist;    v[5] = 0.0f; v[6] = 0.0f; v[7] = 0.0f;
            _texParams.update();
        }
        /// <summary>
        /// 当前体积参数自检:返回 (thickness, attenuationDistance)
        /// </summary>
        /// <returns>x=厚度,y=吸收距离</returns>
        inline  float2  volume() const
        {
            return  float2(_texParams._value._volume[0],_texParams._value._volume[4]);
        }
        /// <summary>
        /// 当前挂接的场景折射纹理(自动模式下即 device cache 中那份;未挂接时为 nullptr)
        /// </summary>
        /// <returns>场景折射纹理,未挂接为 nullptr</returns>
        TexPtr  sceneTexture() const
        {
            return  _hasRealSceneTex ? _sceneTexMap : TexPtr(nullptr);
        }
        /// <summary>
        /// KHR_materials_iridescence 虹彩(薄膜干涉)
        /// </summary>
        /// <param name="factor">虹彩强度</param>
        /// <param name="ior">薄膜折射率</param>
        /// <param name="tmin">薄膜厚度下限(纳米)</param>
        /// <param name="tmax">薄膜厚度上限(纳米)</param>
        inline  void    setIridescence(float factor,float ior = 1.3f,float tmin = 100.0f,float tmax = 400.0f)
        {
            _texParams._value._iriFactor    =   factor;
            _texParams._value._iriIor       =   ior;
            _texParams._value._iriTmin      =   tmin;
            _texParams._value._iriTmax      =   tmax;
            _texParams.update();
        }
        /// <summary>
        /// AO 贴图使用的 UV 集(glTF occlusionTexture.texCoord,0/1)
        /// </summary>
        /// <param name="idx">UV 集索引(0 或 1)</param>
        inline  void    setOcclusionTexCoord(uint idx)
        {
            _texParams._value._aoTexCoord   =   float(idx);
            _texParams.update();
        }
        /// <summary>
        /// 卡片几何模式(树叶/纸片等 alpha 混合双面片):
        /// 片元着色器忽略插值后的顶点法线,改用屏幕空间导数求出的几何面法线,
        /// 并统一朝向相机。树叶网格的顶点法线通常是整片树冠的平滑法线,
        /// 与叶片真实朝向相差可达 80°,侧向观察时菲涅尔会把镜面反射推到最大、
        /// 漫反射被 (1-F) 压掉,整片叶子会变成天空环境的纯白反射
        /// </summary>
        /// <param name="flat">true 表示使用几何面法线</param>
        inline  void    setFlatNormal(bool flat)
        {
            setTexFlag(PBR_TEX_FLATNORMAL, flat);
            _texParams.update();
        }
        /// <summary>
        /// alpha 裁剪阈值(glTF alphaMode=MASK / 植物等镂空贴图):
        /// 片元 alpha 低于该值时直接 discard;<=0 表示关闭。
        /// 复用 KHR_materials_volume 的保留槽 _pbrVolume[1].y(即 _volume[5]),
        /// 不改变 PBRParams 布局,也不影响其它材质
        /// </summary>
        /// <param name="cutoff">裁剪阈值,[0,1];<=0 关闭</param>
        inline  void    setAlphaCutoff(float cutoff)
        {
            _texParams._value._volume[5]    =   cutoff;
            _texParams.update();
        }
        /// <summary>
        /// 设置某贴图槽位的 UV 变换(KHR_texture_transform):
        ///   uv' = R(rotation) * S(scale) * uv + offset
        /// 对应 shader 侧 applyUvTr(slot, uv);默认全部为单位变换
        /// </summary>
        /// <param name="slot">贴图槽位(PBRTexSlot),>=6 时忽略</param>
        /// <param name="scale">UV 缩放</param>
        /// <param name="offset">UV 平移</param>
        /// <param name="rotation">旋转角度(弧度)</param>
        void    setUvTransform(uint slot,const float2& scale,const float2& offset,float rotation)
        {
            if (slot >= 6)
                return;
            const float c   =   cosf(rotation);
            const float s   =   sinf(rotation);
            float*  p       =   _texParams._value._uvTransform + slot * 8;
            p[0] = c * scale.x;     p[1] = -s * scale.y;    /// 第一列
            p[2] = s * scale.x;     p[3] =  c * scale.y;    /// 第二列
            p[4] = offset.x;        p[5] = offset.y;
            _texParams.update();
        }

        /// ===== 管线变体切换(glTF doubleSided / alphaMode BLEND / transmission)=====
        /// <summary>
        /// 切换管线前缀。glTF 加载器会给带骨骼数据的网格分配 "pbrSkin"
        /// (顶点着色器做 GPU 蒙皮);走纯 CPU 蒙皮的场景需要在加载后切回 "pbr",
        /// 否则已蒙皮好的顶点会被 GPU 再蒙皮一次。
        /// </summary>
        /// <param name="prefix">新的管线前缀</param>
        void    setPipelinePrefix(const String& prefix)
        {
            if (_pipelinePrefix == prefix)
                return;
            _pipelinePrefix =   prefix;
            applyPipeline();
        }
        /// <summary>
        /// 当前管线变体前缀(不含 2s/Blend 后缀),fepj 序列化会保存该状态
        /// </summary>
        inline  const   String& pipelinePrefix() const
        {
            return  _pipelinePrefix;
        }
        /// <summary>
        /// 着色器程序名:pass shader 路径为 pbr/shader.&lt;pass&gt;.frag.spv
        /// </summary>
        String  shaderProgram() const override
        {
            return  "pbr";
        }
        /// <summary>
        /// 蒙皮模型的阴影趟使用 pbrSkin 目录下带蒙皮的顶点着色器,
        /// 其余趟仍走 pbr 目录(共享片元着色器)
        /// </summary>
        String  passShaderProgram(const String& pass) const override
        {
            if (pass == "shadow" && _pipelinePrefix == "pbrSkin")
                return  "pbrSkin";
            return  "pbr";
        }
        /// <summary>
        /// 按当前双面/混合状态重新选择管线并重绑资源:
        ///   pbr      单面 + 不混合(默认)
        ///   pbr2s    双面(cullMode=NONE)
        ///   pbrBlend 双面 + alpha 混合 + 不写深度
        /// </summary>
        void    applyPipeline()
        {
            String  prefix  =   _pipelinePrefix;
            if (_alphaBlend)
                prefix  +=  "Blend";
            else if (_doubleSided)
                prefix  +=  "2s";
            if (!setup(prefix))
            {
                /// 变体管线不存在(如自定义 prefix 未提供变体),回退基础管线
                setup(_pipelinePrefix);
                _alphaBlend                 =   false;
                _doubleSided                =   false;
                /// 变体回退后同步撤销对应的渲染状态,避免状态与实际管线不一致
                _renderState._cullMode      =   -1;
                _renderState._blend         =   -1;
            }
            autoAttach();
            bindResources();
        }
        /// <summary>
        /// 设置双面渲染(对应 glTF doubleSided):先同步基类渲染状态(关闭面剔除),
        /// 再按需切换 pbr2s 变体。覆写基类同名接口,保证两条调用路径行为一致
        /// </summary>
        /// <param name="sided">true 表示双面</param>
        virtual inline  void    setDoubleSided(bool sided) override
        {
            FEMaterial::setDoubleSided(sided);
            /// 混合变体本身已是双面,关闭双面时状态仍需保持关闭剔除
            if (_alphaBlend)
                _renderState._cullMode  =   0;
            if (_doubleSided == sided)
                return;
            _doubleSided    =   sided;
            /// 混合变体本身已是双面,无需切换
            if (!_alphaBlend)
                applyPipeline();
        }
        /// <summary>
        /// 设置 alpha 混合:先同步基类渲染状态(双面 + 颜色混合),再切换 pbrBlend 变体。
        /// 覆写基类同名接口,保证通过 FEMaterial* 调用也能选到混合变体
        /// </summary>
        /// <param name="blend">true 表示启用 alpha 混合</param>
        virtual inline  void    setBlend(bool blend) override
        {
            FEMaterial::setBlend(blend);
            /// 混合变体固定为双面:开启时强制关闭剔除,关闭时回落到材质自身的双面设置
            _renderState._cullMode  =   blend ? 0 : (_doubleSided ? 0 : -1);
            if (_alphaBlend == blend)
                return;
            _alphaBlend =   blend;
            applyPipeline();
        }
        /// <summary>
        /// 设置 alpha 混合(等价于 setBlend,保留原命名供格式读取端调用)
        /// </summary>
        /// <param name="blend">true 表示启用 alpha 混合</param>
        inline  void    setAlphaBlend(bool blend)
        {
            setBlend(blend);
        }
        /// <summary>
        /// 是否双面渲染(只读),明文导出时记录该状态
        /// </summary>
        /// <returns>true 表示双面</returns>
        inline  bool    doubleSided() const
        {
            return  _doubleSided;
        }
        /// <summary>
        /// 获取材质参数数据(基础 PBR 因子已并入参数表,与贴图参数同一份)
        /// </summary>
        /// <returns>参数表块引用</returns>
        inline  auto&   data()
        {
            return  _texParams;
        }
        /// <summary>
        /// 获取只读材质参数数据
        /// </summary>
        /// <returns>参数表块引用</returns>
        const   auto&   data() const
        {
            return  _texParams;
        }
        /// <summary>
        /// 获取贴图标志/强度与 KHR 扩展参数
        /// </summary>
        /// <returns>贴图参数块引用</returns>
        inline  auto&   texParams()
        {
            return  _texParams;
        }
        /// <summary>
        /// 获取只读贴图参数
        /// </summary>
        /// <returns>贴图参数块引用</returns>
        const   auto&   texParams() const
        {
            return  _texParams;
        }
        /// <summary>
        /// 基础色贴图(只读),明文导出时据此记录纹理引用
        /// </summary>
        /// <returns>贴图指针,未设置时为默认纹理</returns>
        inline  TexPtr  baseColorMap() const
        {
            return  _baseColorMap;
        }
        /// <summary>
        /// 金属度-粗糙度贴图(只读)
        /// </summary>
        /// <returns>贴图指针,未设置时为默认纹理</returns>
        inline  TexPtr  metallicRoughnessMap() const
        {
            return  _mrMap;
        }
        /// <summary>
        /// 法线贴图(只读)
        /// </summary>
        /// <returns>贴图指针,未设置时为默认纹理</returns>
        inline  TexPtr  normalMap() const
        {
            return  _normalMap;
        }
        /// <summary>
        /// 环境光遮蔽贴图(只读)
        /// </summary>
        /// <returns>贴图指针,未设置时为默认纹理</returns>
        inline  TexPtr  occlusionMap() const
        {
            return  _occlusionMap;
        }
        /// <summary>
        /// 自发光贴图(只读)
        /// </summary>
        /// <returns>贴图指针,未设置时为默认纹理</returns>
        inline  TexPtr  emissiveMap() const
        {
            return  _emissiveMap;
        }
        /// <summary>
        /// 虹彩薄膜厚度贴图(只读)
        /// </summary>
        /// <returns>贴图指针,未设置时为默认纹理</returns>
        inline  TexPtr  iriThicknessMap() const
        {
            return  _iriThicknessMap;
        }
    public:
        /// <summary>
        /// 应用动态设置:按需刷新场景纹理并上传脏数据
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        /// <param name="pri">当前绘制的图元类型</param>
        virtual void        appDynamicState(CMDPtr cmd,EPrimitive pri) override
        {
            refreshSceneTexture();
            refreshShadowTexture();
            _texParams.checkDirty();
            FEMaterial::appDynamicState(cmd,pri);
            /// 双面/混合的剔除状态由 _renderState 声明(setDoubleSided/setBlend 同步),
            /// 这里不再硬编码 CM_NULL,避免两套状态来源互相覆盖
        }
        /// <summary>
        /// alpha 混合/transmission 材质为透明体,渲染排序时排到不透明几何之后
        /// </summary>
        virtual bool        isTransparent() const override
        {
            return  _alphaBlend;
        }
        /// <summary>
        /// 序列化材质属性(管线前缀/双面/混合等)
        /// </summary>
        /// <param name="writer">写入器</param>
        /// <param name="chunk">当前数据块信息</param>
        /// <param name="version">数据版本</param>
        /// <param name="ctx">序列化上下文</param>
        virtual void        serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const override;
        /// <summary>
        /// 反序列化材质属性
        /// </summary>
        /// <param name="reader">读取器</param>
        /// <param name="chunk">当前数据块信息</param>
        /// <param name="version">数据版本</param>
        /// <param name="ctx">序列化上下文</param>
        virtual void        deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx) override;
        /// <summary>
        /// 材质内容指纹:公共状态 + PBR 参数 + 贴图参数 + 六个持久化贴图槽的内容指纹。
        /// 环境/辐照度/场景/阴影等运行时贴图不参与,避免绑定差异影响去重判定
        /// </summary>
        /// <returns>内容指纹</returns>
        virtual FEMd5Key    fingerprint() const override
        {
            /// 蒙皮材质在 set0 上绑定该网格专属的骨骼矩阵 SBO(FESkinSys 按节点写入),
            /// 共享同一实例会让多个蒙皮网格互相覆盖,因此永不参与去重
            if (_pipelinePrefix == "pbrSkin")
                return  FEMd5Key();
            if (!_fingerprint.isNull())
                return  _fingerprint;
            const   FEMd5Key    base    =   stateFingerprint();
            FEMD5   md5;
            md5.init();
            md5.update(base.data(),             unsigned(sizeof(base)));
            md5.update(&_texParams._value,      unsigned(sizeof(_texParams._value)));
            md5.update(_pipelinePrefix.data(),  unsigned(_pipelinePrefix.size()));
            /// 双面/混合不再单独并入哈希:setDoubleSided/setBlend 已把它们同步到
            /// _renderState,由 stateFingerprint() 统一覆盖,避免同一状态参与两次
            const   TexPtr  maps[]      =   {_baseColorMap,_mrMap,_normalMap,_occlusionMap,_emissiveMap,_iriThicknessMap};
            /// 各槽位未设置贴图时绑定的设备默认贴图(1x1 白/黑/平面法线):
            /// 它们是全引擎共享的单例,按指针判定"未设置",不参与内容比对
            const   TexPtr  defaults[]  =   {_ctx.device().defaultTexture(DEFAULT_TEX_WHITE)
                                            ,_ctx.device().defaultTexture(DEFAULT_TEX_WHITE)
                                            ,_ctx.device().defaultTexture(DEFAULT_TEX_NORMAL)
                                            ,_ctx.device().defaultTexture(DEFAULT_TEX_WHITE)
                                            ,_ctx.device().defaultTexture(DEFAULT_TEX_BLACK)
                                            ,_ctx.device().defaultTexture(DEFAULT_TEX_WHITE)};
            for (size_t i = 0; i < sizeof(maps) / sizeof(maps[0]); ++i)
            {
                const   bool    unset   =   maps[i] == nullptr || maps[i].get() == defaults[i].get();
                const   FEMd5Key    key =   unset ? FEMd5Key() : maps[i]->fingerprint();
                /// 已设置贴图却算不出内容指纹(如无来源的程序纹理)时,
                /// 整个材质不参与去重,避免把不同贴图误判为相同
                if (!unset && key.isNull())
                    return  FEMd5Key();
                md5.update(key.data(),unsigned(sizeof(key)));
            }
            md5.finalize();
            _fingerprint    =   md5.getKey();
            return  _fingerprint;
        }
        /// <summary>
        /// 批量属性设置开始(本材质无额外状态,空实现)
        /// </summary>
        virtual void        beginSetProp()
        {}
        /// <summary>
        /// 动画/编辑器通过属性接口驱动材质:当前只暴露基础色与不透明度
        /// </summary>
        /// <param name="prop">属性编号</param>
        /// <param name="value">属性值</param>
        /// <returns>true 表示属性被识别并生效</returns>
        virtual bool        setProperty(int prop,const KFValue& value)
        {
            switch  (prop)
            {
            case    PROP_COLOR_RGB:
                {
                    /// 颜色轨道采样值是 uint8x4(0~255),编辑写入是 float3(0~1)
                    float3  color;
                    if  (std::holds_alternative<float3>(value))
                        color   =   std::get<float3>(value);
                    else if (std::holds_alternative<uint8x4>(value))
                    {
                        const   auto&   rgba    =   std::get<uint8x4>(value);
                        color   =   float3(rgba.r,rgba.g,rgba.b) / 255.0f;
                    }
                    else
                        return  false;
                    _texParams._value._diffuse[0]  =   color.r;
                    _texParams._value._diffuse[1]  =   color.g;
                    _texParams._value._diffuse[2]  =   color.b;
                }
                break;
            case    PROP_COLOR_ALPHA:
                {
                    /// alpha 轨道采样值是 uint8(0~255),编辑写入是 float(0~1)
                    if  (std::holds_alternative<float>(value))
                        _texParams._value._diffuse[3]  =   std::get<float>(value);
                    else if (std::holds_alternative<uint8>(value))
                        _texParams._value._diffuse[3]  =   std::get<uint8>(value) / 255.0f;
                    else
                        return  false;
                }
                break;
            default:
                return  false;
            }
            _texParams.update();
            return  true;
        }
        /// <summary>
        /// 读取属性当前值(基础色/不透明度)
        /// </summary>
        /// <param name="prop">属性编号</param>
        /// <returns>属性值,未知属性返回空值</returns>
        virtual KFValue     getProperty(int prop) const
        {
            switch  (prop)
            {
            case    PROP_COLOR_RGB:
                return  float3(_texParams._value._diffuse[0]
                              ,_texParams._value._diffuse[1]
                              ,_texParams._value._diffuse[2]);
            case    PROP_COLOR_ALPHA:
                return  _texParams._value._diffuse[3];
            default:
                return  {};
            }
        }
        /// <summary>
        /// 批量属性设置结束(本材质无额外状态,空实现)
        /// </summary>
        /// <param name="tm">时间</param>
        /// <param name="bModify">是否有修改</param>
        virtual void        endSetProp(const real& tm,bool bModify) override
        {
            UNUSED(tm);
            UNUSED(bModify);
        }
    protected:
        /// <summary>
        /// 把相机/灯光与全部贴图绑定到当前描述符集(setup/重 setup 后调用)。
        /// 材质自身参数不再占独立常量缓冲(binding 4),统一由参数表(binding 11)下发
        /// </summary>
        void    bindResources()
        {
            DSets&  dsets   =   _dsets;
            auto    cameraUBO   =   _ctx.device().queryCache(FEConstUuid::CameraUBOId);
            auto    lightSBO    =   _ctx.device().queryCache(FEConstUuid::LightsId);
            auto&   lights      =   _ctx.device().lights();
            bindTo(dsets,0,SB_Camera,   {cameraUBO});
            bindTo(dsets,0,SB_Light,    {lightSBO},{lights.count() * sizeof(LightData)});
            /// 天空参数 UBO(binding 3):未挂接环境纹理时,shader 用它对反射/法线
            /// 方向解析求值作为 IBL 输入,并读取全局环境光门控(昼夜衰减)。
            /// 统一走材质基类绑定,与其余材质保持同一份数据来源;
            /// WebGPU 侧 WGSL 暂未声明该绑定,bind 会返回 false,不影响其余资源。
            bindSkyEnvironment();
            /// 参数表由材质类型共享(matId 作数组下标),绑定后写入本实例槽位
            bindTypeParams();
            bindAllTexturesTo(dsets);
            /// 贴图引用落到描述符索引,随参数表一起下发
            refreshTextureRefs();
            update();
        }
        /// <summary>
        /// 刷新六个贴图槽的纹理描述符索引(descriptor index 模式):
        /// 索引由 FETextureTable 分配到全局描述符数组,同一纹理在多个材质间共享,
        /// 着色器按参数表里的索引从描述符数组取样
        /// </summary>
        void    refreshTextureRefs()
        {
            const   TexPtr  maps[]  =   {_baseColorMap
                                        ,_mrMap
                                        ,_normalMap
                                        ,_occlusionMap
                                        ,_emissiveMap
                                        ,_iriThicknessMap};
            FETextureTable& table   =   _ctx.textureTable();
            for (uint i = 0; i < 6; ++i)
            {
                /// 贴图换了就归还旧句柄,避免描述符数组里堆积无用槽位
                const   TexsSlot    oldSlot  =   _texSlots[i];
                const   TexsSlot    slot     =   table.acquire(maps[i]);
                if (oldSlot._slot != 0 && oldSlot._slot != slot._slot)
                    table.release(oldSlot);
                _texSlots[i]    =   slot;
                _texParams._value._texHandle[i] =   slot._slot;
            }
            /// 索引属于参数表的一部分,刷新后立即回写本实例槽位
            _texParams.update();
        }
        /// <summary>
        /// 归还段:六个贴图槽的描述符句柄交回索引表,参数块解绑
        /// </summary>
        void    onReleaseSegments() override
        {
            FETextureTable& table   =   _ctx.textureTable();
            for (uint i = 0; i < 6; ++i)
            {
                if (_texSlots[i]._slot != 0)
                    table.release(_texSlots[i]);
                _texSlots[i]    =   TexsSlot{};
                _texParams._value._texHandle[i] =   0;
            }
            /// 槽位已交回,参数块继续写会覆盖同类型其它实例的参数
            _texParams.attach(_matType,-1);
        }
        /// <summary>
        /// 重新占用段:参数块挂回新槽位,并重取贴图的描述符索引
        /// </summary>
        void    onRetainSegments() override
        {
            _texParams.attach(_matType,_matId);
            refreshTextureRefs();
        }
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
            _texParams.attach(_matType,_matId);
            _texParams.update();
        }
        /// <summary>
        /// 设置/清除贴图存在标志
        /// </summary>
        /// <param name="flag">贴图标志位</param>
        /// <param name="set">true 置位,false 清除</param>
        inline  void    setTexFlag(PBRTexFlag flag,bool set)
        {
            if (set)    _texParams._value._flags |=  flag;
            else        _texParams._value._flags &= ~flag;
        }
        /// <summary>
        /// 把当前 6 张贴图绑定到对应描述符槽位
        /// </summary>
        inline  void    bindAllTextures()
        {
            bindAllTexturesTo(_dsets);
        }
        /// <summary>
        /// 把全部贴图绑定到指定描述符集数组。
        /// 六个可编辑贴图槽在 descriptor index 模式下不再占用固定槽位
        /// (改为写入全局纹理描述符数组并由参数表保存下标),这里的槽位绑定
        /// 对不支持该模式的后端(WebGPU)仍然有效,支持的后端会因布局中
        /// 没有该绑定而自动跳过
        /// </summary>
        /// <param name="dsets">目标描述符集数组</param>
        inline  void    bindAllTexturesTo(DSets& dsets)
        {
            /// 用 bindTextureTo 绑定:贴图重建(create)后会收到通知并自动重绑
            bindTextureTo(dsets,0,BIND_BASECOLOR,     _baseColorMap);
            bindTextureTo(dsets,0,BIND_METALLICROUGH, _mrMap);
            bindTextureTo(dsets,0,BIND_NORMAL,        _normalMap);
            bindTextureTo(dsets,0,BIND_OCCLUSION,     _occlusionMap);
            bindTextureTo(dsets,0,BIND_EMISSIVE,      _emissiveMap);
            bindTextureTo(dsets,0,BIND_ENVIRONMENT,   _environmentMap);
            bindTextureTo(dsets,0,BIND_IRRADIANCE,    _irradianceMap);
            bindTextureTo(dsets,0,BIND_BRDF_LUT,      _brdfLUT);
            bindTextureTo(dsets,0,BIND_IRI_THICKNESS, _iriThicknessMap);
            bindTextureTo(dsets,0,BIND_SCENE_TEX,     _sceneTexWhite);
            /// 阴影深度图默认绑定白图,由 refreshShadowTexture 每帧替换
            bindTextureTo(dsets,0,BIND_SHADOW_TEX,    _shadowMap);
            /// 占位绑定随后由 bindSceneTexTo 按 transmission 因子修正
            bindSceneTexTo(dsets);
        }
        /// <summary>
        /// 各贴图槽位的来源对象(FEFileBuffer 压缩字节 / FEImage)作为序列化依赖,
        /// 保存工程时随材质一起写入;默认纹理与渲染目标纹理没有来源,不参与
        /// </summary>
        /// <param name="uSet">依赖对象集合,结果追加其中</param>
        /// <returns>本次新增的依赖对象数量</returns>
        virtual size_t  queryDepends(ObjectUSet& uSet) const override
        {
            const   size_t  nPrev   =   uSet.size();
            const   TexPtr  maps[]  =   {_baseColorMap
                                        ,_mrMap
                                        ,_normalMap
                                        ,_occlusionMap
                                        ,_emissiveMap
                                        ,_iriThicknessMap};
            for (auto& map : maps)
            {
                if (map == nullptr)
                    continue;
                const   Object& source  =   map->source();
                if (source != nullptr)
                    uSet.emplace(source);
            }
            return  uSet.size() - nPrev;
        }
    protected:
        /// <summary>
        /// 材质参数表块:基础 PBR 因子与贴图参数/扩展参数统一存放在这里,
        /// 写入材质类型共享的参数表(matId 槽位),着色器按实例 matId 索引读取
        /// </summary>
        TMaterialParams<PBRParams>    _texParams;
        /// <summary>
        /// 管线 xml 前缀(默认 "pbr",变体为 "pbr2s"/"pbrBlend")
        /// </summary>
        String              _pipelinePrefix =   "pbr";
        /// <summary>
        /// 双面渲染(glTF doubleSided)→ 使用 pbr2s 管线
        /// </summary>
        bool                _doubleSided    =   false;
        /// <summary>
        /// alpha 混合(glTF BLEND/transmission)→ 使用 pbrBlend 管线
        /// </summary>
        bool                _alphaBlend     =   false;
        /// <summary>
        /// 灯光通知对象(全局 lightSBO),析构时用它注销 this 的回调
        /// </summary>
        FENotify*           _lightNotify            =   nullptr;
        /// <summary>
        /// 内建环境通知对象(全局 FEEnvironment),析构时用它注销 this 的回调
        /// </summary>
        FENotify*           _envNotify              =   nullptr;
        /// <summary>
        /// 基础色贴图
        /// </summary>
        TexPtr              _baseColorMap;
        /// <summary>
        /// 金属度-粗糙度贴图(G=粗糙度,B=金属度)
        /// </summary>
        TexPtr              _mrMap;
        /// <summary>
        /// 法线贴图
        /// </summary>
        TexPtr              _normalMap;
        /// <summary>
        /// 环境光遮蔽(AO)贴图
        /// </summary>
        TexPtr              _occlusionMap;
        /// <summary>
        /// 自发光贴图
        /// </summary>
        TexPtr              _emissiveMap;
        /// <summary>
        /// 环境贴图(cubemap,IBL 镜面预滤波用)
        /// </summary>
        TexPtr              _environmentMap;
        /// <summary>
        /// 漫反射辐照度 cubemap(球谐预卷积,IBL 漫反射用;缺省复用 _environmentMap)
        /// </summary>
        TexPtr              _irradianceMap;
        /// <summary>
        /// 环境贴图是否由用户显式指定(setEnvironmentMap):
        /// 为 true 时场景烘焙的天空环境不再覆盖它
        /// </summary>
        bool                _envUserSet     =   false;
        /// <summary>
        /// IBL split-sum BRDF 积分 LUT(RG float;缺省 (1,0) 常量,行为同旧版)
        /// </summary>
        TexPtr              _brdfLUT;
        /// <summary>
        /// 虹彩薄膜厚度贴图(G 通道;缺省 G=1 常量,标志位关闭时不参与采样)
        /// </summary>
        TexPtr              _iriThicknessMap;
        /// <summary>
        /// transmission 场景折射纹理(FEScene 挂接;缺省 1x1 白占位)
        /// </summary>
        TexPtr              _sceneTexMap;
        /// <summary>
        /// 平行光阴影深度图(设备缓存 ShadowTexId)
        /// </summary>
        TexPtr              _shadowMap;
        /// <summary>
        /// 占位白图:不透明材质的 BIND_SCENE_TEX 绑它而非真场景纹理——
        /// wgpu 禁止同一 render pass 内纹理既为 COLOR_TARGET 又为 RESOURCE,
        /// pass1(渲染到 sceneTex)会绘制不透明材质,故其不可绑真 sceneTex
        /// </summary>
        TexPtr              _sceneTexWhite;
        /// <summary>
        /// 六个贴图槽的槽位句柄(acquire 返回值,release 时归还;
        /// 与 PBRParams._texHandle[6] 同下标,POD 槽位号由它的 _slot 提供)
        /// </summary>
        TexsSlot    _texSlots[6]  =   {};
        /// <summary>
        /// 是否已通过 setSceneTexture 挂接真场景纹理(区别于构造期占位)
        /// </summary>
        bool                _hasRealSceneTex    =   false;
        /// <summary>
        /// 自动模式(默认):渲染时从 device cache(SceneTexId)自取场景纹理,
        /// sceneTex 重建(resize)后下一帧自动重绑;外部 setSceneTexture 后转手动
        /// </summary>
        bool                _autoSceneTex       =   true;
        /// <summary>
        /// 上次查询场景纹理的帧号:同一帧内多次绘制调用只查一次 device cache
        /// </summary>
        uint64              _sceneTexFrame      =   ~uint64(0);
        uint64              _shadowTexFrame     =   ~uint64(0);
        /// <summary>
        /// 按 transmission 因子选择 BIND_SCENE_TEX 的绑定对象:
        /// transmission>0(仅 pass2 绘制)绑真场景纹理;否则绑占位白图
        /// (pass1 渲染到 sceneTex,wgpu 禁止该纹理同 pass 再作 RESOURCE)
        /// </summary>
        inline  void        bindSceneTex()
        {
            bindSceneTexTo(_dsets);
        }
        /// <summary>
        /// 按 transmission 因子把场景纹理绑定到指定描述符集数组
        /// </summary>
        /// <param name="dsets">目标描述符集数组</param>
        inline  void        bindSceneTexTo(DSets& dsets)
        {
            if (_hasRealSceneTex && _texParams._value._transmissionFactor > 0.0f)
                bindTo(dsets,0,BIND_SCENE_TEX,{_sceneTexMap.get()});
            else
                bindTo(dsets,0,BIND_SCENE_TEX,{_sceneTexWhite.get()});
        }
        /// <summary>
        /// 自动模式下从 device cache 自取场景折射纹理:按帧号节流,同帧内
        /// 多次绘制调用只查询一次;sceneTex 重建(resize)后下一帧自动重绑。
        /// </summary>
        inline  void        refreshSceneTexture()
        {
            /// 仅自动模式且为透射材质才需要查询场景纹理;
            /// 普通材质始终使用占位白图,无需访问 device cache
            if (!_autoSceneTex || _texParams._value._transmissionFactor <= 0.0f)
                return;
            const uint64    frame   =   _ctx.frameIndex();
            if (frame == _sceneTexFrame)
                return;
            _sceneTexFrame  =   frame;
            auto    obj =   _ctx.device().queryCache(FEConstUuid::SceneTexId);
            auto    tex =   obj ? obj->as<FETexture>() : nullptr;
            if (tex == _sceneTexMap.get())
                return;
            _sceneTexMap        =   tex;
            _hasRealSceneTex    =   (tex != nullptr);
            bindSceneTex();
            update();
        }
        /// <summary>
        /// 每帧从设备缓存取阴影深度图并绑定;阴影趟未创建时回退设备内置空阴影数组
        /// </summary>
        inline  void        refreshShadowTexture()
        {
            const uint64    frame   =   _ctx.frameIndex();
            if (frame == _shadowTexFrame)
                return;
            _shadowTexFrame =   frame;
            auto    obj =   _ctx.device().queryCache(FEConstUuid::ShadowTexId);
            auto    tex =   obj ? obj->as<FETexture>() : nullptr;
            /// 回退必须是 2D 数组纹理:着色器槽位声明为 sampler2DArray,
            /// 绑 2D 白图会触发 ImageViewType 不匹配(见 EDefaultTex 注释)
            if (tex == nullptr)
                tex =   _ctx.device().defaultTexture(DEFAULT_TEX_SHADOW_ARRAY);
            if (tex == _shadowMap.get())
                return;
            _shadowMap  =   tex;
            bindTextureTo(dsets(),0,BIND_SHADOW_TEX,_shadowMap);
            /// bindTextureTo 只置脏,必须立即提交描述符,
            /// 否则绘制时仍采样构造阶段绑定的占位白图
            update();
        }
    };
}
