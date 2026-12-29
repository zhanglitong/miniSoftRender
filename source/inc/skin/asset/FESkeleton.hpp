#pragma     once
#include    <cstring>
#include    <vector>
#include    "../../FEContext.hpp"
#include    "../../FEMath.hpp"
#include    "../../FEObject.h"
#include    "../../FEFlags.hpp"
#include    "../../node/FENode.hpp"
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
        /// 逆绑定矩阵(绑定姿态下关节世界矩阵的逆)。
        /// CPU 侧保留双精度以避免导入与工具链精度损失;
        /// 上传 GPU 时由 FESkinPalette 在骨骼修订号变化时一次性转换为单精度
        /// </summary>
        mat4r   inverseBind   =   mat4r(1.0);
    };

    /// <summary>
    /// 骨骼绑定数组(顺序与 JOINTS_0 索引一致)
    /// </summary>
    using   Bones   =   std::vector<FEBone>;

    DEFINE_CLASS_UUID(FESkeleton,"{A4D9E2C7-6F31-4B85-9E27-C8A1D3F5B604}");
    /// <summary>
    /// 一份 glTF skin 的共享骨骼数据(glTF skins[k] 的 joints / inverseBindMatrices)。
    /// 本类只持有数据:关节绑定、朝向修正、数据修订号与脏标志;
    /// 每帧关节矩阵采集由 FESkeletonInstance 持有,palette 合成与 GPU 缓冲由 FESkinPalette 持有。
    /// 同一个 glTF skin 被多个 mesh 节点引用时(多 primitive 拆出的子节点),
    /// 这些节点各自挂一个 FESkin 组件,但共享同一份 FESkeleton;
    /// 蒙皮矩阵不能共享——skinMatrix 里的 inverse(meshGlobal) 每个节点不同。
    /// </summary>
    class   FE_API  FESkeleton  :public  FEObject
    {
    public:
        /// <summary>
        /// 共享骨骼数据状态标志:从 ObjectFlag::FLAG_LAST 起扩展,
        /// 复用 FEObject 的 _flags 位存储,不额外占内存
        /// </summary>
        enum    DataFlag : uint32_t
        {
            /// <summary>
            /// 外部标脏:关节姿态或骨骼数据已变化,运行期需重新采集输入
            /// </summary>
            DF_Dirty    =   ObjectFlag::FLAG_LAST,
        };
        /// <summary>
        /// 共享骨骼数据标志集合(与 FEObject::_flags 同一底层位宽)
        /// </summary>
        using   DataFlags   =   FEFlags<DataFlag,uint32_t>;
    public:
        IMPLEMENT_CLASS_REFLECT_MINI(FESkeleton)
    public:
        /// <summary>
        /// 构造空的共享骨骼数据(初始即脏,保证首帧采集关节输入)
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FESkeleton(FEContext& ctx)
            :FEObject(ctx)
        {
            markDirty();
        }
        /// <summary>
        /// 拷贝构造:复制骨骼数组与朝向修正
        /// </summary>
        /// <param name="other">源对象</param>
        FESkeleton(const FESkeleton& other)
            :FEObject(other)
            ,_bones(other._bones)
            ,_worldRot(other._worldRot)
            ,_revision(other._revision)
        {
            markDirty();
        }
        /// <summary>
        /// 是否已被外部标记为脏
        /// </summary>
        inline  bool    isDirty() const
        {
            return  flagsAs<DataFlags>().hasFlag(DF_Dirty);
        }
        /// <summary>
        /// 标记骨骼数据/关节姿态已变化(由外部标脏源调用)
        /// </summary>
        inline  void    markDirty()
        {
            flagsAs<DataFlags>().addFlag(DF_Dirty);
        }
        /// <summary>
        /// 清除脏标记(运行期采集链路消费后调用)
        /// </summary>
        inline  void    clearDirty()
        {
            flagsAs<DataFlags>().removeFlag(DF_Dirty);
        }
        /// <summary>
        /// 设置骨骼数组(顺序必须与 JOINTS_0 索引一致)
        /// </summary>
        /// <param name="bones">骨骼绑定数组</param>
        inline  void    setBones(const Bones& bones)
        {
            _bones  =   bones;
            ++_revision;
            markDirty();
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
        inline  const   Bones&  bones() const
        {
            return  _bones;
        }
        /// <summary>
        /// 获取骨骼数组(读写)。
        /// 注意: 直接改结构不会递增修订号,导入/加载完成后必须走 setBones()
        /// 或显式 markDirty(),否则运行期的逆绑定矩阵不会重新上传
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
            if (std::memcmp(&_worldRot,&rot,sizeof(mat4r)) == 0)
                return;
            _worldRot   =   rot;
            ++_revision;
            markDirty();
        }
        /// <summary>
        /// 获取朝向修正矩阵
        /// </summary>
        /// <returns>左乘到世界空间的朝向修正矩阵</returns>
        inline  const   mat4r&  worldRotation() const
        {
            return  _worldRot;
        }
        /// <summary>
        /// 骨骼数据版本:setBones / setWorldRotation / 反序列化改变数据时递增。
        /// 外部运行期据此判定共享输入缓冲是否需要重建/重传。
        /// </summary>
        inline  uint64  revision() const
        {
            return  _revision;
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
        /// <summary>
        /// 数据修订号(仅数据自身属性,不含任何运行期缓存)
        /// </summary>
        uint64      _revision   =   0;
    };
    /// <summary>
    /// 共享骨骼数据共享指针类型(避免与 FESkeletonXml::Skeleton 值类型同名冲突)
    /// </summary>
    using   SkeletonPtr =   SharedPtr<FESkeleton>;
}
