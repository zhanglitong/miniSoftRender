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
    /// 蒙皮运行期共享输入(伴随 FESkinData,由 FESkinSys 的登记项共享持有):
    /// 只依赖关节集合的关节世界矩阵与共享 compute 输入 SBO 放在这里,
    /// 让 FESkinData 保持纯数据。
    /// 脏信号完全来自外部:仅当 FESkinData::isDirty() 为真时重新采集关节矩阵,
    /// 不做逐字节比对兜底,也不清除脏标记(由外部显式 clearDirty())。
    /// </summary>
    class   FE_API  FESkinRuntime
    {
    public:
        /// <summary>
        /// 标记本帧已采集。同一份骨骼数据被多个蒙皮组件共享时,
        /// 调用方据此保证每帧只标脏、采集一次,无需额外的哈希去重表。
        /// </summary>
        /// <param name="frame">当前帧号(由骨骼动画系统单调递增)</param>
        /// <returns>true 表示本帧尚未采集,需要执行 prepare</returns>
        inline  bool    beginFrame(uint64 frame)
        {
            if (_preparedFrame == frame)
                return  false;
            _preparedFrame  =   frame;
            return  true;
        }
        /// <summary>
        /// 采集本帧关节世界矩阵。由 FESkinSys 每帧对每个 FESkinData 调用一次;
        /// 未标脏时直接复用上次快照,不递增 _jointInputStamp;标脏时也不清除 DF_Dirty。
        /// </summary>
        /// <param name="data">共享骨骼数据</param>
        void    prepare(FESkinData& data);
        /// <summary>
        /// 确保共享 compute 输入缓冲可用,并只在输入/数据变化时上传:
        ///   jointWorld 每帧按需上传,inverseBind 只在骨骼数据变化后上传。
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <param name="data">共享骨骼数据</param>
        /// <returns>缓冲就绪返回 true</returns>
        bool    prepareComputeInputs(FEContext& ctx,FESkinData& data);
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
        /// 共享 compute 输入 SBO(binding 0 / binding 1)
        /// </summary>
        SBO                     _jointWorld;
        SBO                     _inverseBind;
        /// <summary>
        /// 关节姿态输入版本,仅在外部标脏并采集后递增
        /// </summary>
        uint64                  _jointInputStamp    =   0;
        /// <summary>
        /// 上次写入 _jointWorld 时对应的 _jointInputStamp
        /// </summary>
        uint64                  _jointWorldUploadStamp  =   0;
        /// <summary>
        /// 上次写入 _inverseBind 时对应的 FESkinData 修订号;
        /// 初值取无效值,保证首帧必上传
        /// </summary>
        uint64                  _inverseBindUploadRevision  =   ~uint64(0);
        /// <summary>
        /// 共享输入 SBO 创建/重建版本
        /// </summary>
        uint64                  _computeInputVersion   =   0;
        /// <summary>
        /// 最近一次采集对应的帧号(~0 表示尚未采集)
        /// </summary>
        uint64                  _preparedFrame         =   ~uint64(0);
    };
    /// <summary>
    /// 蒙皮运行期共享输入指针类型(同一份 FESkinData 的多个组件共用一份)
    /// </summary>
    using   SkinRuntime =   std::shared_ptr<FESkinRuntime>;
}
