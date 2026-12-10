#pragma     once
#include    "FETask.hpp"
#include    <atomic>
#include    <chrono>
#include    <condition_variable>
#include    <deque>
#include    <mutex>
#include    <thread>
#include    <vector>

namespace   FE
{
    /// <summary>
    /// 任务系统:
    ///   1. addTask 后由工作线程执行 FETask::exec()
    ///   2. exec() 返回 false 表示尚未完成,任务重新入队,由工作线程继续调度
    ///   3. exec() 返回 true 后由当前工作线程立即触发 FETask::finish()
    /// 注意:finish() 在工作线程执行,不是主线程。回调里需要访问主线程独占状态
    ///       (场景树/UI/渲染)时,用 FEScene::sendRunable 投递到场景主线程执行;
    ///       若直接访问则必须自行持 FEDevice::gpuMutex 与帧循环互斥。
    ///       任务对象的最后一个引用也可能在工作线程释放。
    ///       取消语义:cancelAll()/stop() 同时取消排队中与正在执行的任务,执行体需
    ///       检查 isCanceled() 才能及时退出;任务进入终态(finish/fail/cancel)后
    ///       只触发一次对应回调,重复取消不再回调。
    ///       本类只做引用计数(FEReference),不进入场景对象体系,也不依赖 FEContext:
    ///       由 TaskMgr(SharedPtr) 持有,析构会在释放它的线程执行 stop()。
    ///       stop() 返回时所有工作线程(含被 detach 的自身)都已离开 workerLoop,因此
    ///       stop() 之后销毁对象是安全的。但调用者自身就是工作线程时无法等待自己,
    ///       那种情况(例如在工作线程释放最后一个引用触发析构)仍属未定义行为。
    /// </summary>
    class   FETaskMgr : public FEReference<FEFlags<ObjectFlag,uint32_t>>
    {
    public:
        /// 工作线程上限:防止一次创建过多线程
        static  constexpr   uint    kMaxWorkers    =   64;
        /// <summary>
        /// 构造任务管理器并启动工作线程
        /// </summary>
        /// <param name="workerCount">工作线程数量(至少 1,上限 kMaxWorkers)</param>
        /// <param name="maxPending">待执行队列上限,0 表示使用默认值 1024</param>
        explicit    FETaskMgr(uint workerCount = 1,size_t maxPending = 1024)
            :_maxPending((maxPending == 0) ? 1024 : maxPending)
        {
            _running.store(true);
            uint    count   =   (std::max<uint>)(1, workerCount);
                    count   =   (std::min<uint>)(count, kMaxWorkers);
            try
            {
                /// 预留容量:后续 push_back 不再申请内存,线程启动后不会因抛异常被就地析构
                _workers.reserve(count);
                for (uint i = 0; i < count; ++i)
                {
                    /// 先起线程再登记:线程创建失败时没有任何已启动的线程需要回收
                    std::thread     worker([this]() { workerLoop(); });
                    _activeWorkers.fetch_add(1);
                    _workers.push_back(Worker{});
                    _workers.back()._thread =   std::move(worker);
                    _workers.back()._id     =   _workers.back()._thread.get_id();
                }
            }
            catch (...)
            {
                /// 线程创建失败:先回收已经启动的线程,否则 _workers 析构时
                /// 对 joinable thread 调用 std::terminate
                stop();
                throw;
            }
        }
        /// <summary>
        /// 析构任务管理器,内部会先调用 stop() 回收所有工作线程
        /// </summary>
        virtual ~FETaskMgr()
        {
            stop();
        }
        /// <summary>
        /// 禁止拷贝构造,任务管理器不可复制
        /// </summary>
        FETaskMgr(const FETaskMgr&) = delete;
        /// <summary>
        /// 禁止拷贝赋值
        /// </summary>
        FETaskMgr&  operator = (const FETaskMgr&) = delete;
    public:
        /// <summary>
        /// 加入任务(线程安全,可在任意线程调用)
        /// </summary>
        /// <returns>false 表示被拒绝:管理器已停止/队列已满(任务会收到取消通知),
        ///          或该任务已在调度中(重复提交,不做处理)</returns>
        bool    addTask(Task task)
        {
            if (task == nullptr)
                return  false;
            /// 同一任务只允许被调度一次:重复提交会让同一对象被多个 worker 并发执行
            if (!task->trySchedule())
                return  false;
            bool    rejected    =   false;
            try
            {
                std::lock_guard<std::mutex>    lock(_mutex);
                if (!_running.load() || _pending.size() >= _maxPending)
                    rejected    =   true;
                else
                    _pending.push_back(task);
            }
            catch (...)
            {
                /// 入队失败(bad_alloc)按拒绝处理,不把异常抛给调用方
                rejected    =   true;
            }
            /// 取消回调由外部实现,必须在解锁后调用:回调里重入 addTask/cancelAll/stop
            /// 会在非递归锁上自死锁
            if (rejected)
            {
                /// 释放调度权并取消:该任务已进入终态,调用方需要重新创建任务再提交
                task->unschedule();
                cancelTask(task);
                return  false;
            }
            _cv.notify_one();
            return  true;
        }
        /// <summary>
        /// 取消所有未完成的任务(不触发完成回调),包括正在执行的任务:
        /// 执行体需自行检查 isCanceled() 提前退出,否则只能等它自然结束
        /// </summary>
        void    cancelAll()
        {
            /// 先推进取消代数:取消期间被重新入队的任务会被判为过期
            _cancelEpoch.fetch_add(1);
            std::deque<Task>    tasks;
            {
                std::lock_guard<std::mutex>    lock(_mutex);
                tasks.swap(_pending);
            }
            for (auto& task : tasks)
            {
                /// 先释放调度权,取消回调里可以重新提交该任务
                if (task != nullptr)
                    task->unschedule();
                cancelTask(task);
            }
            cancelInFlight();
        }
        /// <summary>
        /// 停止工作线程(先取消在飞任务,再等待它们返回),退出前必须先调用
        /// </summary>
        void    stop()
        {
            const   auto    self            =   std::this_thread::get_id();
            const   bool    selfIsWorker    =   isWorkerThread();
            /// 只允许一个线程执行 join,其余调用者必须等它完成后再返回;
            /// 否则先返回的一方可能立刻销毁对象,而工作线程还在运行
            int     expected    =   0;
            if (_stopState.compare_exchange_strong(expected,1))
            {
                {
                    std::lock_guard<std::mutex> lock(_stopMutex);
                    _stopOwner  =   self;
                }
                _running.store(false);
                _cv.notify_all();
                /// 先取消在飞任务:让检查 isCanceled() 的执行体尽快退出,避免 stop 无限等待
                cancelInFlight();
                for (auto& worker : _workers)
                {
                    if (!worker._thread.joinable())
                        continue;
                    /// 自身无法 join:detach 后由 _activeWorkers 确认它真正退出,
                    /// 其它调用者不会在它仍运行时提前返回
                    if (worker._thread.get_id() == self)
                    {
                        worker._thread.detach();
                        continue;
                    }
                    try
                    {
                        worker._thread.join();
                    }
                    catch (...)
                    {
                        /// 析构路径不允许抛异常
                        if (worker._thread.joinable())
                            worker._thread.detach();
                    }
                }
                /// 等所有工作线程真正退出(含被 detach 的自身)。
                /// 调用者本身就是工作线程时无法等待自己,只能跳过
                if (!selfIsWorker)
                {
                    std::unique_lock<std::mutex>    lock(_stopMutex);
                    _stopDone.wait(lock,[this]()
                    {
                        return  _activeWorkers.load() == 0;
                    });
                }
                cancelAll();
                _stopState.store(2);
                _stopDone.notify_all();
                return;
            }
            /// 工作线程不能在这里等待,否则会与正在 join 它的线程互等
            if (selfIsWorker)
                return;
            std::unique_lock<std::mutex>    lock(_stopMutex);
            /// 同一线程重入(取消回调里再调 stop)必须直接返回,否则自己等自己
            if (_stopOwner == self)
                return;
            /// 既要求 join 流程结束,也要求所有工作线程退出:
            /// 被 detach 的线程可能仍在栈上收尾
            _stopDone.wait(lock,[this]()
            {
                return  _stopState.load() == 2 && _activeWorkers.load() == 0;
            });
        }
        /// <summary>
        /// 管理器是否处于运行状态
        /// </summary>
        /// <returns>true 表示仍在接收任务</returns>
        bool    running() const
        {
            return  _running.load();
        }
        /// <summary>
        /// 是否已完全停止:join 结束且所有工作线程都已离开 workerLoop
        /// </summary>
        bool    stopped() const
        {
            return  _stopState.load() == 2 && _activeWorkers.load() == 0;
        }
    protected:
        /// <summary>
        /// 当前线程是否为工作线程(用于避免 join/等待自身)
        /// </summary>
        bool    isWorkerThread() const
        {
            const   auto    self    =   std::this_thread::get_id();
            for (const auto& worker : _workers)
            {
                /// 只读 _id:_thread 可能正被 join/detach,但两者是独立内存位置
                if (worker._id == self)
                    return  true;
            }
            return  false;
        }
        /// <summary>
        /// 取消正在执行的任务(执行体需自行检查 isCanceled() 提前退出)
        /// </summary>
        void    cancelInFlight()
        {
            std::vector<Task>   inflight;
            {
                std::lock_guard<std::mutex>    lock(_mutex);
                inflight    =   _inflight;
            }
            for (auto& task : inflight)
                cancelTask(task);
        }
        /// <summary>
        /// 工作线程主循环:取任务、跳过已取消任务、执行并按结果分发,直到收到停机指令
        /// </summary>
        void    workerLoop()
        {
            for (;;)
            {
                Task        task;
                uint32_t    epoch   =   0;
                /// 等待并取出任务:false 表示收到停机指令,线程退出
                if (!waitForTask(task,epoch))
                    return;
                if (task == nullptr)
                    continue;
                if (task->isCanceled())
                {
                    /// 入队后被外部取消:释放调度占用后直接丢弃
                    task->unschedule();
                    continue;
                }
                runTask(task,epoch);
            }
        }
        /// <summary>
        /// 等待并取出一个任务,同时记录当前取消代数
        /// </summary>
        /// <returns>false 表示管理器已停止且队列排空,工作线程应退出</returns>
        bool    waitForTask(Task& task,uint32_t& epoch)
        {
            std::unique_lock<std::mutex>    lock(_mutex);
            _cv.wait(lock,[this]()
            {
                return  !_running.load() || !_pending.empty();
            });
            if (!_running.load())
            {
                /// 线程退出前递减活跃计数并唤醒等待者:
                /// stop() 只有在计数归零后才算真正完成
                {
                    std::lock_guard<std::mutex>    stopLock(_stopMutex);
                    _activeWorkers.fetch_sub(1);
                }
                _stopDone.notify_all();
                return  false;
            }
            task    =   _pending.front();
            _pending.pop_front();
            /// 出队时记录取消代数:之后若发生 cancelAll,该任务按取消处理
            epoch   =   _cancelEpoch.load();
            return  true;
        }
        /// <summary>
        /// 执行一个任务并按结果分发:失败/重排队/完成三条路径
        /// </summary>
        void    runTask(Task& task,uint32_t epoch)
        {
            markInflight(task);
            bool    done    =   false;
            bool    failed  =   false;
            try
            {
                done    =   task->exec();
            }
            catch (...)
            {
                /// 执行体异常不能杀掉工作线程
                failed  =   true;
            }
            /// 先移出在飞表,后续通知不再重复取消
            unmarkInflight(task);
            if (failed)
            {
                failTask(task);
                return;
            }
            if (!done)
            {
                requeue(task,epoch);
                return;
            }
            complete(task,epoch);
        }
        /// <summary>
        /// 登记在飞任务:cancelAll()/stop() 才能给它设置取消标志
        /// </summary>
        void    markInflight(Task& task)
        {
            std::lock_guard<std::mutex>    lock(_mutex);
            try
            {
                _inflight.push_back(task);
            }
            catch (...)
            {
                /// 登记失败只影响取消的覆盖范围,不影响执行
            }
        }
        /// <summary>
        /// 从在飞任务表中移除已结束的任务
        /// </summary>
        void    unmarkInflight(Task& task)
        {
            std::lock_guard<std::mutex>    lock(_mutex);
            for (auto itr = _inflight.begin();itr != _inflight.end();++itr)
            {
                if (itr->get() == task.get())
                {
                    _inflight.erase(itr);
                    break;
                }
            }
        }
        /// <summary>
        /// 执行体抛异常:按失败结束,不派发完成回调,调用方用 isFailed()/code() 判断
        /// </summary>
        void    failTask(Task& task)
        {
            /// 先释放调度权,失败回调里可以重新提交
            task->unschedule();
            try
            {
                task->setCode(-1);
                task->fail();
            }
            catch (...)
            {
                /// 失败回调异常同样不能杀掉工作线程
            }
        }
        /// <summary>
        /// exec 返回 false(未完成):重新入队继续调度;停机/取消/入队失败则补取消
        /// </summary>
        void    requeue(Task& task,uint32_t epoch)
        {
            std::unique_lock<std::mutex>    lock(_mutex);
            /// 停机或本轮取消已发生:不再重新入队,补一次取消通知
            if (!_running.load() || _cancelEpoch.load() != epoch)
            {
                lock.unlock();
                task->unschedule();
                cancelTask(task);
                return;
            }
            try
            {
                _pending.push_back(task);
            }
            catch (...)
            {
                lock.unlock();
                task->unschedule();
                cancelTask(task);
                return;
            }
            /// 退让:轮询型任务不能把 worker 钉死;stop() 可通过 _running 立即唤醒
            _cv.wait_for(lock,std::chrono::milliseconds(1),[this]()
            {
                return  !_running.load();
            });
        }
        /// <summary>
        /// exec 返回 true(已完成):派发完成回调;停机/取消时代替完成回调补取消通知
        /// </summary>
        void    complete(Task& task,uint32_t epoch)
        {
            /// 任务已离开调度系统:先释放占用,回调里可以重新投递该任务
            task->unschedule();
            /// 停机/取消:补一次取消通知,避免调用方永远等不到结果
            if (!_running.load() || task->isCanceled() || _cancelEpoch.load() != epoch)
            {
                cancelTask(task);
                return;
            }
            try
            {
                task->finish();
            }
            catch (...)
            {
                /// 完成回调异常:标记为失败终态,不再二次触发回调
                task->markFailed(-1);
            }
        }
    public:
        /// <summary>
        /// 触发取消回调并吞掉异常:该路径可能来自析构,不能抛
        /// </summary>
        static  void    cancelTask(Task& task)
        {
            if (task == nullptr)
                return;
            try
            {
                task->cancel();
            }
            catch (...)
            {
                task->setCode(-1);
            }
        }
    protected:
        /// <summary>
        /// 工作线程:_id 构造后只读,供 isWorkerThread 无锁查询;
        /// _thread 只在 stop() 中 join/detach,与 _id 是独立内存位置
        /// </summary>
        struct  Worker
        {
            std::thread         _thread;
            std::thread::id     _id;
        };
    protected:
        std::mutex                  _mutex;
        std::condition_variable     _cv;
        std::deque<Task>            _pending;
        /// 正在执行的任务:供 cancelAll()/stop() 设置取消标志
        std::vector<Task>           _inflight;
        /// 取消代数:cancelAll() 递增,工作线程据此判断任务是否在取消前入队
        AtomicUint32                _cancelEpoch{0};
        /// 待执行队列上限:超过后 addTask 直接拒绝
        size_t                      _maxPending;
        /// 工作线程数组:构造后不再增删(stop 只 join/detach,不 clear)
        std::vector<Worker>         _workers;
        AtomicBool                  _running{false};
        /// 仍在 workerLoop 内的工作线程数:停止流程以它归零作为完成条件
        std::atomic<int>            _activeWorkers{0};
        /// stop 状态:0 未停止 / 1 正在 join / 2 已完成
        std::atomic<int>            _stopState{0};
        std::mutex                  _stopMutex;
        std::condition_variable     _stopDone;
        /// 执行 join 的线程(用于识别重入)
        std::thread::id             _stopOwner;
    };

    using   TaskMgr =   SharedPtr<FETaskMgr>;
}
