#pragma     once
#include    <cstring>
#include    <unordered_map>
#include    <vector>
#include    "../FEContext.hpp"
#include    "../FEMath.hpp"
#include    "../FEComponent.hpp"
#include    "../graphic/FEGPUBuffer.h"
#include    "../graphic/FEShaderDefine.h"
#include    "../mesh/FEMesh.hpp"
#include    "../math/FEAvx.hpp"
#include    "FENode.hpp"
namespace   FE
{
    /// <summary>
    /// 一根骨骼的绑定:关节节点(强引用,避免节点销毁后悬垂) + 逆绑定矩阵。
    /// 它不是独立的场景实体——关节仍然是 FENode;
    /// 这里只把"节点 + 矩阵"成对存放,让蒙皮热循环顺序访问一次即可拿到两者。
    /// </summary>
    struct  FEBone
    {
        /// <summary>
        /// 关节节点(强引用,避免节点销毁后悬垂)
        /// </summary>
        Node    node;
        /// <summary>
        /// 逆绑定矩阵(绑定姿态下关节世界矩阵的逆)
        /// </summary>
        mat4r   inverseBind   =   mat4r(1.0);
    };

    /// <summary>
    /// 骨骼绑定数组(顺序与 JOINTS_0 索引一致)
    /// </summary>
    using   Bones           =   std::vector<FEBone>;

    DEFINE_CLASS_UUID(FESkinData,"{A4D9E2C7-6F31-4B85-9E27-C8A1D3F5B604}");
    /// <summary>
    /// 一份 glTF skin 的共享骨骼数据(glTF skins[k] 的 joints / inverseBindMatrices):
    ///   _bones 与 JOINTS_0 中的索引一一对应,顺序即 joints[] 顺序。
    /// 同一个 glTF skin 被多个 mesh 节点引用时(多 primitive 拆出的子节点),
    /// 这些节点各自挂一个 FESkin 组件,但共享同一份 FESkinData;
    /// 蒙皮矩阵不能共享——skinMatrix 里的 inverse(meshGlobal) 每个节点不同。
    /// </summary>
    class   FE_API  FESkinData   :public  FEObject
    {
    public:
        IMPLEMENT_CLASS_REFLECT_MINI(FESkinData)
    public:
        /// <summary>
        /// 构造空的共享骨骼数据
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FESkinData(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造:复制骨骼数组与朝向修正
        /// </summary>
        /// <param name="other">源对象</param>
        FESkinData(const FESkinData& other)
            :FEObject(other)
            ,_bones(other._bones)
            ,_worldRot(other._worldRot)
        {}
        /// <summary>
        /// 设置骨骼数组(顺序必须与 JOINTS_0 索引一致)
        /// </summary>
        /// <param name="bones">骨骼绑定数组</param>
        inline  void    setBones(const Bones& bones)
        {
            _bones  =   bones;
        }
        /// <summary>
        /// 获取骨骼数量
        /// </summary>
        /// <returns>关节数量</returns>
        inline  size_t  jointCount() const
        {
            return  _bones.size();
        }
        /// <summary>
        /// 获取骨骼数组(只读)
        /// </summary>
        /// <returns>骨骼绑定数组常量引用</returns>
        const   Bones&  bones() const
        {
            return  _bones;
        }
        /// <summary>
        /// 获取骨骼数组(读写)
        /// </summary>
        /// <returns>骨骼绑定数组引用</returns>
        inline  Bones&  bones()
        {
            return  _bones;
        }
        /// <summary>
        /// 蒙皮结果相对引擎坐标系的额外朝向修正(左乘到世界空间):
        ///   world = _worldRotation * jointGlobal * inverseBind * vertex
        /// 蒙皮时 mesh 节点的世界变换会被约掉,所以 Y-up 模型要在 Z-up 引擎中
        /// 站立,必须在蒙皮矩阵里左乘 Y-up -> Z-up 的旋转
        /// </summary>
        inline  void    setWorldRotation(const mat4r& rot)
        {
            _worldRot   =   rot;
        }
        /// <summary>
        /// 获取朝向修正矩阵
        /// </summary>
        /// <returns>左乘到世界空间的朝向修正矩阵</returns>
        const   mat4r&  worldRotation() const
        {
            return  _worldRot;
        }
        /// <summary>
        /// 写入骨骼:关节对象 id + inverseBind 矩阵 + worldRotation。
        /// 关节引用的是 id,读回时节点可能尚未创建,由反序列化上下文统一延迟回填
        /// </summary>
        /// <param name="writer">序列化写入器</param>
        /// <param name="chunk">当前序列化块信息</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">序列化上下文</param>
        virtual void    serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const override;
        /// <summary>
        /// 读取骨骼数据:关节按 id 延迟回填到反序列化上下文
        /// </summary>
        /// <param name="reader">序列化读取器</param>
        /// <param name="chunk">当前反序列化块信息</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">序列化上下文</param>
        virtual void    deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx) override;
    protected:
        /// <summary>
        /// 骨骼绑定数组
        /// </summary>
        Bones       _bones;
        /// <summary>
        /// 蒙皮朝向修正矩阵(左乘到世界空间)
        /// </summary>
        mat4r       _worldRot   =   mat4r(1.0);
    };
    /// <summary>
    /// 共享骨骼数据共享指针类型
    /// </summary>
    using   SkinData  =   SharedPtr<FESkinData>;

    DEFINE_CLASS_UUID(FESkin,"{3C7E1A92-5B4D-4F0E-8A61-9D2B4C6E7F10}");
    /// <summary>
    /// glTF 骨骼蒙皮组件(per mesh node):
    ///   作为 FEComponent 挂在 mesh 节点上,蒙皮作用的节点即组件宿主(attach 传入),
    ///   骨骼数据(joints / inverseBindMatrices)由 FESkinData 共享。
    /// 每帧由骨骼动画系统(FESkinSys)驱动:
    ///   GPU: compute shader 合成 skinning 矩阵写入 storage buffer(材质绑定 SB_Skin);
    ///        管线不可用时回退 CPU 合成 + 上传;
    ///   CPU: 把 LBS 结果写回 mesh 顶点属性并通知渲染工厂重建顶点缓冲。
    ///        LBS = Linear Blend Skinning，中文常译“线性混合蒙皮”
    /// 顶点着色器按骨骼索引取矩阵:
    ///   skinMatrix = inverse(meshGlobal) * worldRotation * jointGlobal * inverseBindMatrix
    /// 之后仍由 instance 的世界变换把结果变换到世界空间。
    /// </summary>
    class   FE_API  FESkin  :public  FEComponent
    {
    public:
        /// <summary>
        /// 蒙皮矩阵数组类型(每个关节一个矩阵)
        /// </summary>
        using   Matrices    =   std::vector<mat4>;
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
        /// 拷贝构造:共享骨骼数据,复制 CPU 蒙皮开关
        /// </summary>
        /// <param name="other">源组件</param>
        FESkin(const FESkin& other)
            :FEComponent(other)
            ,_data(other._data)
            ,_cpuSkin(other._cpuSkin)
        {}
        /// <summary>
        /// 共享骨骼数据:同一个 glTF skin 的多个 mesh 节点共享一份
        /// </summary>
        void            setData(const SkinData& data)
        {
            _data   =   data;
            /// 骨骼数据换了:输入快照与三条路径的已处理标记全部失效
            _inverseBindReady   =   false;
            _computeSkipped     =   false;
            _computeBindDirty   =   true;
            _computeBindingCount =  0;
            _computeInputStamp  =   0;
            _uploadInputStamp   =   0;
            _cpuInputStamp      =   0;
            _inputValid         =   false;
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
        inline  void    setBones(const Bones& bones)
        {
            if (_data == nullptr)
                return;
            _data->setBones(bones);
            _matrices.resize(_data->jointCount(),mat4(1.0));
            /// 关节集合变了:输入快照与三条路径的已处理标记全部失效
            _inverseBindReady   =   false;
            _computeSkipped     =   false;
            _computeBindDirty   =   true;
            _computeBindingCount =  0;
            _computeInputStamp  =   0;
            _uploadInputStamp   =   0;
            _cpuInputStamp      =   0;
            _inputValid         =   false;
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
        inline  void    setWorldRotation(const mat4r& rot)
        {
            if (_data != nullptr)
                _data->setWorldRotation(rot);
        }
        /// <summary>
        /// 纯 CPU 蒙皮开关:开启后骨骼动画系统(FESkinSys)每帧调用 skinMesh(),
        /// 把 LBS 结果写回 mesh 顶点属性并通知渲染工厂重建顶点缓冲;
        /// 此时材质应使用不做 GPU 蒙皮的普通管线(如 pbr)
        /// </summary>
        inline  void    setCpuSkin(bool on)
        {
            _cpuSkin    =   on;
        }
        /// <summary>
        /// 是否开启纯 CPU 蒙皮
        /// </summary>
        /// <returns>true 表示走 CPU 蒙皮路径</returns>
        inline  bool    cpuSkin() const
        {
            return  _cpuSkin;
        }
        /// <summary>
        /// 获取蒙皮矩阵输出缓冲(读写)
        /// </summary>
        /// <returns>storage buffer 引用</returns>
        inline  SBO&    buffer()
        {
            return  _buffer;
        }
        /// <summary>
        /// 获取蒙皮矩阵输出缓冲(只读)
        /// </summary>
        /// <returns>storage buffer 常量引用</returns>
        const   SBO&    buffer() const
        {
            return  _buffer;
        }
        /// <summary>
        /// 获取当前蒙皮矩阵数组
        /// </summary>
        /// <returns>蒙皮矩阵数组常量引用</returns>
        const   Matrices&   matrices() const
        {
            return  _matrices;
        }
        /// <summary>
        /// 只重算蒙皮矩阵(mesh 局部空间),不触碰 GPU 资源;
        /// CPU 蒙皮与 GPU 上传都以此为准。
        /// 先刷新统一输入快照,再基于快照合成,避免重复读取关节世界矩阵。
        /// </summary>
        void    updateMatrices()
        {
            collectInputs();
            updateMatricesFromInputs();
        }
        /// <summary>
        /// CPU 蒙皮前置:刷新输入快照,仅在本帧输入相对上次 CPU 蒙皮发生变化时
        /// 重算蒙皮矩阵。返回 true 后调用方继续执行 skinMesh,成功写回顶点时
        /// 需调用 markCpuUpdated()。
        /// </summary>
        bool    prepareCpuSkin()
        {
            if (_data == nullptr || meshNode() == nullptr || jointCount() == 0)
                return  false;
            collectInputs();
            if (_inputStamp == _cpuInputStamp)
                return  false;
            updateMatricesFromInputs();
            return  true;
        }
        /// <summary>
        /// 标记当前输入快照已完成 CPU 顶点写回,下次输入不变时跳过整条 CPU 蒙皮链。
        /// </summary>
        void    markCpuUpdated()
        {
            _cpuInputStamp  =   _inputStamp;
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
        /// 重算蒙皮矩阵并上传 GPU;由骨骼动画系统每帧调用。
        /// compute 不可用时的回退路径(CPU 合成 + 上传)。
        /// 输入快照未变化时在矩阵合成之前直接返回,静止骨骼不做任何链乘与上传。
        /// </summary>
        void    update()
        {
            if (_data == nullptr || meshNode() == nullptr || jointCount() == 0)
                return;
            collectInputs();
            if (_inputStamp == _uploadInputStamp)
                return;
            updateMatricesFromInputs();
            const   size_t  count   =   _matrices.size();
            const   uint64  length  =   uint64(count) * sizeof(mat4);
            if (!ensureStorage(_buffer,length,&_bufferVersion))
                return;
            if (!_buffer->update(_matrices.data(),length,0))
                return;
            _uploadInputStamp   =   _inputStamp;
        }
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
        /// 获取 GPU compute 蒙皮管线
        /// </summary>
        /// <returns>compute 管线指针(未创建时为空)</returns>
        auto    computePipeline() const
        {
            return  _computePipe;
        }
        /// <summary>
        /// 准备 GPU compute 蒙皮:确保 compute 管线/描述符/缓冲可用,
        /// 并上传本帧输入(关节世界矩阵、逆绑定矩阵、per-skin 常量)。
        /// 返回 false 表示 compute 不可用(如后端不支持 compute),调用方回退 CPU 矩阵路径。
        /// 输出缓冲与顶点着色器的 SB_Skin 共用(_buffer),无需回读 CPU。
        /// 关节世界矩阵仍由 CPU 侧 FENode 层级每帧更新(约束/IK 仍可用),
        /// compute 只负责 invMesh * worldRot * jointGlobal * inverseBind 的矩阵合成。
        /// </summary>
        bool    prepareCompute()
        {
            _computeSkipped =   false;
            if (_computeInvalid)
                return  false;
            const   size_t  count   =   jointCount();
            FENode*         node    =   meshNode();
            if (_data == nullptr || node == nullptr || count == 0)
                return  false;

            collectInputs();
            /// 当前输入已由 compute 路径处理,且逆绑定矩阵已就绪:无需上传与 dispatch
            if (_inputStamp == _computeInputStamp && _inverseBindReady)
            {
                _computeSkipped =   true;
                return  false;
            }

            if (_computeSet == nullptr)
            {
                Pipeline    pl;
                if (!ctx().device().pipelines().query("skinCompute/default",pl) || pl == nullptr)
                {
                    _computeInvalid =   true;
                    return  false;
                }
                auto    dsets   =   pl->createDSets();
                if (dsets.empty())
                {
                    _computeInvalid =   true;
                    return  false;
                }
                _computePipe        =   pl;
                _computeSet         =   dsets.front();
                _computeBindDirty   =   true;
            }

            const   uint64  length  =   uint64(count) * sizeof(mat4);
            if (!ensureStorage(_jointWorld,length)
                ||  !ensureStorage(_inverseBind,length)
                ||  !ensureStorage(_buffer,length,&_bufferVersion))
                return  false;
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

            auto&   bones   =   _data->bones();
            /// 统一输入快照使用 double 保精度,仅在真正需要上传时转换成 float
            _jointWorlds.resize(count);
            for (size_t i = 0;i < count;++i)
                _jointWorlds[i] =   mat4(_jointWorldsR[i]);

            ComputeParam    param;
            param._invMeshWorld =   mat4(_base);
            param._count        =   uint(count);

            if (!_jointWorld->update(_jointWorlds.data(),length,0))
                return  false;
            /// inverseBind 是加载时的常量,只在首次(或骨骼数据变更后)上传一次
            if (!_inverseBindReady)
            {
                _inverseBinds.resize(count);
                for (size_t i = 0;i < count;++i)
                    _inverseBinds[i]    =   mat4(bones[i].inverseBind);
                if (!_inverseBind->update(_inverseBinds.data(),length,0))
                    return  false;
                _inverseBindReady   =   true;
            }

            if (!_computeParam->update(&param,sizeof(param),0))
                return  false;

            /// 描述符只在缓冲创建/重建(首次或骨骼数变化)时更新,避免每帧 vkUpdateDescriptorSets
            if (_computeBindDirty || _computeBindingCount != count)
            {
                _computeSet->setBinding(0,{_jointWorld.get()});
                _computeSet->setBinding(1,{_inverseBind.get()});
                _computeSet->setBinding(2,{_buffer.get()});
                _computeSet->setBinding(3,{_computeParam.get()});
                _computeSet->update();
                _computeBindDirty       =   false;
                _computeBindingCount    =   count;
            }
            _computeInputStamp  =   _inputStamp;
            return  true;
        }
        /// <summary>
        /// 上一帧 prepareCompute 是否因"输入未变化"而跳过(此时调用方不应 dispatch)
        /// </summary>
        bool    computeSkipped() const
        {
            return  _computeSkipped;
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
        /// 纯 CPU 端蒙皮(LBS):单个顶点位置
        ///   权重按总和归一化(与 pbrSkin 顶点着色器的语义一致),
        ///   权重和为 0 或骨骼索引越界时保持原值
        /// 调用前需先执行 updateMatrices()
        /// </summary>
        float3  skinPoint(const float3& pos,const ushort4& jointIdx,const float4& weights) const
        {
            const   float   wsum    =   weights.x + weights.y + weights.z + weights.w;
            if (wsum <= 0.0f)
                return  pos;
            const   float   invW    =   1.0f / wsum;
            float4          result  =   float4(0.0f);
            const   float4  src     =   float4(pos.x,pos.y,pos.z,1.0f);
            for (int k = 0;k < 4;++k)
            {
                const   float   w   =   weights[k] * invW;
                if (w <= 0.0f)
                    continue;
                const   size_t  j   =   jointIdx[k];
                if (j >= _matrices.size())
                    continue;
                result  +=  _matrices[j] * src * w;
            }
            return  float3(result.x,result.y,result.z);
        }
        /// <summary>
        /// 纯 CPU 端蒙皮(LBS):单个顶点法线,结果归一化;
        /// 权重和为 0 时保持原值。调用前需先执行 updateMatrices()
        /// </summary>
        float3  skinNormal(const float3& nor,const ushort4& jointIdx,const float4& weights) const
        {
            const   float   wsum    =   weights.x + weights.y + weights.z + weights.w;
            if (wsum <= 0.0f)
                return  nor;
            const   float   invW    =   1.0f / wsum;
            float3          result  =   float3(0.0f);
            for (int k = 0;k < 4;++k)
            {
                const   float   w   =   weights[k] * invW;
                if (w <= 0.0f)
                    continue;
                const   size_t  j   =   jointIdx[k];
                if (j >= _matrices.size())
                    continue;
                result  +=  mat3(_matrices[j]) * nor * w;
            }
            const   float   length  =   glm::length(result);
            return  (length > 0.0f) ? result / length : nor;
        }
        /// <summary>
        /// 纯 CPU 端蒙皮(LBS):单个顶点位置 + 法线合并,
        /// 与分别调用 skinPoint/skinNormal 完全等价(权重按总和归一化、
        /// 逐骨骼越界与零权重判断、法线归一化均一致),
        /// 但每个骨骼矩阵只加载一次,位置(mat4*vec4)与法线(mat3*vec3)共用;
        /// 权重和为 0 时位置/法线均保持原值。
        /// 调用前需先执行 updateMatrices()
        /// </summary>
        /// <param name="pos">绑定姿态顶点位置</param>
        /// <param name="nor">绑定姿态顶点法线</param>
        /// <param name="jointIdx">骨骼索引</param>
        /// <param name="weights">蒙皮权重(未归一化)</param>
        /// <param name="outPos">输出位置</param>
        /// <param name="outNor">输出法线(已归一化)</param>
        void    skinPointNormal(   const float3& pos
                               ,   const float3& nor
                               ,   const ushort4& jointIdx
                               ,   const float4& weights
                               ,   float3& outPos
                               ,   float3& outNor) const
        {
            const   float   wsum    =   weights.x + weights.y + weights.z + weights.w;
            if (wsum <= 0.0f)
            {
                outPos  =   pos;
                outNor  =   nor;
                return;
            }
            const   float   invW    =   1.0f / wsum;
            const   float4  src     =   float4(pos.x,pos.y,pos.z,1.0f);
            float4          vPos    =   float4(0.0f);
            float3          vNor    =   float3(0.0f);
            for (int k = 0;k < 4;++k)
            {
                const   float   w   =   weights[k] * invW;
                if (w <= 0.0f)
                    continue;
                const   size_t  j   =   jointIdx[k];
                if (j >= _matrices.size())
                    continue;
                const   mat4&   m   =   _matrices[j];
                vPos    +=  m * src * w;
                vNor    +=  mat3(m) * nor * w;
            }
            outPos  =   float3(vPos.x,vPos.y,vPos.z);
            const   float   length  =   glm::length(vNor);
            outNor  =   (length > 0.0f) ? vNor / length : nor;
        }
        /// <summary>
        /// 快速路径 LBS(位置):权重已归一化、骨骼索引已夹取,内部没有任何判断,
        /// 结果与 skinPoint 完全一致(零权重项乘 0 后等价于原实现的跳过)
        /// 调用前需先执行 updateMatrices()
        /// </summary>
        float3  skinPointFast(const float3& pos,const ushort4& jointIdx,const float4& weights) const
        {
            const   mat4*   mats    =   _matrices.data();
            const   float4  src     =   float4(pos.x,pos.y,pos.z,1.0f);
            float4          result  =   mats[jointIdx.x] * src * weights.x;
            result  +=  mats[jointIdx.y] * src * weights.y;
            result  +=  mats[jointIdx.z] * src * weights.z;
            result  +=  mats[jointIdx.w] * src * weights.w;
            return  float3(result.x,result.y,result.z);
        }
        /// <summary>
        /// 快速路径 LBS(法线):权重已归一化、骨骼索引已夹取,内部没有任何判断,
        /// 结果与 skinNormal 一样做归一化
        /// 调用前需先执行 updateMatrices()
        /// </summary>
        float3  skinNormalFast(const float3& nor,const ushort4& jointIdx,const float4& weights) const
        {
            const   mat4*   mats    =   _matrices.data();
            float3          result  =   mat3(mats[jointIdx.x]) * nor * weights.x;
            result  +=  mat3(mats[jointIdx.y]) * nor * weights.y;
            result  +=  mat3(mats[jointIdx.z]) * nor * weights.z;
            result  +=  mat3(mats[jointIdx.w]) * nor * weights.w;
            const   float   length  =   glm::length(result);
            return  (length > 0.0f) ? result / length : nor;
        }
        /// <summary>
        /// 快速路径 LBS(位置 + 法线):权重已归一化、骨骼索引已夹取,内部没有任何判断;
        /// 4 个骨骼矩阵各只加载一次,位置(mat4*vec4)与法线(mat3*vec3)共用,
        /// 结果与分别调用 skinPointFast/skinNormalFast 完全一致(法线同样归一化)。
        /// 调用前需先执行 updateMatrices()
        /// </summary>
        /// <param name="pos">绑定姿态顶点位置</param>
        /// <param name="nor">绑定姿态顶点法线</param>
        /// <param name="jointIdx">夹取后的骨骼索引</param>
        /// <param name="weights">归一化后的蒙皮权重</param>
        /// <param name="outPos">输出位置</param>
        /// <param name="outNor">输出法线(已归一化)</param>
        void    skinPointNormalFast(   const float3& pos
                                   ,   const float3& nor
                                   ,   const ushort4& jointIdx
                                   ,   const float4& weights
                                   ,   float3& outPos
                                   ,   float3& outNor) const
        {
            const   mat4*   mats    =   _matrices.data();
            const   float4  src     =   float4(pos.x,pos.y,pos.z,1.0f);
            float4          vPos    =   float4(0.0f);
            float3          vNor    =   float3(0.0f);
            const   mat4&   m0      =   mats[jointIdx.x];
                            vPos    +=  m0 * src * weights.x;
                            vNor    +=  mat3(m0) * nor * weights.x;
            const   mat4&   m1      =   mats[jointIdx.y];
                            vPos    +=  m1 * src * weights.y;
                            vNor    +=  mat3(m1) * nor * weights.y;
            const   mat4&   m2      =   mats[jointIdx.z];
                            vPos    +=  m2 * src * weights.z;
                            vNor    +=  mat3(m2) * nor * weights.z;
            const   mat4&   m3      =   mats[jointIdx.w];
                            vPos    +=  m3 * src * weights.w;
                            vNor    +=  mat3(m3) * nor * weights.w;
                            outPos  =   float3(vPos.x,vPos.y,vPos.z);
            const   float   length  =   glm::length(vNor);
            outNor  =   (length > 0.0f) ? vNor / length : nor;
        }
        /// <summary>
        /// 纯 CPU 端蒙皮:把 mesh 的 POSITION/NORMAL 按骨骼权重计算后写回属性缓冲区。
        /// 绑定姿态数据在首次调用时缓存,之后每帧都基于绑定姿态重算(不会累乘);
        /// 写回后 mesh 局部包围盒随之更新,调用方(骨骼动画系统)还需通知渲染工厂
        /// 重建顶点缓冲(节点置 FLAG_PROP_MESH 并 fireChanged)。
        /// 要求:POSITION=R32G32B32_FLOAT,JOINTS_0=R16G16B16A16_UINT,
        ///       WEIGHTS_0=R32G32B32A32_FLOAT(glTF 解析器统一转换后的格式)
        /// 调用前需先执行 updateMatrices()
        /// </summary>
        bool    skinMesh(FEMesh& mesh)
        {
            if (_matrices.empty())
                return  false;
            FEAttribyteBuffer*  posBuf  =   mesh.get(IS_VERTEX_POS);
            FEAttribyteBuffer*  idxBuf  =   mesh.get(IS_VERTEX_BONE_INDEX);
            FEAttribyteBuffer*  wgtBuf  =   mesh.get(IS_VERTEX_BONE_WEIGHT);
            FEAttribyteBuffer*  nrmBuf  =   mesh.get(IS_VERTEX_NOR);
            if (posBuf == nullptr || idxBuf == nullptr || wgtBuf == nullptr)
                return  false;
            if (    posBuf->attr().format() != FMT_R32G32B32_FLOAT
                ||  idxBuf->attr().format() != FMT_R16G16B16A16_UINT
                ||  wgtBuf->attr().format() != FMT_R32G32B32A32_FLOAT)
                return  false;

            const   uint    count   =   posBuf->count();
            if (count == 0 || idxBuf->count() < count || wgtBuf->count() < count)
                return  false;

            CpuMeshData*    cache   =   queryCpuMesh(mesh);
            if (cache->positions.size() != count)
            {
                /// 缓存绑定姿态:之后的每帧都从这里重算
                const   float3* src =   reinterpret_cast<const float3*>(posBuf->data());
                cache->positions.assign(src,src + count);
                cache->normals.clear();
                if (    nrmBuf != nullptr
                    &&  nrmBuf->attr().format() == FMT_R32G32B32_FLOAT
                    &&  nrmBuf->count() >= count)
                {
                    const   float3* nsrc    =   reinterpret_cast<const float3*>(nrmBuf->data());
                    cache->normals.assign(nsrc,nsrc + count);
                }
            }

            const   ushort4*    joints  =   reinterpret_cast<const ushort4*>(idxBuf->data());
            const   float4*     weights =   reinterpret_cast<const float4*>(wgtBuf->data());

            /// 权重归一化与越界索引一次性处理,之后的每帧蒙皮不再做除法与逐骨骼判断
            const   size_t  jointLimit  =   _matrices.size();
            if (cache->skinMode == CpuMeshData::SkinCacheMode::None
                ||  cache->skinCount != count || cache->jointLimit != jointLimit)
                buildSkinCache(*cache,count,joints,weights,jointLimit);

            /// 原地写回位置/法线缓冲:直接落到缓冲存储上,省掉每帧临时数组与整块 memcpy
            Buffer  posBuffer   =   posBuf->buffer();
            Buffer  nrmBuffer   =   nrmBuf    == nullptr ? Buffer() : nrmBuf->buffer();
            uint8*  posBytes    =   posBuffer == nullptr ? nullptr  : posBuffer->data();
            uint8*  nrmBytes    =   nrmBuffer == nullptr ? nullptr  : nrmBuffer->data();
            if (posBytes == nullptr || (!cache->normals.empty() && nrmBytes == nullptr))
                return  false;

            float3*         dstPositions    =   reinterpret_cast<float3*>(posBytes);
            float3*         dstNormals      =   reinterpret_cast<float3*>(nrmBytes);
            const   bool    skinNormals     =   dstNormals != nullptr && !cache->normals.empty();
            if (cache->skinMode == CpuMeshData::SkinCacheMode::Fallback)
            {
                /// 回退路径:存在权重和 <= 0 的顶点,保留逐骨骼的越界与权重判断
                if (skinNormals)
                {
                    for (uint i = 0;i < count;++i)
                    {
                        skinPointNormal(   cache->positions[i]
                                       ,   cache->normals[i]
                                       ,   joints[i]
                                       ,   weights[i]
                                       ,   dstPositions[i]
                                       ,   dstNormals[i]);
                    }
                }
                else
                {
                    for (uint i = 0;i < count;++i)
                    {
                        dstPositions[i] =   skinPoint(cache->positions[i],joints[i],weights[i]);
                    }
                }
            }
            else
            {
                /// 快速路径:Direct 使用原始数组,Corrected 使用修正数组;
                /// 两者都已满足权重归一化与索引合法,循环内不再做任何判断
                const   bool    corrected    =   cache->skinMode == CpuMeshData::SkinCacheMode::Corrected;
                const   ushort4*    fastJoints  =   corrected ? cache->joints.data()  : joints;
                const   float4*     fastWeights =   corrected ? cache->weights.data() : weights;
                if (skinNormals)
                {
                    /// 位置与法线合并:每个骨骼矩阵只加载一次,同时算出两者
                    for (uint i = 0;i < count;++i)
                    {
                        skinPointNormalFast(   cache->positions[i]
                                           ,   cache->normals[i]
                                           ,   fastJoints[i]
                                           ,   fastWeights[i]
                                           ,   dstPositions[i]
                                           ,   dstNormals[i]);
                    }
                }
                else
                {
                    for (uint i = 0;i < count;++i)
                    {
                        dstPositions[i] =   skinPointFast(cache->positions[i],fastJoints[i],fastWeights[i]);
                    }
                }
            }

            mesh.updateAabb();
            return  true;
        }
    protected:
        /// <summary>
        /// 刷新统一输入快照:关节世界矩阵(double,与 CPU 矩阵合成同精度)与
        /// inverse(meshGlobal) * worldRotation。输入逐字节未变时不递增 stamp,
        /// 三条路径各自用已处理 stamp 判断能否跳过本帧工作。
        /// </summary>
        void    collectInputs()
        {
            const   size_t  count   =   jointCount();
            FENode*         node    =   meshNode();
            if (_data == nullptr || node == nullptr || count == 0)
                return;

            auto&   bones   =   _data->bones();
            _jointWorldsR.resize(count);
            for (size_t i = 0;i < count;++i)
            {
                FENode* joint   =   bones[i].node.get();
                _jointWorldsR[i] =   (joint == nullptr) ? mat4r(1.0) : joint->globalTransform();
            }
            _base   =   node->globalFETransform().toInverseMatrix() * _data->worldRotation();

            const   bool    same    =   _inputValid
                                    &&  _uploadedJointsR.size() == count
                                    &&  std::memcmp(_uploadedJointsR.data(),_jointWorldsR.data(),
                                                    size_t(count * sizeof(mat4r))) == 0
                                    &&  std::memcmp(&_uploadedBase,&_base,sizeof(mat4r)) == 0;
            if (same)
                return;
            _uploadedJointsR =   _jointWorldsR;
            _uploadedBase    =   _base;
            _inputValid      =   true;
            ++_inputStamp;
        }
        /// <summary>
        /// 基于已刷新的统一输入快照合成蒙皮矩阵,不再次访问 FENode 世界变换。
        /// 关节为空时保持原语义:该关节输出单位矩阵。
        /// </summary>
        void    updateMatricesFromInputs()
        {
            const   size_t  count   =   jointCount();
            if (_data == nullptr || meshNode() == nullptr || count == 0 || !_inputValid)
                return;
            _matrices.resize(count);
            auto&           bones   =   _data->bones();
            /// 向量后端在循环外选定一次:内核不做内部判断,由调用者决定走哪条路径;
            /// 优先 FMA(乘加合并),其次 AVX,都不支持时留空走标量;
            /// 选用 *To 直写版本,结果直接落到 _matrices(mat4/float),省掉中间 mat4r 临时对象
            using   SkinMulTo   =   void (*)(const mat4r&,const mat4r&,const mat4r&,mat4*);
            SkinMulTo       mulTo   =   nullptr;
            if (avxFmaSupported())
                mulTo   =   avxFmaMultiplyTo;
            else if (avxSupported())
                mulTo   =   avxMultiplyTo;
            for (size_t i = 0;i < count;++i)
            {
                FEBone&         bone    =   bones[i];
                if (bone.node == nullptr)
                {
                    _matrices[i]    =   mat4(1.0);
                    continue;
                }
                if (mulTo != nullptr)
                    mulTo(_base,_jointWorldsR[i],bone.inverseBind,&_matrices[i]);
                else
                    _matrices[i]    =   mat4(_base * _jointWorldsR[i] * bone.inverseBind);
            }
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
        /// <summary>
        /// CPU 蒙皮缓存的绑定姿态数据(按 mesh 区分)
        /// </summary>
        struct  CpuMeshData
        {
            /// <summary>
            /// 顶点数据可使用的蒙皮路径:
            ///   Direct    - 原始权重已归一化、索引合法,直接喂给快速路径;
            ///   Corrected - 使用修正后的 weights/joints 喂给快速路径;
            ///   Fallback  - 存在权重和 <= 0 的顶点,保留逐骨骼判断的回退路径。
            /// </summary>
            enum class SkinCacheMode : uint8
            {
                None        =   0,
                Direct,
                Corrected,
                Fallback
            };
            /// <summary>
            /// 对应的 mesh(为空表示未使用)
            /// </summary>
            FEMesh*         mesh    =   nullptr;
            /// <summary>
            /// 绑定姿态顶点位置缓存
            /// </summary>
            float3s         positions;
            /// <summary>
            /// 绑定姿态顶点法线缓存
            /// </summary>
            float3s         normals;
            /// <summary>
            /// 修正后的蒙皮权重(按顶点):仅 Corrected 模式生成
            /// </summary>
            float4s         weights;
            /// <summary>
            /// 夹取后的骨骼索引(按顶点):仅 Corrected 模式生成
            /// </summary>
            ushort4s        joints;
            /// <summary>
            /// 修正数组对应的顶点数(0 表示尚未建立)
            /// </summary>
            uint            skinCount   =   0;
            /// <summary>
            /// 建立修正数组时使用的骨骼数量,骨骼数量变化时需要重建
            /// </summary>
            size_t          jointLimit  =   0;
            /// <summary>
            /// 当前顶点数据对应的蒙皮路径
            /// </summary>
            SkinCacheMode   skinMode    =   SkinCacheMode::None;
        };
        /// <summary>
        /// CPU 蒙皮缓存数组类型
        /// </summary>
        using   CpuMeshes   =   std::vector<CpuMeshData>;
        /// <summary>
        /// 查询(必要时创建)指定 mesh 的 CPU 蒙皮缓存
        /// </summary>
        /// <param name="mesh">目标几何体</param>
        /// <returns>该 mesh 的缓存项指针</returns>
        CpuMeshData*    queryCpuMesh(FEMesh& mesh)
        {
            for (auto& var : _cpuMeshes)
            {
                if (var.mesh == &mesh)
                    return  &var;
            }
            _cpuMeshes.emplace_back();
            _cpuMeshes.back().mesh =   &mesh;
            return  &_cpuMeshes.back();
        }
        /// <summary>
        /// 建立(或重建)CPU 蒙皮的权重与索引修正数组:
        /// 权重按总和归一化、非正分量清零(与"跳过该骨骼"等价),
        /// 越界骨骼索引夹到 0 并把对应权重清零,使每帧蒙皮无需再做除法与判断。
        /// 权重和 <= 0 属于脏数据,此时不生成修正数组,继续走带判断的回退路径。
        /// </summary>
        /// <param name="cache">目标缓存项</param>
        /// <param name="count">顶点数量</param>
        /// <param name="joints">原始骨骼索引数组</param>
        /// <param name="weights">原始权重数组</param>
        /// <param name="jointLimit">当前蒙皮矩阵数量</param>
        void    buildSkinCache(   CpuMeshData& cache
                              ,   const uint   count
                              ,   const ushort4*joints
                              ,   const float4* weights
                              ,   const size_t  jointLimit) const
        {
            cache.weights.clear();
            cache.joints.clear();
            cache.skinCount     =   count;
            cache.jointLimit    =   jointLimit;
            cache.skinMode      =   CpuMeshData::SkinCacheMode::None;
            bool    needFix     =   false;
            for (uint i = 0;i < count;++i)
            {
                const   float4& w   =   weights[i];
                const   float   sum =   w.x + w.y + w.z + w.w;
                /// 权重和 <= 0 的顶点需要保持绑定姿态,整个 mesh 走带判断的回退路径
                if (sum <= 0.0f)
                {
                    cache.skinMode  =   CpuMeshData::SkinCacheMode::Fallback;
                    return;
                }
                const   ushort4&    j   =   joints[i];
                if (sum != 1.0f
                    ||  w.x < 0.0f || w.y < 0.0f
                    ||  w.z < 0.0f || w.w < 0.0f
                    ||  j.x >= jointLimit || j.y >= jointLimit
                    ||  j.z >= jointLimit || j.w >= jointLimit)
                    needFix =   true;
            }
            if (!needFix)
            {
                /// 原始数据已满足快速路径前提,无需分配任何修正数组
                cache.skinMode  =   CpuMeshData::SkinCacheMode::Direct;
                return;
            }
            cache.weights.resize(count);
            cache.joints.resize(count);
            for (uint i = 0;i < count;++i)
            {
                const   float4& srcW    =   weights[i];
                const   float   invW    =   1.0f / (srcW.x + srcW.y + srcW.z + srcW.w);
                float4          w       =   srcW * invW;
                ushort4         j       =   joints[i];
                if (w.x <= 0.0f)    w.x =   0.0f;
                if (w.y <= 0.0f)    w.y =   0.0f;
                if (w.z <= 0.0f)    w.z =   0.0f;
                if (w.w <= 0.0f)    w.w =   0.0f;
                if (j.x >= jointLimit)
                {
                    j.x =   0;
                    w.x =   0.0f;
                }
                if (j.y >= jointLimit)
                {
                    j.y =   0;
                    w.y =   0.0f;
                }
                if (j.z >= jointLimit)
                {
                    j.z =   0;
                    w.z =   0.0f;
                }
                if (j.w >= jointLimit)
                {
                    j.w =   0;
                    w.w =   0.0f;
                }
                cache.weights[i]    =   w;
                cache.joints[i]     =   j;
            }
            cache.skinMode  =   CpuMeshData::SkinCacheMode::Corrected;
        }
    protected:
        /// <summary>
        /// 共享骨骼数据(同一个 glTF skin 的多个 mesh 节点共用)
        /// </summary>
        SharedPtr<FESkinData>   _data;
        /// <summary>
        /// 是否开启纯 CPU 蒙皮
        /// </summary>
        bool                    _cpuSkin   =   false;
        /// <summary>
        /// 当前蒙皮矩阵数组(每个关节一个)
        /// </summary>
        Matrices                _matrices;
        /// <summary>
        /// 蒙皮矩阵输出缓冲(与顶点着色器 SB_Skin 共用)
        /// </summary>
        SBO                     _buffer;
        /// <summary>
        /// GPU compute 蒙皮资源(惰性创建):
        ///   _jointWorld / _inverseBind 为 compute 输入,_buffer 为输出(与 VS 共用),
        ///   管线/描述符不可用时置 _computeInvalid,回退 CPU 矩阵上传
        /// </summary>
        Pipeline                _computePipe;
        DSet                    _computeSet;
        UBO                     _computeParam;
        SBO                     _jointWorld;
        SBO                     _inverseBind;
        Matrices                _jointWorlds;
        Matrices                _inverseBinds;
        bool                    _computeInvalid   =   false;
        /// <summary>
        /// compute 侧状态:逆绑定矩阵是加载期常量只上传一次;
        /// 描述符只在缓冲创建/重建后更新;_computeInputStamp 记录已处理的输入版本。
        /// </summary>
        bool                    _inverseBindReady   =   false;
        bool                    _computeSkipped     =   false;
        bool                    _computeBindDirty    =   true;
        size_t                  _computeBindingCount =  0;
        uint64                  _computeInputStamp  =   0;
        /// <summary>
        /// 统一输入快照与路径已处理标记:
        ///   _jointWorldsR/_base 为当前输入,_uploadedJointsR/_uploadedBase 为上次见到的输入;
        ///   输入变化时 _inputStamp 递增,三条路径分别记录自己处理到哪个版本。
        /// </summary>
        mat4rs                  _jointWorldsR;
        mat4rs                  _uploadedJointsR;
        mat4r                   _base               =   mat4r(1.0);
        mat4r                   _uploadedBase       =   mat4r(1.0);
        bool                    _inputValid         =   false;
        uint64                  _inputStamp         =   0;
        uint64                  _uploadInputStamp   =   0;
        uint64                  _cpuInputStamp      =   0;
        /// <summary>
        /// _buffer 创建/重建版本与材质惰性绑定状态
        /// </summary>
        uint64                  _bufferVersion      =   0;
        Material                _boundMaterial;
        uint64                  _boundBufferVersion =   ~uint64(0);
        /// <summary>
        /// CPU 蒙皮的绑定姿态缓存
        /// </summary>
        CpuMeshes               _cpuMeshes;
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
