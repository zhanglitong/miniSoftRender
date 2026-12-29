#pragma     once
#include    <cstring>
#include    "../../FEContext.hpp"
#include    "../../FEMath.hpp"
#include    "../../FEComponent.hpp"
#include    "../../graphic/FECmdBuffer.h"
#include    "../../graphic/FEGPUBuffer.h"
#include    "../../graphic/FEShaderDefine.h"
#include    "../../node/FENode.hpp"
#include    "../runtime/FESkinPalette.hpp"
#include    "../runtime/FESkinStorage.hpp"
#include    "FESkeleton.hpp"
namespace   FE
{
    /// <summary>
    /// 单帧蒙皮上下文:承载整帧所有 GPU skin 共享的 compute 命令缓冲。
    /// 由骨骼动画系统每帧创建并传入 FESkin::update,首个需要派发的 skin
    /// 负责创建命令缓冲并绑定管线,其余 skin 直接复用,帧末由系统统一提交。
    /// </summary>
    struct  FESkinFrame
    {
        /// <summary>
        /// 本帧共享的 compute 命令缓冲(为空表示尚未创建)
        /// </summary>
        CMDPtr  _computeCmd;
    };
    class   FESkin;
    /// <summary>
    /// 共享骨骼数据变更通知接口:由关注方(如 FESkinSys)实现并挂接到组件上,
    /// 组件只持有接口指针,不感知具体接收者。
    /// </summary>
    class   FE_API  FESkinNotify
    {
    public:
        /// <summary>
        /// 析构(保证派生类经接口指针销毁时行为正确)
        /// </summary>
        virtual ~FESkinNotify() = default;
        /// <summary>
        /// 组件的共享骨骼数据发生变更
        /// </summary>
        /// <param name="skin">发生变更的组件</param>
        /// <param name="oldData">变更前的数据指针(只用于定位,调用方不得解引用)</param>
        virtual void    onDataChanged(FESkin& skin,const FESkeleton* oldData) = 0;
    };

    DEFINE_CLASS_UUID(FESkin,"{3C7E1A92-5B4D-4F0E-8A61-9D2B4C6E7F10}");
    /// <summary>
    /// glTF 骨骼蒙皮组件(per mesh node):
    ///   作为 FEComponent 挂在 mesh 节点上,蒙皮作用的节点即组件宿主(attach 传入),
    ///   骨骼数据(joints / inverseBindMatrices)由 FESkeleton 共享。
    /// 唯一执行路径为 GPU compute:
    ///   FESkinPalette 提供两块共享输入:关节世界矩阵(每帧采集上传)与
    ///   逆绑定矩阵(静态,骨骼绑定变化时上传一次);
    ///   本节点 compute 一次完成全部合成并写入本节点的蒙皮矩阵缓冲:
    ///     skinMatrix[j] = inverse(meshGlobal) * worldRotation
    ///                     * jointGlobal[j] * inverseBindMatrix[j]
    ///   矩阵乘法全部在 GPU 上,CPU 只负责采集与上传;
    ///   节点相关的两项(inverse(meshGlobal)、worldRotation)每节点只合成一次参数。
    ///   顶点着色器按骨骼索引取矩阵,之后仍由 instance 的世界变换把结果变换到世界空间。
    /// 不支持 compute 的后端直接跳过,不做任何 CPU 兜底。
    /// </summary>
    class   FE_API  FESkin  :public  FEComponent
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FESkin)
    public:
        /// <summary>
        /// 构造蒙皮组件
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FESkin(FEContext& ctx)
            :FEComponent(ctx)
        {
        }
        /// <summary>
        /// 拷贝构造:共享骨骼数据
        /// </summary>
        /// <param name="other">源组件</param>
        FESkin(const FESkin& other)
            :FEComponent(other)
            ,_skeleton(other._skeleton)
        {}
        /// <summary>
        /// 设置共享数据变更通知(传空清除):由关注方在登记本组件时挂接,
        /// 本组件不感知通知的接收者
        /// </summary>
        /// <param name="notify">变更通知接收者(不持有,生命周期由关注方保证)</param>
        inline  void    setDataNotify(FESkinNotify* notify)
        {
            _dataNotify =   notify;
        }
        /// <summary>
        /// 获取当前挂接的共享数据变更通知接收者(为空表示未被任何关注方接管)
        /// </summary>
        /// <returns>通知接收者指针,未挂接时为空</returns>
        inline  FESkinNotify*   dataNotify() const
        {
            return  _dataNotify;
        }
        /// <summary>
        /// 共享骨骼数据:同一个 glTF skin 的多个 mesh 节点共享一份。
        /// 变更后触发通知,让关注方重挂运行期输入并恢复登记项有序
        /// </summary>
        /// <param name="data">新的共享骨骼数据</param>
        void            setData(const SkeletonPtr& data);
        /// <summary>
        /// 获取共享骨骼数据
        /// </summary>
        /// <returns>共享骨骼数据指针(可能为空)</returns>
        SkeletonPtr     data() const
        {
            return  _skeleton;
        }
        /// <summary>
        /// 序列化依赖:共享骨骼数据(FESkeleton)随组件一起写入 .fepj
        /// </summary>
        /// <param name="uSet">依赖对象集合输出</param>
        /// <returns>依赖对象个数</returns>
        virtual size_t  queryDepends(ObjectUSet& uSet) const override;
        /// <summary>
        /// 写入蒙皮组件数据
        /// </summary>
        /// <param name="writer">序列化写入器</param>
        /// <param name="chunk">当前序列化块信息</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">序列化上下文</param>
        virtual void    serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const override;
        /// <summary>
        /// 读取蒙皮组件数据
        /// </summary>
        /// <param name="reader">序列化读取器</param>
        /// <param name="chunk">当前反序列化块信息</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">序列化上下文</param>
        virtual void    deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx) override;
        /// <summary>
        /// 蒙皮所作用(mesh 所在)的节点:组件宿主,由 addComponent 内部 attach 绑定
        /// </summary>
        inline  FENode* meshNode() const
        {
            if (owner() == nullptr)
                return  nullptr;
            else
                return  owner()->as<FENode>();
        }
        /// <summary>
        /// 骨骼顺序与 JOINTS_0 中的索引一致
        /// </summary>
        /// <param name="bones">骨骼绑定数组</param>
        inline  void    setBones(const Bones& bones)
        {
            if (_skeleton == nullptr)
                return;
            _skeleton->setBones(bones);
            invalidateCompute();
        }
        /// <summary>
        /// 获取关节数量
        /// </summary>
        /// <returns>关节数量(无骨骼数据时为 0)</returns>
        inline  size_t  jointCount() const
        {
            return  (_skeleton == nullptr) ? 0 : _skeleton->jointCount();
        }
        /// <summary>
        /// 朝向修正(左乘到世界空间),写入共享数据。
        /// 该修正并入本节点的 compute 参数(inverse(meshGlobal) * worldRotation),
        /// 每节点每帧只合成一次,不参与 palette 的逐关节循环
        /// </summary>
        /// <param name="rot">朝向修正矩阵</param>
        inline  void    setWorldRotation(const mat4r& rot)
        {
            if (_skeleton != nullptr)
                _skeleton->setWorldRotation(rot);
        }
        /// <summary>
        /// 每帧蒙皮入口:仅走两级 GPU compute 路径。
        /// palette 由骨骼动画系统每帧按骨骼数据合成并上传一次,同一骨骼的所有节点共享;
        /// 本函数只做本节点的第二级计算(左乘 inverse(meshGlobal) 与朝向修正)。
        /// 输入未变化时跳过准备与 dispatch;管线不可用时直接跳过,不做 CPU 回退。
        /// 材质 SB_Skin 始终惰性绑定一次,保证静止帧也能读取输出缓冲。
        /// </summary>
        /// <param name="frame">单帧蒙皮上下文(整帧共享的 compute 命令缓冲)</param>
        /// <param name="palette">本 FESkeleton 对应的共享 palette</param>
        void    update(FESkinFrame& frame,FESkinPalette& palette)
        {
            FENode*         node    =   meshNode();
            if (_skeleton == nullptr || node == nullptr || jointCount() == 0)
                return;
            const   size_t  count   =   jointCount();
            /// 先确保输出缓冲就绪,材质绑定因此只需一次:
            /// 之后无论是静止帧还是本帧派发,材质都能读到有效的 SB_Skin
            bool    recreated   =   false;
            if (!ensureHostStorage(ctx(),_buffer,uint64(count) * sizeof(mat4),&recreated))
                return;
            if (recreated)
                _materialBindDirty  =   true;
            bindMaterial(node->material());

            /// 本节点 compute 参数(inverse(meshGlobal) * worldRotation + 关节数):
            /// 既作为输入变化判据,也直接用于 UBO 上传,不再另存一份矩阵快照。
            /// 朝向修正在此每节点合成一次,不进入 palette 的逐关节循环。
            /// 用 float 参数比较即可:参数一致时 compute 输出必然逐位一致
            ComputeParam    param   =   {};
            /// mesh 节点的全局变换在骨骼动画播放期间通常不变:
            /// 只在变换变化时重算逆矩阵,避免每帧逐 skin 求逆
            const   FETransform&    meshGlobal  =   node->globalFETransform();
            if (!_hasCachedMeshGlobal
                ||  std::memcmp(&_cachedMeshGlobal,&meshGlobal,sizeof(FETransform)) != 0)
            {
                _baseInvMeshWorld   =   mat4(meshGlobal.toInverseMatrix());
                _cachedMeshGlobal   =   meshGlobal;
                _hasCachedMeshGlobal=   true;
            }
            param._invMeshWorld =   _baseInvMeshWorld * palette.worldRotationMatrix();
            param._count        =   uint(count);
            /// 共享 palette 内容未重算且本节点参数未变时,输出缓冲内容必然未变
            if (_seenPaletteStamp == palette.stamp()
                &&  std::memcmp(&_uploadedComputeParam,&param,sizeof(param)) == 0)
                return;

            if (!prepareCompute(palette,param))
                return;
            if (frame._computeCmd == nullptr)
            {
                auto    pool    =   ctx().device().computeCmdPool();
                if (pool == nullptr)
                    return;
                frame._computeCmd  =   pool->createCmd();
                if (frame._computeCmd == nullptr)
                    return;
                frame._computeCmd->begin(true);
                frame._computeCmd->bindPipeline(_computePipe);
            }
            dispatchCompute(frame._computeCmd.get());
            _seenPaletteStamp    =   palette.stamp();
        }
    protected:
        /// <summary>
        /// GPU compute 蒙皮的 uniform 参数(std140,与 skinCompute/shader.comp 的 SkinParamBuffer 一致)
        /// </summary>
        struct  ComputeParam
        {
            /// <summary>
            /// mesh 逆世界矩阵与朝向修正的乘积(节点级第二级计算)
            /// </summary>
            mat4    _invMeshWorld   =   mat4(1.0);
            /// <summary>
            /// 关节数量
            /// </summary>
            uint    _count          =   0;
        };
        /// <summary>
        /// 骨骼数据更换时失效本节点的 compute 描述符与输入版本
        /// </summary>
        void    invalidateCompute()
        {
            _computePaletteVersion  =   ~uint64(0);
            _computeInverseVersion  =   ~uint64(0);
            _seenPaletteStamp       =   ~uint64(0);
            _hasCachedMeshGlobal    =   false;
        }
        /// <summary>
        /// 惰性把蒙皮输出缓冲绑定到材质 SB_Skin。
        /// 仅在材质对象变化或输出缓冲被创建/重建后重新设置描述符并 update,
        /// 缓冲内容每帧变化不需要重绑。
        /// </summary>
        void    bindMaterial(Material mat)
        {
            if (mat == nullptr || _buffer == nullptr)
                return;
            if (_boundMaterial == mat && !_materialBindDirty)
                return;
            if (mat->bind(0,SB_Skin,{_buffer.get()}))
            {
                mat->update();
                _boundMaterial      =   mat;
                _materialBindDirty  =   false;
            }
        }
        /// <summary>
        /// 准备本节点的第二级 GPU compute:确保管线/描述符就绪,并上传本节点参数。
        /// 输入 binding 0 为关节世界矩阵、binding 3 为逆绑定矩阵,
        /// 输出 binding 1 为本节点缓冲,参数 binding 2。
        /// 输出缓冲由 update() 在调用前确保存在。
        /// 管线或资源不可用时返回 false,由 update() 直接跳过本帧派发。
        /// </summary>
        /// <param name="palette">本 FESkeleton 对应的共享 palette</param>
        /// <param name="param">本节点 compute 参数(与输入变化判据同一份)</param>
        bool    prepareCompute(const FESkinPalette& palette,const ComputeParam& param)
        {
            if (_computeSet == nullptr)
            {
                Pipeline    pl;
                if (!ctx().device().pipelines().query("skinCompute/default",pl) || pl == nullptr)
                    return  false;
                auto    dsets   =   pl->createDSets();
                if (dsets.empty())
                    return  false;
                _computePipe            =   pl;
                _computeSet             =   dsets.front();
                _computePaletteVersion  =   ~uint64(0);
            }
            if (_computeParam == nullptr)
            {
                _computeParam   =   ctx().device().createUBO();
                if (_computeParam == nullptr
                    ||  !_computeParam->create({sizeof(ComputeParam),HOST_VISIBLE_BIT}))
                {
                    _computeParam   =   nullptr;
                    return  false;
                }
            }
            /// palette 尚未采集到与关节数量一致时不能派发;
            /// 逆绑定矩阵缓冲同样必须就绪(静态数据,绑定变化才会重建)
            SBO     paletteBuffer   =   palette.buffer();
            SBO     inverseBuffer   =   palette.inverseBuffer();
            if (palette.count() != jointCount()
                ||  paletteBuffer == nullptr || inverseBuffer == nullptr)
                return  false;

            /// _uploadedComputeParam 始终反映 UBO 当前内容,因此不需要额外的"已就绪"标志
            if (std::memcmp(&_uploadedComputeParam,&param,sizeof(param)) != 0)
            {
                if (!_computeParam->update(&param,sizeof(param),0))
                    return  false;
                _uploadedComputeParam  =   param;
            }
            /// 描述符只在输入缓冲创建/重建时更新,避免每帧 vkUpdateDescriptorSets;
            /// 输出缓冲与输入同源同尺寸(同一关节数),随输入版本一起失效
            const   uint64  paletteVersion  =   palette.version();
            const   uint64  inverseVersion  =   palette.inverseVersion();
            if (_computePaletteVersion != paletteVersion
                ||  _computeInverseVersion != inverseVersion)
            {
                if (!_computeSet->setBinding(0,{paletteBuffer.get()})
                    ||  !_computeSet->setBinding(1,{_buffer.get()})
                    ||  !_computeSet->setBinding(2,{_computeParam.get()})
                    ||  !_computeSet->setBinding(3,{inverseBuffer.get()})
                    ||  !_computeSet->update())
                    return  false;
                _computePaletteVersion  =   paletteVersion;
                _computeInverseVersion  =   inverseVersion;
            }
            return  true;
        }
        /// <summary>
        /// 在外部已 bindPipeline 的 compute 命令缓冲上绑定本 skin 的数据并派发;
        /// 调用前需先执行 prepareCompute()
        /// </summary>
        void    dispatchCompute(FECmdBuffer* cmd)
        {
            if (cmd == nullptr || _computePipe == nullptr || _computeSet == nullptr)
                return;
            FECmdBuffer::DSetBind   binds   =   {};
            binds.dSets         =   DSets{_computeSet};
            binds.firstSet      =   0;
            binds.offsetCount   =   0;
            binds.offsets       =   nullptr;
            binds.plBindPoint   =   PL_COMPUTE;
            binds.plLayout      =   _computePipe->nativeLayout();
            cmd->bindDescriptors(binds);

            const   uint    count   =   uint(jointCount());
            const   uint    groups  =   (count + uint(SKIN_GROUP_X) - 1) / uint(SKIN_GROUP_X);
            cmd->dispatch(groups,1,1);
        }
    protected:
        /// <summary>
        /// 共享骨骼数据变更通知接收者(非拥有,登记方须在失效前清除)
        /// </summary>
        FESkinNotify*           _dataNotify         =   nullptr;
        /// <summary>
        /// 共享骨骼数据(同一个 glTF skin 的多个 mesh 节点共用)
        /// </summary>
        SkeletonPtr      _skeleton;
        /// <summary>
        /// 蒙皮矩阵输出缓冲(与顶点着色器 SB_Skin 共用)
        /// </summary>
        SBO                     _buffer;
        /// <summary>
        /// GPU compute 蒙皮资源(惰性创建):
        ///   binding 0 关节世界矩阵 / binding 1 本节点输出 /
        ///   binding 2 本节点参数 / binding 3 逆绑定矩阵
        /// </summary>
        Pipeline                _computePipe;
        DSet                    _computeSet;
        UBO                     _computeParam;
        /// <summary>
        /// UBO 当前内容:既是上传判据,也是"本节点输入是否变化"的判据
        /// </summary>
        ComputeParam            _uploadedComputeParam   =   {};
        /// <summary>
        /// mesh 全局变换快照与其逆矩阵缓存(避免静止 mesh 每帧求逆)
        /// </summary>
        FETransform             _cachedMeshGlobal       =   {};
        mat4                    _baseInvMeshWorld      =   mat4(1.0);
        bool                    _hasCachedMeshGlobal   =   false;
        /// <summary>
        /// 描述符待重绑的关节世界矩阵缓冲版本(创建描述符集或骨骼数据更换时置为 ~0)
        /// </summary>
        uint64                  _computePaletteVersion  =   ~uint64(0);
        /// <summary>
        /// 描述符待重绑的逆绑定矩阵缓冲版本(创建描述符集或骨骼数据更换时置为 ~0)
        /// </summary>
        uint64                  _computeInverseVersion  =   ~uint64(0);
        /// <summary>
        /// 上次派发时对应的共享 palette 内容版本
        /// </summary>
        uint64                  _seenPaletteStamp       =   ~uint64(0);
        /// <summary>
        /// 材质惰性绑定状态:输出缓冲创建/重建时置脏,绑定成功后清除
        /// </summary>
        Material                _boundMaterial;
        bool                    _materialBindDirty      =   true;
    };

    /// <summary>
    /// 蒙皮组件共享指针类型
    /// </summary>
    using   Skin    =   SharedPtr<FESkin>;
    /// <summary>
    /// 取节点上的蒙皮组件(未挂载返回 nullptr)。
    /// 放在 FESkin 一侧而不是 FENode 上,保持 FENode 不依赖蒙皮模块,
    /// 依赖方向始终是 FESkin -> FENode。
    /// </summary>
    /// <param name="node">目标节点</param>
    /// <returns>蒙皮组件共享指针,未挂载时为空</returns>
    inline  Skin    skinOf(FENode* node)
    {
        if (node == nullptr)
            return  nullptr;
        auto    skins   =   node->objects<FESkin>();
        return  skins.empty() ? nullptr : skins.front();
    }
}
