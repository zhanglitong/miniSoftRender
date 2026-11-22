/// test.taskmgr
/// FETaskMgr 最小修复验证(问题 1~5):
///   T1 基本调度:exec / finish 都在工作线程执行
///   T2 stop 后 addTask 直接取消,exec 不再执行
///   T3 取消回调里重入 addTask/cancelAll/stop 不自死锁(带看门狗)
///   T4 并发 stop:后到者必须等 join 结束才能返回
///   T5 取消回调抛异常被吞掉,不从 addTask/cancelAll 传出
///   T6 exec 返回 false 的任务重新入队,finish 只触发一次
///   T7 多任务并发不丢不重
///   T8 workerCount=0 回退为 1、stop 幂等、并发 stop 安全
///   T9 工作线程内部触发 stop:其它线程的 stop 必须等它真正退出 workerLoop
///   T10 exec 抛异常按失败结束:isFailed/code 生效,finish 不派发
///   T11 cancelAll 取消正在执行的任务,执行体能观察到 isCanceled
///   T12 addTask 返回值:停止后/队列满时拒绝并取消任务
///   T13 stop 会取消在飞任务,长任务不会拖住关闭
///   T14 cancel 幂等:重复取消只触发一次 onCancel
///   T15 同一任务重复提交被拒绝,执行体只运行一次
///   T16 finish 回调抛异常:任务标记失败,工作线程不受影响
/// 全部用例通过返回 0,否则返回 1

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/FETaskMgr.hpp"

#include    <atomic>
#include    <chrono>
#include    <cstdio>
#include    <cstdlib>
#include    <functional>
#include    <memory>
#include    <stdexcept>
#include    <thread>

using   namespace   FE;

namespace
{
    int     g_pass  =   0;
    int     g_fail  =   0;

    void    check(bool ok,const char* label)
    {
        if (ok)     {   ++  g_pass;     printf("[PASS] %s\n",label);    }
        else        {   ++  g_fail;     printf("[FAIL] %s\n",label);    }
        fflush(stdout);
    }
    bool    waitFlag(const std::atomic<bool>& flag,int ms)
    {
        for (int waited = 0;waited < ms;waited += 2)
        {
            if (flag.load())
                return  true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return  flag.load();
    }
    bool    waitCount(const std::atomic<int>& value,int expected,int ms)
    {
        for (int waited = 0;waited < ms;waited += 2)
        {
            if (value.load() >= expected)
                return  true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return  value.load() >= expected;
    }
    bool    waitUntil(const std::function<bool()>& pred,int ms)
    {
        for (int waited = 0;waited < ms;waited += 2)
        {
            if (pred())
                return  true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return  pred();
    }
    /// <summary>
    /// 在独立线程里执行 fn,超时未返回判定为死锁。
    /// 卡死线程无法回收,只能 detach 后继续(其持有的管理器由任务内部引用保活)
    /// </summary>
    bool    runWithTimeout(const std::function<void()>& fn,int ms)
    {
        auto    done    =   std::make_shared<std::atomic<bool>>(false);
        std::thread th([fn,done]()
        {
            fn();
            done->store(true);
        });
        if (waitFlag(*done,ms))
        {
            th.join();
            return  true;
        }
        th.detach();
        return  false;
    }
    /// <summary>
    /// 取消回调里重入管理器:旧实现 addTask 持锁回调,会自死锁
    /// </summary>
    class   ReentrantCancelTask  :   public  FETask
    {
    public:
        ReentrantCancelTask(FEContext& ctx,TaskMgr mgr,Task dummy)
            :FETask(ctx)
            ,_mgr(std::move(mgr))
            ,_dummy(std::move(dummy))
        {}
        std::atomic<int>    _hits{0};
    protected:
        bool    onCancel() override
        {
            ++_hits;
            if (_mgr != nullptr)
            {
                _mgr->addTask(_dummy);
                _mgr->cancelAll();
                _mgr->stop();
            }
            return  true;
        }
    private:
        TaskMgr     _mgr;
        Task        _dummy;
    };
    /// <summary>
    /// 取消回调抛异常:管理器必须吞掉,否则析构路径会 terminate
    /// </summary>
    class   ThrowingCancelTask  :   public  FETask
    {
    public:
        explicit    ThrowingCancelTask(FEContext& ctx)  :   FETask(ctx) {}
    protected:
        bool    onCancel() override
        {
            throw   std::runtime_error("cancel callback failure");
        }
    };
    /// <summary>
    /// 统计取消回调次数:验证 cancel 幂等
    /// </summary>
    class   CountingCancelTask  :   public  FETask
    {
    public:
        explicit    CountingCancelTask(FEContext& ctx)  :   FETask(ctx) {}
        std::atomic<int>    _hits{0};
    protected:
        bool    onCancel() override
        {
            ++_hits;
            return  true;
        }
    };
    /// ---- T1:exec / finish 都在工作线程执行 ----
    void    testBasicExecFinish(FEContext& ctx)
    {
        printf("-- T1 basic exec/finish --\n");
        TaskMgr     mgr         =   new FETaskMgr(1);
        const   auto    mainId  =   std::this_thread::get_id();
        std::atomic<bool>   execRun{false};
        std::atomic<bool>   finishRun{false};
        std::atomic<bool>   finished{false};
        std::thread::id     execId;
        std::thread::id     finishId;

        Task    task    =   new FETask(ctx);
        task->setExec([&](FETask&) -> bool
        {
            execRun.store(true);
            execId      =   std::this_thread::get_id();
            return  true;
        });
        task->setFinish([&](FETask&)
        {
            finishRun.store(true);
            finishId    =   std::this_thread::get_id();
            finished.store(true);
        });
        mgr->addTask(task);
        check(waitFlag(finished,3000),"T1: finish callback reached");
        check(execRun.load(),"T1: exec ran");
        check(execId != mainId && finishId != mainId,"T1: exec/finish run on worker thread");
        mgr->stop();
        check(!mgr->running(),"T1: running() is false after stop");
    }
    /// ---- T2:stop 后 addTask 直接取消 ----
    void    testAddAfterStop(FEContext& ctx)
    {
        printf("-- T2 addTask after stop --\n");
        TaskMgr     mgr =   new FETaskMgr(1);
        mgr->stop();
        std::atomic<bool>   execRun{false};
        Task    task    =   new FETask(ctx);
        task->setExec([&](FETask&) -> bool
        {
            execRun.store(true);
            return  true;
        });
        bool    accepted    =   mgr->addTask(task);
        check(!accepted,"T2: addTask on stopped manager returns false");
        check(task->isCanceled(),"T2: addTask on stopped manager cancels the task");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        check(!execRun.load(),"T2: canceled task never executes");
    }
    /// ---- T3:取消回调里重入 addTask/cancelAll/stop ----
    void    testReentrantCancel(FEContext& ctx)
    {
        printf("-- T3 reentrant cancel callback --\n");
        std::atomic<int>    hits{-1};
        const   bool    ok  =   runWithTimeout([&]()
        {
            TaskMgr     mgr     =   new FETaskMgr(1);
            mgr->stop();
            Task    dummy   =   new FETask(ctx);
            dummy->setExec([](FETask&) -> bool { return true; });
            ReentrantCancelTask*    raw =   new ReentrantCancelTask(ctx,mgr,dummy);
            Task    task    =   raw;
            mgr->addTask(task);
            hits.store(raw->_hits.load());
        },3000);
        check(ok,"T3: reentrant addTask/cancelAll/stop does not deadlock");
        if (ok)
            check(hits.load() == 1,"T3: onCancel invoked exactly once");
    }
    /// ---- T4:并发 stop,后到者不能提前返回 ----
    void    testConcurrentStop(FEContext& ctx)
    {
        printf("-- T4 concurrent stop --\n");
        TaskMgr     mgr =   new FETaskMgr(1);
        std::atomic<bool>   started{false};
        std::atomic<bool>   release{false};
        Task    blocker =   new FETask(ctx);
        blocker->setExec([&](FETask&) -> bool
        {
            started.store(true);
            while (!release.load())
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            return  true;
        });
        mgr->addTask(blocker);
        check(waitFlag(started,3000),"T4: blocker task started");

        std::atomic<bool>   aDone{false};
        std::atomic<bool>   bEntered{false};
        std::atomic<bool>   bDone{false};
        std::thread a([&]() { mgr->stop(); aDone.store(true); });
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        std::thread b([&]() { bEntered.store(true); mgr->stop(); bDone.store(true); });
        waitFlag(bEntered,1000);
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        check(!aDone.load(),"T4: first stop is still waiting for the blocked worker");
        check(!bDone.load(),"T4: second stop must not return before the first one joins");

        release.store(true);
        a.join();
        b.join();
        check(aDone.load() && bDone.load(),"T4: both stop calls returned after join");
    }
    /// ---- T5:取消回调抛异常被吞掉 ----
    void    testCancelException(FEContext& ctx)
    {
        printf("-- T5 cancel callback exception --\n");
        {
            TaskMgr     mgr =   new FETaskMgr(1);
            mgr->stop();
            Task    task    =   new ThrowingCancelTask(ctx);
            bool    threw   =   false;
            try
            {
                mgr->addTask(task);
            }
            catch (...)
            {
                threw   =   true;
            }
            check(!threw,"T5: onCancel exception does not escape addTask");
            check(task->isCanceled(),"T5: task still marked canceled");
            check(task->code() == -1,"T5: failure code applied by addTask path");
        }
        {
            TaskMgr     mgr =   new FETaskMgr(1);
            std::atomic<bool>   started{false};
            std::atomic<bool>   release{false};
            Task    blocker =   new FETask(ctx);
            blocker->setExec([&](FETask&) -> bool
            {
                started.store(true);
                while (!release.load())
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                return  true;
            });
            mgr->addTask(blocker);
            check(waitFlag(started,3000),"T5: blocker task started");

            Task    task    =   new ThrowingCancelTask(ctx);
            mgr->addTask(task);
            bool    threw   =   false;
            try
            {
                mgr->cancelAll();
            }
            catch (...)
            {
                threw   =   true;
            }
            check(!threw,"T5: onCancel exception does not escape cancelAll");
            check(task->code() == -1,"T5: failure code applied by cancelAll path");

            release.store(true);
            mgr->stop();
        }
    }
    /// ---- T6:exec 返回 false 的任务重新入队 ----
    void    testRequeue(FEContext& ctx)
    {
        printf("-- T6 exec returns false requeue --\n");
        TaskMgr     mgr =   new FETaskMgr(1);
        std::atomic<int>    execCount{0};
        std::atomic<int>    finishCount{0};
        std::atomic<bool>   finished{false};
        Task    task    =   new FETask(ctx);
        task->setExec([&](FETask&) -> bool
        {
            return  execCount.fetch_add(1) + 1 >= 4;
        });
        task->setFinish([&](FETask&)
        {
            ++finishCount;
            finished.store(true);
        });
        mgr->addTask(task);
        check(waitFlag(finished,3000),"T6: task finished after retries");
        check(execCount.load() == 4,"T6: exec called until it returns true");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        check(finishCount.load() == 1,"T6: finish called exactly once");
        mgr->stop();
    }
    /// ---- T7:多任务并发不丢不重 ----
    void    testManyTasks(FEContext& ctx)
    {
        printf("-- T7 many tasks --\n");
        TaskMgr     mgr =   new FETaskMgr(4);
        std::atomic<int>    done{0};
        for (int i = 0;i < 16;++i)
        {
            Task    task    =   new FETask(ctx);
            task->setExec([](FETask&) -> bool { return true; });
            task->setFinish([&](FETask&) { ++done; });
            mgr->addTask(task);
        }
        check(waitCount(done,16,5000),"T7: all 16 tasks finished");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        check(done.load() == 16,"T7: no duplicated finish");
        mgr->stop();
    }
    /// ---- T9:工作线程内部触发 stop,外部 stop 必须等它退出 ----
    void    testWorkerTriggeredStop(FEContext& ctx)
    {
        printf("-- T9 stop triggered from worker --\n");
        TaskMgr     mgr =   new FETaskMgr(1);
        std::atomic<bool>   stopReturned{false};
        std::atomic<bool>   finishTail{false};
        Task    task    =   new FETask(ctx);
        task->setExec([](FETask&) -> bool { return true; });
        task->setFinish([&](FETask&)
        {
            /// 工作线程主动 stop:自身无法 join,只能 detach
            mgr->stop();
            stopReturned.store(true);
            /// 收尾耗时:若外部 stop 提前返回,这里就来不及置位
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            finishTail.store(true);
        });
        mgr->addTask(task);
        check(waitFlag(stopReturned,3000),"T9: worker-side stop returned");
        mgr->stop();
        check(finishTail.load(),"T9: external stop waits until the detached worker leaves workerLoop");
    }
    /// ---- T10:执行体抛异常按失败结束 ----
    void    testExecException(FEContext& ctx)
    {
        printf("-- T10 exec exception --\n");
        TaskMgr     mgr =   new FETaskMgr(1);
        std::atomic<bool>   finished{false};
        std::atomic<bool>   failed{false};
        Task    task    =   new FETask(ctx);
        task->setExec([](FETask&) -> bool
        {
            throw   std::runtime_error("exec failure");
        });
        task->setFinish([&](FETask&) { finished.store(true); });
        task->setFail([&](FETask&) { failed.store(true); });
        check(mgr->addTask(task),"T10: task accepted");
        check(waitUntil([&]() { return task->isFailed(); },3000),"T10: exception marks task failed");
        check(task->code() < 0,"T10: failure code applied");
        check(failed.load(),"T10: fail callback is dispatched");
        check(!finished.load(),"T10: finish is not dispatched on failure");
        mgr->stop();
    }
    /// ---- T11:cancelAll 取消在飞任务 ----
    void    testCancelInFlight(FEContext& ctx)
    {
        printf("-- T11 cancel in-flight --\n");
        TaskMgr     mgr     =   new FETaskMgr(1);
        std::atomic<bool>   started{false};
        std::atomic<bool>   observed{false};
        Task    task    =   new FETask(ctx);
        task->setExec([&](FETask& running) -> bool
        {
            started.store(true);
            for (int i = 0;i < 5000;++i)
            {
                if (running.isCanceled())
                {
                    observed.store(true);
                    return  true;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            return  true;
        });
        check(mgr->addTask(task),"T11: long task accepted");
        check(waitFlag(started,3000),"T11: long task started");
        mgr->cancelAll();
        check(waitFlag(observed,3000),"T11: in-flight task observes isCanceled()");
        mgr->stop();
    }
    /// ---- T12:addTask 返回值与队列上限 ----
    void    testAddTaskResult(FEContext& ctx)
    {
        printf("-- T12 addTask result / queue cap --\n");
        TaskMgr     mgr     =   new FETaskMgr(1,2);
        std::atomic<bool>   started{false};
        std::atomic<bool>   release{false};
        Task    blocker =   new FETask(ctx);
        blocker->setExec([&](FETask&) -> bool
        {
            started.store(true);
            while (!release.load())
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            return  true;
        });
        check(mgr->addTask(blocker),"T12: blocker accepted");
        check(waitFlag(started,3000),"T12: worker is busy");
        Task    a   =   new FETask(ctx);
        Task    b   =   new FETask(ctx);
        Task    c   =   new FETask(ctx);
        check(mgr->addTask(a),"T12: queue slot 1 accepted");
        check(mgr->addTask(b),"T12: queue slot 2 accepted");
        check(!mgr->addTask(c),"T12: full queue rejects the task");
        check(c->isCanceled(),"T12: rejected task is canceled");
        release.store(true);
        mgr->stop();
        check(!mgr->addTask(a),"T12: addTask after stop is rejected");
    }
    /// ---- T13:stop 取消在飞任务,长任务不拖住关闭 ----
    void    testStopCancelsInFlight(FEContext& ctx)
    {
        printf("-- T13 stop cancels in-flight --\n");
        TaskMgr     mgr     =   new FETaskMgr(1);
        std::atomic<bool>   started{false};
        Task    task    =   new FETask(ctx);
        task->setExec([&](FETask& running) -> bool
        {
            started.store(true);
            for (int i = 0;i < 5000;++i)
            {
                if (running.isCanceled())
                    return  true;
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            return  true;
        });
        check(mgr->addTask(task),"T13: long task accepted");
        check(waitFlag(started,3000),"T13: long task started");
        const   auto    begin   =   std::chrono::steady_clock::now();
        mgr->stop();
        const   auto    cost    =   std::chrono::duration_cast<std::chrono::milliseconds>(
                                        std::chrono::steady_clock::now() - begin).count();
        check(cost < 1000,"T13: stop cancels in-flight work instead of waiting for it");
        check(mgr->stopped(),"T13: stopped() is true after stop returns");
    }
    /// ---- T14:cancel 幂等 ----
    void    testCancelIdempotent(FEContext& ctx)
    {
        printf("-- T14 cancel idempotent --\n");
        CountingCancelTask* raw =   new CountingCancelTask(ctx);
        Task    task    =   raw;
        check(task->cancel(),"T14: first cancel triggers onCancel");
        check(!task->cancel(),"T14: second cancel is ignored");
        check(raw->_hits.load() == 1,"T14: onCancel invoked exactly once");
        check(task->isCanceled(),"T14: canceled flag is set");
    }
    /// ---- T15:重复提交同一任务 ----
    void    testDuplicateSubmit(FEContext& ctx)
    {
        printf("-- T15 duplicate submit --\n");
        TaskMgr     mgr     =   new FETaskMgr(1);
        std::atomic<int>    runs{0};
        std::atomic<bool>   release{false};
        Task    task    =   new FETask(ctx);
        task->setExec([&](FETask&) -> bool
        {
            ++runs;
            while (!release.load())
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            return  true;
        });
        check(mgr->addTask(task),"T15: first submit accepted");
        check(!mgr->addTask(task),"T15: duplicate submit rejected");
        check(waitUntil([&]() { return runs.load() >= 1; },3000),"T15: task started");
        release.store(true);
        mgr->stop();
        check(runs.load() == 1,"T15: task executed exactly once");
    }
    /// ---- T16:finish 回调抛异常 ----
    void    testFinishThrows(FEContext& ctx)
    {
        printf("-- T16 finish callback throws --\n");
        TaskMgr     mgr =   new FETaskMgr(1);
        Task    task    =   new FETask(ctx);
        task->setExec([](FETask&) -> bool { return true; });
        task->setFinish([](FETask&) { throw std::runtime_error("finish failure"); });
        check(mgr->addTask(task),"T16: task accepted");
        check(waitUntil([&]() { return task->isFailed(); },3000),"T16: throwing finish marks task failed");
        check(task->code() < 0,"T16: failure code applied");
        mgr->stop();
        check(mgr->stopped(),"T16: manager still stops cleanly");
    }
    /// ---- T8:生命周期 ----
    void    testLifecycle(FEContext& ctx)
    {
        printf("-- T8 lifecycle --\n");
        {
            /// workerCount = 0 回退为 1
            TaskMgr     mgr =   new FETaskMgr(0);
            std::atomic<bool>   ok{false};
            Task    task    =   new FETask(ctx);
            task->setExec([](FETask&) -> bool { return true; });
            task->setFinish([&](FETask&) { ok.store(true); });
            mgr->addTask(task);
            check(waitFlag(ok,3000),"T8: workerCount 0 falls back to 1 worker");
            mgr->stop();
            mgr->stop();
            check(!mgr->running(),"T8: repeated stop is safe");
        }
        {
            /// stop 之后析构会再调一次 stop
            TaskMgr     mgr =   new FETaskMgr(1);
            mgr->stop();
            mgr =   nullptr;
            check(true,"T8: destruction after stop is safe");
        }
        {
            /// 并发 stop:两个调用者都必须正常返回
            TaskMgr     mgr =   new FETaskMgr(1);
            std::thread a([&]() { mgr->stop(); });
            std::thread b([&]() { mgr->stop(); });
            a.join();
            b.join();
            check(!mgr->running(),"T8: concurrent stop returns for both callers");
        }
    }
}

int     main()
{
    setvbuf(stdout,nullptr,_IONBF,0);
    printf("=== test.taskmgr ===\n");

    FEContext&  ctx =   FEContext::instance();

    testBasicExecFinish(ctx);
    testAddAfterStop(ctx);
    testReentrantCancel(ctx);
    testConcurrentStop(ctx);
    testCancelException(ctx);
    testRequeue(ctx);
    testManyTasks(ctx);
    testWorkerTriggeredStop(ctx);
    testExecException(ctx);
    testCancelInFlight(ctx);
    testAddTaskResult(ctx);
    testStopCancelsInFlight(ctx);
    testCancelIdempotent(ctx);
    testDuplicateSubmit(ctx);
    testFinishThrows(ctx);
    testLifecycle(ctx);

    printf("=== %d passed, %d failed ===\n",g_pass,g_fail);
    /// 跳过静态析构:残留的 detached 线程与引擎全局对象不参与退出流程
    fflush(nullptr);
    std::quick_exit((g_fail == 0) ? 0 : 1);
}
