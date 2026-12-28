#pragma     once
#include    <cstdint>
#include    <memory>
#include    "../../FEMath.hpp"
#include    "../asset/FESkeleton.hpp"

namespace   FE
{
    /// <summary>
    /// 蒙皮运行期关节快照(对应参考实现的 SkeletonInstance):
    /// 每帧从共享骨骼数据采集一次关节世界矩阵,供所有使用该骨骼的 mesh 节点复用。
    /// 脏信号完全来自 FESkeleton:未标脏说明关节姿态未变,直接复用上次快照,
    /// 采集成功后由本类清除脏标记(消费即清),静止骨架因此可以整体跳过蒙皮计算。
    /// </summary>
    class   FE_API  FESkeletonInstance
    {
    public:
        /// <summary>
        /// 采集本帧关节世界矩阵并清除脏标记。
        /// 由 FESkinSys 每帧对每个 FESkeleton 调用一次;未标脏时不递增采集版本
        /// </summary>
        /// <param name="data">共享骨骼数据(被消费:采集后清除其脏标记)</param>
        void    prepare(FESkeleton& data);
        /// <summary>
        /// 关节世界矩阵采集版本,仅在快照被重新采集后递增
        /// </summary>
        /// <returns>当前采集版本</returns>
        inline  uint64  jointInputStamp() const
        {
            return  _jointInputStamp;
        }
        /// <summary>
        /// 关节世界矩阵快照(float,与 compute 输入缓冲同格式)
        /// </summary>
        /// <returns>关节世界矩阵数组常量引用</returns>
        inline  const   mat4s&  jointWorlds() const
        {
            return  _jointWorlds;
        }
    protected:
        /// <summary>
        /// 单份关节世界矩阵快照(与关节数量一一对应)
        /// </summary>
        mat4s                   _jointWorlds;
        /// <summary>
        /// 关节姿态采集版本,仅在外部标脏并重新采集后递增
        /// </summary>
        uint64                  _jointInputStamp    =   0;
    };
    /// <summary>
    /// 蒙皮运行期关节快照指针类型(同一份骨骼数据的多个组件共用一份)
    /// </summary>
    using   SkeletonInstancePtr =   std::shared_ptr<FESkeletonInstance>;
}
