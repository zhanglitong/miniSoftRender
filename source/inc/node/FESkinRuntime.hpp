#pragma     once
#include    <cstdint>
#include    <memory>
#include    <vector>
#include    "../FEContext.hpp"
#include    "../FEMath.hpp"
#include    "../graphic/FEGPUBuffer.h"
#include    "FESkinData.hpp"
namespace   FE
{
    /// <summary>
    /// 确保 host visible storage buffer 存在且容量足够(蒙皮共享输入与节点输出共用)。
    /// 注意: VKGPUBuffer::update 按单个内存标志分支处理,
    /// 传组合标志(HOST_VISIBLE|HOST_COHERENT)会导致更新直接失败,
    /// 这里只传 HOST_VISIBLE_BIT,非一致内存由 flush 负责刷新
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    /// <param name="buffer">待确保的 storage buffer</param>
    /// <param name="length">所需字节数</param>
    /// <param name="recreated">输出:缓冲是否被创建或重建(内容需重新上传)</param>
    /// <returns>缓冲可用返回 true</returns>
    inline  bool    ensureHostStorage(FEContext& ctx,SBO& buffer,const uint64 length,bool* recreated = nullptr)
    {
        bool    grown   =   false;
        if (buffer == nullptr)
        {
            buffer  =   ctx.device().createSBO();
            if (buffer == nullptr || !buffer->create({length,HOST_VISIBLE_BIT}))
            {
                buffer  =   nullptr;
                return  false;
            }
            grown   =   true;
        }
        else if (buffer->cInfo()._length < length)
        {
            if (!buffer->resize(length))
            {
                buffer  =   nullptr;
                return  false;
            }
            grown   =   true;
        }
        if (recreated != nullptr)
            *recreated  =   grown;
        return  buffer != nullptr;
    }
    /// <summary>
    /// 蒙皮运行期共享输入(伴随 FESkinData,由 FESkinSys 的登记项共享持有):
    /// 只依赖关节集合的关节世界矩阵与共享 compute 输入 SBO 放在这里,
    /// 让 FESkinData 保持纯数据。
    /// 脏信号完全来自外部:仅当 FESkinData::isDirty() 为真时重新采集关节矩阵,
    /// 不做逐字节比对兜底;采集成功后由本类清除脏标记(消费即清),
    /// 下一帧未再标脏即复用上次快照,静止骨架因此可以完全跳过蒙皮计算。
    /// </summary>
    class   FE_API  FESkinRuntime
    {
    public:
        /// <summary>
        /// 采集本帧关节世界矩阵并清除脏标记。由 FESkinSys 每帧对每个 FESkinData 调用一次;
        /// 未标脏时直接复用上次快照,不递增 _jointInputStamp。
        /// </summary>
        /// <param name="data">共享骨骼数据(被消费:采集后清除其脏标记)</param>
        void    prepare(FESkinData& data);
        /// <summary>
        /// 确保共享 compute 输入缓冲可用,并只在输入/数据变化时上传:
        ///   jointWorld 每帧按需上传,inverseBind 只在骨骼数据变化后上传。
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <param name="data">共享骨骼数据(只读)</param>
        /// <returns>缓冲就绪返回 true</returns>
        bool    prepareComputeInputs(FEContext& ctx,const FESkinData& data);
        /// <summary>
        /// 当前关节世界矩阵输入版本
        /// </summary>
        inline  uint64  jointInputStamp() const
        {
            return  _jointInputStamp;
        }
        /// <summary>
        /// 共享关节世界矩阵 storage buffer
        /// </summary>
        inline  const   SBO&    jointWorldBuffer() const
        {
            return  _jointWorld;
        }
        /// <summary>
        /// 共享逆绑定矩阵 storage buffer
        /// </summary>
        inline  const   SBO&    inverseBindBuffer() const
        {
            return  _inverseBind;
        }
        /// <summary>
        /// 共享输入缓冲创建/重建版本,用于让各 FESkin 惰性刷新描述符
        /// </summary>
        inline  uint64  computeInputVersion() const
        {
            return  _computeInputVersion;
        }
    protected:
        /// <summary>
        /// 单份关节世界矩阵快照(float,与 compute 输入缓冲同格式)
        /// </summary>
        mat4s                   _jointWorlds;
        /// <summary>
        /// 逆绑定矩阵上传中转缓冲(复用容量,避免每次数据变化都堆分配)
        /// </summary>
        mat4s                   _inverseBinds;
        /// <summary>
        /// 共享 compute 输入 SBO(binding 0 / binding 1)
        /// </summary>
        SBO                     _jointWorld;
        SBO                     _inverseBind;
        /// <summary>
        /// 关节姿态输入版本,仅在外部标脏并采集后递增
        /// </summary>
        uint64                  _jointInputStamp    =   0;
        /// <summary>
        /// 关节快照已更新但尚未写入 _jointWorld
        /// </summary>
        bool                    _jointWorldDirty    =   true;
        /// <summary>
        /// 上次写入 _inverseBind 时对应的 FESkinData 修订号;
        /// 初值取无效值,保证首帧必上传
        /// </summary>
        uint64                  _inverseBindUploadRevision  =   ~uint64(0);
        /// <summary>
        /// 共享输入 SBO 创建/重建版本
        /// </summary>
        uint64                  _computeInputVersion   =   0;
    };
    /// <summary>
    /// 蒙皮运行期共享输入指针类型(同一份 FESkinData 的多个组件共用一份)
    /// </summary>
    using   SkinRuntime =   std::shared_ptr<FESkinRuntime>;
}
