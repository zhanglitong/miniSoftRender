#include    "FETopicMgr.hpp"

#include    "FETaskMgr.hpp"

#include    <utility>

namespace   FE
{
    /// <summary>
    /// 构造基于现有 FETaskMgr 的异步发布投递器:
    /// 每次投递生成一个一次性 FETask,执行体在任务管理器的工作线程内完成分发。
    /// 任务管理器拒绝(队列满/已停止)或构造任务抛异常时返回 false,
    /// 由 FETopicMgr::publish 自动退化为同步分发
    /// </summary>
    /// <param name="ctx">引擎上下文,任务构造需要</param>
    /// <param name="tasks">现有任务管理器,生命周期必须覆盖投递器使用期</param>
    /// <returns>可传给 FETopicMgr::setTaskPoster 的投递函数</returns>
    TopicTaskPoster     makeTopicTaskPoster(FEContext& ctx,const TaskMgr& tasks)
    {
        if (tasks == nullptr)
            return  TopicTaskPoster();
        /// 持有引用保证任务管理器在投递器使用期内存活;裸指针用于调用非 const 接口
        TaskMgr     holder  =   tasks;
        FETaskMgr*  manager =   holder.get();
        return  [&ctx,holder,manager](TopicJob job) -> bool
        {
            if (!job || manager == nullptr || !manager->running())
                return  false;
            try
            {
                Task    task    =   new FETask(ctx);
                task->setName("topic.dispatch");
                task->setExec([job = std::move(job)](FETask&) -> bool
                {
                    job();
                    return  true;
                });
                return  manager->addTask(task);
            }
            catch (...)
            {
                return  false;
            }
        };
    }
}
