#pragma     once
#include    <cstring>
#include    "../FEContext.hpp"
#include    "../FEMath.hpp"
#include    "../FEComponent.hpp"
#include    "../graphic/FECmdBuffer.h"
#include    "../graphic/FEGPUBuffer.h"
#include    "../graphic/FEShaderDefine.h"
#include    "FENode.hpp"
#include    "FESkinData.hpp"
#include    "FESkinRuntime.hpp"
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

    DEFINE_CLASS_UUID(FESkin,"{3C7E1A92-5B4D-4F0E-8A61-9D2B4C6E7F10}");
    /// <summary>
    /// glTF 骨骼蒙皮组件(per mesh node):
    ///   作为 FEComponent 挂在 mesh 节点上,蒙皮作用的节点即组件宿主(attach 传入),
    ///   骨骼数据(joints / inverseBindMatrices)由 FESkinData 共享。
    /// 唯一执行路径为 GPU compute shader:
    ///   compute 合成 skinning 矩阵写入 storage buffer,由顶点着色器按骨骼索引取矩阵:
    ///     skinMatrix = inverse(meshGlobal) * worldRotation * jointGlobal * inverseBindMatrix
    ///   之后仍由 instance 的世界变换把结果变换到世界空间。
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
            ,_data(other._data)
        {}
        /// <summary>
        /// 共享骨骼数据:同一个 glTF skin 的多个 mesh 节点共享一份
        /// </summary>
        void            setData(const SkinData& data)
        {
            _data   =   data;
            invalidateCompute();
        }
        /// <summary>
        /// 获取共享骨骼数据
        /// </summary>
        /// <returns>共享骨骼数据指针(可能为空)</returns>
        SkinData        data() const
        {
            return  _data;
        }
        /// <summary>
        /// 序列化依赖:共享骨骼数据(FESkinData)随组件一起写入 .fepj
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
            if (_data == nullptr)
                return;
            _data->setBones(bones);
            invalidateCompute();
        }
        /// <summary>
        /// 获取关节数量
        /// </summary>
        /// <returns>关节数量(无骨骼数据时为 0)</returns>
        inline  size_t  jointCount() const
        {
            return  (_data == nullptr) ? 0 : _data->jointCount();
        }
        /// <summary>
        /// 朝向修正(左乘到世界空间),写入共享数据
        /// </summary>
        /// <param name="rot">朝向修正矩阵</param>
        inline  void    setWorldRotation(const mat4r& rot)
        {
            if (_data != nullptr)
                _data->setWorldRotation(rot);
        }
        /// <summary>
        /// 每帧蒙皮入口:仅走 GPU compute 路径。
        /// 输入未变化时跳过准备与 dispatch;管线不可用时直接跳过,不做 CPU 回退。
        /// 材质 SB_Skin 始终惰性绑定一次,保证静止帧也能读取输出缓冲。
        /// </summary>
        /// <param name="frame">单帧蒙皮上下文(整帧共享的 compute 命令缓冲)</param>
        /// <param name="runtime">本 FESkinData 对应的运行期共享输入</param>
        void    update(FESkinFrame& frame,FESkinRuntime& runtime)
        {
            FENode*         node    =   meshNode();
            if (_data == nullptr || node == nullptr || jointCount() == 0)
                return;
            const   size_t  count   =   jointCount();
            /// 先确保输出缓冲就绪,材质绑定因此只需一次:
            /// 之后无论是静止帧还是本帧派发,材质都能读到有效的 SB_Skin
            if (!ensureStorage(_buffer,uint64(count) * sizeof(mat4),&_bufferVersion))
                return;
            bindMaterial(node->material());

            const   uint64  jointStamp  =   runtime.jointInputStamp();
            const   uint64  revision    =   _data->revision();
            const   mat4r   base        =   node->globalFETransform().toInverseMatrix() * _data->worldRotation();
            if (_seenJointInputStamp == jointStamp && _seenDataRevision == revision
                &&  std::memcmp(&_uploadedBase,&base,sizeof(mat4r)) == 0)
                return;

            if (!prepareCompute(runtime,base))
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
            _seenJointInputStamp    =   jointStamp;
            _seenDataRevision       =   revision;
            _uploadedBase           =   base;
        }
    protected:
        /// <summary>
        /// GPU compute 蒙皮的 uniform 参数(std140,与 skinCompute/shader.comp 的 SkinParamBuffer 一致)
        /// </summary>
        struct  ComputeParam
        {
            /// <summary>
            /// mesh 逆世界矩阵 * 朝向修正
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
            _computeBindDirty       =   true;
            _computeBindingCount    =   0;
            _computeSharedVersion   =   0;
            _computeParamReady      =   false;
            _seenJointInputStamp    =   ~uint64(0);
            _seenDataRevision       =   ~uint64(0);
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
            if (_boundMaterial == mat && _boundBufferVersion == _bufferVersion)
                return;
            if (mat->bind(0,SB_Skin,{_buffer.get()}))
            {
                mat->update();
                _boundMaterial      =   mat;
                _boundBufferVersion =   _bufferVersion;
            }
        }
        /// <summary>
        /// 准备 GPU compute 蒙皮:确保管线/描述符/参数就绪,并上传共享输入。
        /// 输出缓冲由 update() 在调用前确保存在。
        /// 管线或资源不可用时返回 false,由 update() 直接跳过本帧派发。
        /// </summary>
        bool    prepareCompute(FESkinRuntime& runtime,const mat4r& base)
        {
            if (_computeSet == nullptr)
            {
                Pipeline    pl;
                if (!ctx().device().pipelines().query("skinCompute/default",pl) || pl == nullptr)
                    return  false;
                auto    dsets   =   pl->createDSets();
                if (dsets.empty())
                    return  false;
                _computePipe        =   pl;
                _computeSet         =   dsets.front();
                _computeBindDirty   =   true;
            }
            const   size_t  count   =   jointCount();
            if (_computeParam == nullptr)
            {
                _computeParam   =   ctx().device().createUBO();
                if (_computeParam == nullptr
                    ||  !_computeParam->create({sizeof(ComputeParam),HOST_VISIBLE_BIT}))
                {
                    _computeParam   =   nullptr;
                    return  false;
                }
                _computeParamReady  =   false;
            }
            /// 同一 FESkinData 的多个 mesh 节点共享 jointWorld/inverseBind,
            /// 由 FESkinRuntime 统一维护,只上传一份。
            if (!runtime.prepareComputeInputs(ctx(),*_data))
                return  false;

            ComputeParam    param   =   {};
            param._invMeshWorld =   mat4(base);
            param._count        =   uint(count);
            if (!_computeParamReady
                ||  std::memcmp(&_uploadedComputeParam,&param,sizeof(param)) != 0)
            {
                if (!_computeParam->update(&param,sizeof(param),0))
                    return  false;
                _uploadedComputeParam  =   param;
                _computeParamReady     =   true;
            }
            /// 描述符只在共享输入/节点输出缓冲创建或重建时更新,
            /// 避免每帧 vkUpdateDescriptorSets。
            const   uint64  sharedVersion   =   runtime.computeInputVersion();
            if (_computeBindDirty || _computeBindingCount != count
                ||  _computeSharedVersion != sharedVersion)
            {
                SBO jointWorld  =   runtime.jointWorldBuffer();
                SBO inverseBind =   runtime.inverseBindBuffer();
                if (jointWorld == nullptr || inverseBind == nullptr)
                    return  false;
                if (!_computeSet->setBinding(0,{jointWorld.get()})
                    ||  !_computeSet->setBinding(1,{inverseBind.get()})
                    ||  !_computeSet->setBinding(2,{_buffer.get()})
                    ||  !_computeSet->setBinding(3,{_computeParam.get()})
                    ||  !_computeSet->update())
                    return  false;
                _computeBindDirty       =   false;
                _computeBindingCount    =   count;
                _computeSharedVersion   =   sharedVersion;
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
        /// <summary>
        /// 确保 host visible storage buffer 存在且容量足够。
        /// 注意: VKGPUBuffer::update 按单个内存标志分支处理,
        /// 传组合标志(HOST_VISIBLE|HOST_COHERENT)会导致更新直接失败,
        /// 这里只传 HOST_VISIBLE_BIT,非一致内存由 flush 负责刷新
        /// </summary>
        bool    ensureStorage(SBO& buffer,const uint64 length,uint64* version = nullptr)
        {
            bool    recreated =   false;
            if (buffer == nullptr)
            {
                buffer  =   ctx().device().createSBO();
                if (buffer == nullptr || !buffer->create({length,HOST_VISIBLE_BIT}))
                {
                    buffer  =   nullptr;
                    return  false;
                }
                recreated =   true;
            }
            else if (buffer->cInfo()._length < length)
            {
                if (!buffer->resize(length))
                {
                    buffer  =   nullptr;
                    return  false;
                }
                recreated =   true;
            }
            if (recreated && version != nullptr)
                ++*version;
            return  buffer != nullptr;
        }
    protected:
        /// <summary>
        /// 共享骨骼数据(同一个 glTF skin 的多个 mesh 节点共用)
        /// </summary>
        SharedPtr<FESkinData>   _data;
        /// <summary>
        /// 蒙皮矩阵输出缓冲(与顶点着色器 SB_Skin 共用)
        /// </summary>
        SBO                     _buffer;
        /// <summary>
        /// GPU compute 蒙皮资源(惰性创建):
        ///   jointWorld / inverseBind 由 FESkinRuntime 共享,_buffer 为节点输出
        /// </summary>
        Pipeline                _computePipe;
        DSet                    _computeSet;
        UBO                     _computeParam;
        ComputeParam            _uploadedComputeParam   =   {};
        bool                    _computeParamReady      =   false;
        bool                    _computeBindDirty       =   true;
        size_t                  _computeBindingCount    =   0;
        uint64                  _computeSharedVersion   =   0;
        /// <summary>
        /// 本节点输入版本:关节输入版本 + 骨骼修订号 + inverse(meshGlobal)*worldRotation
        /// </summary>
        mat4r                   _uploadedBase           =   mat4r(1.0);
        uint64                  _seenJointInputStamp    =   ~uint64(0);
        uint64                  _seenDataRevision       =   ~uint64(0);
        /// <summary>
        /// _buffer 创建/重建版本与材质惰性绑定状态
        /// </summary>
        uint64                  _bufferVersion          =   0;
        Material                _boundMaterial;
        uint64                  _boundBufferVersion     =   ~uint64(0);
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
