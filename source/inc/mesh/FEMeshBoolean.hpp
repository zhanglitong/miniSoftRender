#pragma once

#include "FEMesh.hpp"

#include <condition_variable>
#include <functional>
#include <mutex>
#include <vector>

namespace FE
{
    /// <summary>
    /// FEMesh 布尔运算类型
    /// </summary>
    enum class FEBooleanOp
    {
        /// <summary>
        /// 并集 A ∪ B
        /// </summary>
        Union,
        /// <summary>
        /// 差集 A - B
        /// </summary>
        Difference,
        /// <summary>
        /// 交集 A ∩ B
        /// </summary>
        Intersection,
    };

    /// <summary>
    /// 批量布尔运算的单个任务参数
    /// </summary>
    struct  BooleanTask
    {
        /// <summary>
        /// 左操作数网格
        /// </summary>
        Mesh            _lhs;
        /// <summary>
        /// 右操作数网格
        /// </summary>
        Mesh            _rhs;
        /// <summary>
        /// 运算类型
        /// </summary>
        FEBooleanOp     _op    =   FEBooleanOp::Union;
        /// <summary>
        /// 左操作数局部到布尔空间的变换(默认单位矩阵)
        /// </summary>
        mat4r           _lhsTransform   =   mat4r(1.0);
        /// <summary>
        /// 右操作数局部到布尔空间的变换(默认单位矩阵)
        /// </summary>
        mat4r           _rhsTransform   =   mat4r(1.0);
    };
    /// <summary>
    /// 批量布尔运算的任务参数列表
    /// </summary>
    using   BooleanTasks    =   std::vector<BooleanTask>;

    /// <summary>
    /// 批量布尔运算中单个任务的结果
    /// </summary>
    struct  BooleanResult
    {
        /// <summary>
        /// 结果网格;失败时为 nullptr
        /// </summary>
        Mesh    _mesh;
        /// <summary>
        /// 结果码:0 成功,非 0 见 BooleanError
        /// </summary>
        int32   _code   =   0;
    };
    /// <summary>
    /// 批量布尔运算的结果列表,下标与提交顺序一一对应
    /// </summary>
    using   BooleanResults  =   std::vector<BooleanResult>;

    /// <summary>
    /// 批量布尔运算错误码:BooleanResult::_code 的取值
    /// </summary>
    enum    BooleanError : int32
    {
        /// <summary>
        /// 成功
        /// </summary>
        BE_OK               =   0,
        /// <summary>
        /// 输入为空或不是可做布尔的网格
        /// </summary>
        BE_INVALID_INPUT    =   1,
        /// <summary>
        /// 布尔运算失败(结果为空或非流形)
        /// </summary>
        BE_OPERATION_FAILED =   2,
        /// <summary>
        /// 任务被取消,未执行
        /// </summary>
        BE_CANCELED         =   3,
        /// <summary>
        /// 执行体抛出异常
        /// </summary>
        BE_EXCEPTION        =   4,
    };

    /// <summary>
    /// 批量布尔运算的等待模式
    /// </summary>
    enum    FEBatchRunMode
    {
        /// <summary>
        /// 自动:有回调则异步返回,无回调则同步等待(默认,保持原有行为)
        /// </summary>
        BRM_AUTO    =   0,
        /// <summary>
        /// 同步等待:全部任务完成后才返回;此时回调仍在工作线程触发
        /// </summary>
        BRM_SYNC    =   1,
        /// <summary>
        /// 异步返回:立即返回,结果通过回调或句柄的 wait/results 获取
        /// </summary>
        BRM_ASYNC   =   2,
    };

    /// <summary>
    /// 批量布尔运算句柄:任务由按批次临时创建的线程组并行调度,提供进度查询、
    /// 同步等待、结果读取与取消。批次结束即 join 回收线程,进程内不保留常驻线程。
    /// 同步模式下 runBatch 返回时全部任务已完成;异步模式下即使调用方提前丢弃
    /// 句柄,在途任务仍持有强引用并继续执行到完成。
    /// </summary>
    class   FE_API  FEMeshBooleanBatch : public FEReference<FEFlags<ObjectFlag,uint32_t>>
    {
    public:
        /// <summary>
        /// 全部任务完成回调(由最后一个任务的工作线程调用,不是主线程)
        /// </summary>
        using   Callback    =   std::function<void(FEMeshBooleanBatch&)>;
    public:
        /// <summary>
        /// 任务总数
        /// </summary>
        uint32  total() const
        {
            return  uint32(_results.size());
        }
        /// <summary>
        /// 已结束任务数(含失败与取消)
        /// </summary>
        uint32  completed() const
        {
            return  _completed.load();
        }
        /// <summary>
        /// 进度(0..1;无任务时为 1)
        /// </summary>
        float   progress() const
        {
            const   uint32  n   =   total();
            if (n == 0)
                return  1.0f;
            return  float(_completed.load()) / float(n);
        }
        /// <summary>
        /// 是否仍有任务未结束
        /// </summary>
        bool    running() const
        {
            return  _completed.load() < total();
        }
        /// <summary>
        /// 是否已请求取消
        /// </summary>
        bool    canceled() const
        {
            return  _canceled.load();
        }
        /// <summary>
        /// 失败任务数(含取消与异常任务)
        /// </summary>
        uint32  failed() const
        {
            return  _failed.load();
        }
        /// <summary>
        /// 阻塞等待全部任务结束;已完成时立即返回
        /// </summary>
        void    wait() const;
        /// <summary>
        /// 批量结果(下标与提交顺序一致;元素在其对应任务结束后有效)
        /// </summary>
        const   BooleanResults& results() const
        {
            return  _results;
        }
        /// <summary>
        /// 请求取消:未开始的任务直接标记为 BE_CANCELED,正在执行的任务自然结束
        /// </summary>
        void    cancel()
        {
            _canceled.store(true);
        }
    protected:
        friend  class   FEMeshBoolean;
        /// <summary>
        /// 执行单个任务:捕获异常并写回结果;最后一个完成任务置终态并触发回调
        /// </summary>
        /// <param name="index">任务下标</param>
        void    execute(uint32 index);
        /// <summary>
        /// 按批次组队执行全部任务:调用线程参与执行,返回前 join 其它线程,
        /// 不保留任何后台线程
        /// </summary>
        /// <param name="batch">批次对象</param>
        /// <param name="workers">并发线程数(含调用线程)</param>
        static  void    runTeam(FEMeshBooleanBatch* batch,uint workers);
    protected:
        /// <summary>
        /// 任务参数(提交时拷贝,网格按引用计数共享,仅供读取)
        /// </summary>
        BooleanTasks            _tasks;
        /// <summary>
        /// 任务结果:与 _tasks 等长,每个下标只由对应任务线程写入
        /// </summary>
        BooleanResults          _results;
        /// <summary>
        /// 上下文指针(调用方需保证批量任务全部结束前上下文有效)
        /// </summary>
        FEContext*              _ctx        =   nullptr;
        /// <summary>
        /// 全部完成回调;为空表示同步模式
        /// </summary>
        Callback                _onDone;
        /// <summary>
        /// 已完成任务数
        /// </summary>
        AtomicUint32            _completed{0};
        /// <summary>
        /// 失败任务数(含取消与异常)
        /// </summary>
        AtomicUint32            _failed{0};
        /// <summary>
        /// 取消标志:任务开始前检查,已取消的任务不再执行运算
        /// </summary>
        AtomicBool              _canceled{false};
        /// <summary>
        /// 终态标志(wait 谓词,受 _mutex 保护)
        /// </summary>
        bool                    _finished   =   false;
        /// <summary>
        /// 终态标志与等待者之间的同步原语
        /// </summary>
        mutable std::mutex              _mutex;
        mutable std::condition_variable _cv;
    };
    /// <summary>
    /// 批量布尔运算句柄别名
    /// </summary>
    using   BooleanBatch    =   SharedPtr<FEMeshBooleanBatch>;

    /// <summary>
    /// FEMesh 布尔运算工具类:把 FEMesh 转换为 manifold 实体网格做布尔计算,
    /// 结果再转换回 FEMesh(位置 + 法线 + 索引三角面)。
    /// 输入网格需为封闭流形;非流形或空网格会返回 nullptr。
    /// </summary>
    class FE_API FEMeshBoolean
    {
    public:
        /// <summary>
        /// 通用布尔运算
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="lhs">左操作数网格</param>
        /// <param name="rhs">右操作数网格</param>
        /// <param name="op">运算类型</param>
        /// <returns>结果网格;输入为空、非三角网格或非流形时返回 nullptr</returns>
        static Mesh boolean(FEContext& ctx, const FEMesh& lhs, const FEMesh& rhs, FEBooleanOp op);
        /// <summary>
        /// 通用布尔运算(带变换):先把两个操作数按矩阵变换到同一布尔空间再运算。
        /// 变换在 manifold 层应用,不修改输入网格;法线由结果几何重新生成。
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="lhs">左操作数网格</param>
        /// <param name="lhsMatrix">左操作数局部到布尔空间的变换(须可逆且行列式为正)</param>
        /// <param name="rhs">右操作数网格</param>
        /// <param name="rhsMatrix">右操作数局部到布尔空间的变换(须可逆且行列式为正)</param>
        /// <param name="op">运算类型</param>
        /// <returns>结果网格;输入无效或运算失败时返回 nullptr</returns>
        static Mesh boolean(FEContext& ctx,const FEMesh& lhs,const mat4r& lhsMatrix,
                            const FEMesh& rhs,const mat4r& rhsMatrix,FEBooleanOp op);
        /// <summary>
        /// 并集 A ∪ B
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="lhs">左操作数网格</param>
        /// <param name="rhs">右操作数网格</param>
        /// <returns>结果网格;失败返回 nullptr</returns>
        static Mesh unite(FEContext& ctx, const FEMesh& lhs, const FEMesh& rhs);
        /// <summary>
        /// 差集 A - B
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="lhs">左操作数网格</param>
        /// <param name="rhs">右操作数网格</param>
        /// <returns>结果网格;失败返回 nullptr</returns>
        static Mesh difference(FEContext& ctx, const FEMesh& lhs, const FEMesh& rhs);
        /// <summary>
        /// 差集 A - B, 其中 B 由“一个切削体 + N 个实例变换”描述:
        /// 只转换一次切削体, 按变换实例化后批量求并, 再与 A 做一次差集
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="lhs">左操作数网格</param>
        /// <param name="cutter">切削体原型网格(被各实例复用)</param>
        /// <param name="transforms">每个实例相对切削体的变换矩阵</param>
        /// <returns>结果网格;输入为空、非三角网格或非流形时返回 nullptr</returns>
        static Mesh difference(FEContext& ctx, const FEMesh& lhs, const FEMesh& cutter, const mat4rs& transforms);
        /// <summary>
        /// 交集 A ∩ B
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="lhs">左操作数网格</param>
        /// <param name="rhs">右操作数网格</param>
        /// <returns>结果网格;失败返回 nullptr</returns>
        static Mesh intersect(FEContext& ctx, const FEMesh& lhs, const FEMesh& rhs);
        /// <summary>
        /// 判断网格是否具备布尔运算所需的输入数据(位置属性 + 索引三角面)
        /// </summary>
        /// <param name="mesh">待检测网格</param>
        /// <returns>true 表示可作为布尔输入</returns>
        static bool isBooleanReady(const FEMesh& mesh);
        /// <summary>
        /// 批量布尔运算统一提交入口:任务由按批次临时创建的线程组并行执行,
        /// 批次结束即 join 回收,进程内无常驻线程。线程数按 CPU 核心数或 workerCount
        /// 自动分配,调用方无需管理线程。等待方式由 mode 显式控制:Auto 沿用旧行为
        /// (onDone 为空则同步等待,否则异步返回),Sync 强制阻塞至全部完成,
        /// Async 强制立即返回。同步时调用线程参与执行;异步时临时驱动线程组队后自行退出。
        /// 每个任务先按 BooleanTask 自带的变换矩阵把操作数变换到同一布尔空间,再直接
        /// 复用单任务 boolean() 重载,结果与其串行调用完全一致;
        /// 单个任务失败或抛异常会被捕获并写入对应 BooleanResult,不影响同批其它任务。
        /// 注意:批量任务全部结束前 ctx 必须有效;异步模式建议保留返回句柄以查询进度。
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="tasks">批量任务参数(按值拷贝,网格按引用计数共享)</param>
        /// <param name="onDone">全部完成回调;Auto 模式下为空表示同步等待</param>
        /// <param name="workerCount">并发线程数;0 表示按系统 CPU 核心数自动分配</param>
        /// <param name="mode">等待模式:Auto 由回调决定,Sync 强制同步等待,Async 强制立即返回</param>
        /// <returns>批量任务句柄;同步模式下返回时结果已就绪</returns>
        static BooleanBatch runBatch(FEContext& ctx,const BooleanTasks& tasks,FEMeshBooleanBatch::Callback onDone = nullptr,uint workerCount = 0,FEBatchRunMode mode = BRM_AUTO);
    };
}
