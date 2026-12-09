#pragma     once

#include    <atomic>
#include    <exception>
#include    <functional>
#include    <mutex>
#include    <shared_mutex>
#include    <string>
#include    <unordered_map>
#include    <utility>
#include    <vector>

#include    "FEDefine.h"

namespace   FE
{
    class   FEContext;
    class   FETaskMgr;
    class   FETopic;

    /// <summary>
    /// 主题对象引用别名:所有持有主题的位置统一使用该别名
    /// </summary>
    using   Topic       =   SharedPtr<FETopic>;
    /// <summary>
    /// 主题编号:由管理器单调递增分配,0 表示无效
    /// </summary>
    using   TopicId     =   uint64;
    /// <summary>
    /// 订阅编号:全局唯一(管理器内单调递增),0 表示无效
    /// </summary>
    using   SubId       =   uint64;
    /// <summary>
    /// 无效主题编号
    /// </summary>
    constexpr   TopicId     InvalidTopicId  =   0;
    /// <summary>
    /// 无效订阅编号
    /// </summary>
    constexpr   SubId       InvalidSubId    =   0;

    /// <summary>
    /// 主题异步任务别名:异步发布时投递到目标线程的一次性可调用体
    /// </summary>
    using   TopicJob              =   std::function<void()>;
    /// <summary>
    /// 主题名称到主题对象的索引表别名
    /// </summary>
    using   TopicMap              =   std::unordered_map<String,Topic>;
    /// <summary>
    /// 主题编号到主题对象的索引表别名
    /// </summary>
    using   TopicIdMap            =   std::unordered_map<TopicId,Topic>;
    /// <summary>
    /// 订阅编号到所属主题的映射别名
    /// </summary>
    using   TopicSubscriptionMap  =   std::unordered_map<SubId,Topic>;
    /// <summary>
    /// 64 位无符号原子计数别名:编号分配与发布序号共用
    /// </summary>
    using   AtomicUint64          =   std::atomic<uint64>;

    /// <summary>
    /// 消息发布模式
    /// </summary>
    enum    class   TopicPublishMode : uint32_t
    {
        /// <summary>
        /// 同步分发:在调用线程内完成全部订阅者回调,
        /// 返回值中的消费数量准确,消息顺序与调用顺序一致
        /// </summary>
        Sync    =   0,
        /// <summary>
        /// 异步分发:投递到已注册的任务投递器(如 FETaskMgr)后立即返回,
        /// 投递失败时自动退化为同步分发,保证消息不丢失;
        /// 多个工作线程并发消费时不保证消息顺序
        /// </summary>
        Async   =   1,
    };

    /// <summary>
    /// 主题事件:一次发布的不可变数据视图,只在回调执行期间有效,
    /// 回调返回后 _topic 指向的名称可能随主题注销而失效,需要保存请自行拷贝
    /// </summary>
    struct  FETopicEvent
    {
        /// <summary>
        /// 主题名称(以 '\0' 结尾,生命周期跟随主题对象)
        /// </summary>
        PCSTR       _topic      =   nullptr;
        /// <summary>
        /// 主题编号
        /// </summary>
        TopicId     _topicId    =   InvalidTopicId;
        /// <summary>
        /// 发布者自定义的发起者指针,可为 nullptr,生命周期由发布者保证
        /// </summary>
        void*       _sender     =   nullptr;
        /// <summary>
        /// 发布者自定义的消息参数,可为 nullptr;
        /// 异步模式下必须保证该指针在 done 回调触发前一直有效
        /// </summary>
        void*       _arg        =   nullptr;
        /// <summary>
        /// 该主题内的发布序号,从 1 开始单调递增
        /// </summary>
        uint64      _sequence   =   0;
    };

    /// <summary>
    /// 一次发布的结果统计
    /// </summary>
    struct  FETopicPublishResult
    {
        /// <summary>
        /// 已完成回调的订阅者数量(异步模式返回时为 0,准确值在 done 回调中)
        /// </summary>
        uint32      _delivered  =   0;
        /// <summary>
        /// 回调抛出异常并被捕获的订阅者数量,异常不会中断其它订阅者
        /// </summary>
        uint32      _failed     =   0;
        /// <summary>
        /// 本次发布在该主题内的序号,主题不存在时为 0
        /// </summary>
        uint64      _sequence   =   0;
        /// <summary>
        /// 是否已成功投递到异步执行队列;true 表示回调将在其它线程完成
        /// </summary>
        bool        _queued     =   false;
        /// <summary>
        /// 发布是否被接受:主题存在且分发已同步完成或已成功入队
        /// </summary>
        bool        _ok         =   false;
    };
    /// <summary>
    /// 发布结果别名:接口、参数与局部变量统一使用短名称
    /// </summary>
    using   PubResult = FETopicPublishResult;

    /// <summary>
    /// 订阅回调:参数为本次发布的只读事件视图
    /// </summary>
    using   TopicHandler       =   std::function<void(const FETopicEvent&)>;
    /// <summary>
    /// 订阅回调容器别名:清空/注销时用于批量移出回调并延迟析构
    /// </summary>
    using   TopicHandlers      =   std::vector<TopicHandler>;
    /// <summary>
    /// 错误回调:参数为主题名与被捕获的异常;
    /// 在分发线程内同步调用,不得抛异常(抛出会被吞掉)
    /// </summary>
    using   TopicErrorHandler  =   std::function<void(PCSTR,const std::exception_ptr&)>;
    /// <summary>
    /// 异步任务投递器:把一个可调用体投递到目标线程/线程池,
    /// 返回 false 表示拒绝(队列满/已停止),调用方会退化为同步分发
    /// </summary>
    using   TopicTaskPoster    =   std::function<bool(TopicJob)>;
    /// <summary>
    /// 异步发布完成回调:参数为最终的分发结果
    /// </summary>
    using   TopicDone          =   std::function<void(const PubResult&)>;

    /// <summary>
    /// 主题内部引用计数对象的标志位类型:本模块不使用标志位,
    /// 用 32 位无符号位集占位,以满足 FEReference 的模板约束
    /// </summary>
    using   TopicRefFlags      =   FEFlags<int32_t,uint32_t>;

    /// <summary>
    /// 主题对象:持有一个主题的订阅者表与分发快照。
    /// 订阅者存放在稠密槽位数组中,槽位索引与订阅编号通过哈希表互查;
    /// 分发使用版本化的不可变快照,发布线程只做一次快照引用拷贝,
    /// 订阅/取消订阅不会阻塞正在进行的回调。
    /// 本类所有成员函数线程安全,可由任意线程并发调用。
    /// </summary>
    class   FETopic :public FEReference<TopicRefFlags>
    {
    public:
        /// <summary>
        /// 订阅条目:快照中的一条不可变订阅记录
        /// </summary>
        struct  Entry
        {
            /// <summary>
            /// 订阅编号
            /// </summary>
            SubId           _id =   InvalidSubId;
            /// <summary>
            /// 模块名:为空表示接收该主题的全部发布,非空时只接收同名模块的发布
            /// </summary>
            String          _module;
            /// <summary>
            /// 订阅回调的副本,保证分发期间取消订阅不会释放正在执行的回调
            /// </summary>
            TopicHandler    _handler;
        };
        /// <summary>
        /// 快照条目容器别名
        /// </summary>
        using   Entries   =   std::vector<Entry>;
        /// <summary>
        /// 分发快照:某一版本的订阅者集合,发布线程持有其引用直至分发结束,
        /// 因此快照一旦发布就不再修改,天然免锁
        /// </summary>
        class   Snapshot :public FEReference<TopicRefFlags>
        {
        public:
            /// <summary>
            /// 快照对应的订阅表版本号
            /// </summary>
            uint64      _version    =   0;
            /// <summary>
            /// 该版本下全部有效订阅(顺序为订阅先后)
            /// </summary>
            Entries     _entries;
        };

    public:
        /// <summary>
        /// 构造主题
        /// </summary>
        /// <param name="id">主题编号</param>
        /// <param name="name">主题名称</param>
        FETopic(TopicId id,const String& name)
            :_id(id)
            ,_name(name)
        {
        }
        /// <summary>
        /// 禁止拷贝构造:主题持有锁与快照,不可复制
        /// </summary>
        FETopic(const FETopic&) = delete;
        /// <summary>
        /// 禁止拷贝赋值
        /// </summary>
        FETopic&    operator = (const FETopic&) = delete;
    public:
        /// <summary>
        /// 主题编号
        /// </summary>
        /// <returns>构造时分配的主题编号</returns>
        TopicId id() const
        {
            return  _id;
        }
        /// <summary>
        /// 主题名称
        /// </summary>
        /// <returns>主题名字符串常量引用</returns>
        auto&   name() const
        {
            return  _name;
        }
        /// <summary>
        /// 主题是否仍处于注册状态
        /// </summary>
        /// <returns>true 表示未注销</returns>
        bool    alive() const
        {
            return  _alive.load(std::memory_order_acquire);
        }
        /// <summary>
        /// 当前有效订阅者数量
        /// </summary>
        /// <returns>订阅者数量</returns>
        size_t  subscriberCount() const
        {
            LockGuard   lock(_mutex);
            return  _index.size();
        }
        /// <summary>
        /// 分配该主题内的下一个发布序号
        /// </summary>
        /// <returns>从 1 开始单调递增的序号</returns>
        uint64  nextSequence()
        {
            return  _publishSequence.fetch_add(1,std::memory_order_relaxed) + 1;
        }
        /// <summary>
        /// 添加订阅:优先复用空闲槽位,失败时不改变订阅表
        /// </summary>
        /// <param name="id">管理器分配的全局唯一订阅编号</param>
        /// <param name="handler">订阅回调</param>
        /// <param name="module">模块名,为空表示接收全部发布</param>
        /// <returns>true 表示订阅成功;主题已注销或内存不足返回 false</returns>
        bool    addSubscriber(SubId id,TopicHandler handler,PCSTR module)
        {
            /// 声明在锁之前:异常回滚时把回调移到这里,解锁后再析构,
            /// 避免用户回调捕获对象的析构函数在持锁状态下重入本模块
            TopicHandler    doomed;
            LockGuard       lock(_mutex);
            if (!_alive.load(std::memory_order_relaxed))
                return  false;
            uint32      index   =   0;
            if (!_freeSlots.empty())
            {
                index   =   _freeSlots.back();
                _freeSlots.pop_back();
            }
            else
            {
                if (_slots.size() >= static_cast<size_t>(MaxUint32))
                    return  false;
                try
                {
                    _slots.emplace_back();
                }
                catch (...)
                {
                    return  false;
                }
                index   =   static_cast<uint32>(_slots.size() - 1);
            }
            Slot&       slot    =   _slots[index];
            slot._id        =   id;
            slot._module    =   (module != nullptr) ? module : "";
            slot._handler   =   std::move(handler);
            slot._active    =   true;
            try
            {
                _index.emplace(id,index);
            }
            catch (...)
            {
                /// 回滚槽位,保证失败后订阅表仍与 _index 一致
                slot._id        =   InvalidSubId;
                slot._active    =   false;
                doomed          =   std::move(slot._handler);
                slot._handler   =   TopicHandler();
                slot._module.clear();
                try
                {
                    _freeSlots.push_back(index);
                }
                catch (...)
                {
                }
                return  false;
            }
            ++  _version;
            return  true;
        }
        /// <summary>
        /// 移除订阅:直接定位槽位并标记空闲,不移动其它槽位
        /// </summary>
        /// <param name="id">订阅编号</param>
        /// <returns>true 表示找到并移除;重复移除或主题已清空返回 false</returns>
        bool    removeSubscriber(SubId id)
        {
            /// 回调移出锁作用域后再析构,避免用户析构函数重入订阅/取消订阅
            TopicHandlers   doomed;
            LockGuard   lock(_mutex);
            auto    itr =   _index.find(id);
            if (itr == _index.end())
                return  false;
            const   uint32  index   =   itr->second;
            _index.erase(itr);
            resetSlot(_slots[index],doomed);
            try
            {
                _freeSlots.push_back(index);
            }
            catch (...)
            {
                /// 空闲表入栈失败只损失一个可复用槽位,不影响正确性
            }
            ++  _version;
            return  true;
        }
        /// <summary>
        /// 订阅是否仍然有效(与取消订阅/清空订阅并发安全)
        /// </summary>
        /// <param name="id">订阅编号</param>
        /// <returns>true 表示该订阅仍在订阅表中</returns>
        bool    hasSubscriber(SubId id) const
        {
            LockGuard   lock(_mutex);
            return  _index.find(id) != _index.end();
        }
        /// <summary>
        /// 清空全部订阅但保留主题注册状态。
        /// 被移除的回调追加到 retired,由调用方在释放锁后统一析构
        /// </summary>
        /// <param name="retired">接收被移除回调的容器,函数内只做移动不做析构</param>
        /// <returns>被清除的有效订阅数量</returns>
        uint32  clearSubscribers(TopicHandlers& retired)
        {
            LockGuard   lock(_mutex);
            uint32      count   =   0;
            _freeSlots.clear();
            for (uint32 i = 0; i < static_cast<uint32>(_slots.size()); ++i)
            {
                if (_slots[i]._active)
                    ++count;
                resetSlot(_slots[i],retired);
                try
                {
                    _freeSlots.push_back(i);
                }
                catch (...)
                {
                }
            }
            _index.clear();
            ++  _version;
            return  count;
        }
        /// <summary>
        /// 注销主题:清空订阅并置为不可用,已在分发中的快照不受影响。
        /// 被移除的回调追加到 retired,由调用方在释放锁后统一析构
        /// </summary>
        /// <param name="retired">接收被移除回调的容器,函数内只做移动不做析构</param>
        void    retire(TopicHandlers& retired)
        {
            SharedPtr<Snapshot> oldSnapshot;
            LockGuard   lock(_mutex);
            _alive.store(false,std::memory_order_release);
            for (auto& slot : _slots)
                resetSlot(slot,retired);
            _slots.clear();
            _freeSlots.clear();
            _index.clear();
            oldSnapshot =   std::move(_snapshot);
            _snapshot   =   SharedPtr<Snapshot>();
            ++  _version;
        }
        /// <summary>
        /// 获取可分发快照:版本未变化时直接复用,变化时按当前订阅表重建。
        /// 快照构建期间持有主题锁,但回调执行期间不持任何锁
        /// </summary>
        /// <returns>当前版本的只读快照;内存不足时抛出异常,由调用方处理</returns>
        SharedPtr<Snapshot> snapshot()
        {
            LockGuard   lock(_mutex);
            if (_snapshot == nullptr || _snapshot->_version != _version)
                _snapshot   =   buildSnapshot();
            return  _snapshot;
        }
    protected:
        /// <summary>
        /// 订阅槽位:活跃时按订阅编号索引,取消后清空回调等待复用
        /// </summary>
        struct  Slot
        {
            /// <summary>
            /// 订阅编号
            /// </summary>
            SubId           _id         =   InvalidSubId;
            /// <summary>
            /// 模块名
            /// </summary>
            String          _module;
            /// <summary>
            /// 订阅回调
            /// </summary>
            TopicHandler    _handler;
            /// <summary>
            /// 槽位是否被有效订阅占用
            /// </summary>
            bool            _active     =   false;
        };
        /// <summary>
        /// 订阅槽位容器别名
        /// </summary>
        using   Slots        =   std::vector<Slot>;
        /// <summary>
        /// 空闲槽位索引容器别名
        /// </summary>
        using   SlotIndices  =   std::vector<uint32>;
        /// <summary>
        /// 订阅编号到槽位索引的映射别名
        /// </summary>
        using   SlotIndexMap =   std::unordered_map<SubId,uint32>;
        /// <summary>
        /// 释放槽位内容:回调移入 retired 延迟析构,
        /// 避免用户回调捕获对象的析构函数在持锁状态下重入本模块
        /// </summary>
        /// <param name="slot">要复位的槽位</param>
        /// <param name="retired">接收被移出回调的容器</param>
        static  void    resetSlot(Slot& slot,TopicHandlers& retired)
        {
            slot._id        =   InvalidSubId;
            slot._active    =   false;
            if (slot._handler)
            {
                try
                {
                    retired.push_back(std::move(slot._handler));
                }
                catch (...)
                {
                    slot._handler   =   TopicHandler();
                }
            }
            slot._module.clear();
        }
        /// <summary>
        /// 按当前订阅表构建不可变快照(调用方必须持有 _mutex)
        /// </summary>
        /// <returns>新快照</returns>
        SharedPtr<Snapshot> buildSnapshot()
        {
            SharedPtr<Snapshot> snap(new Snapshot());
            snap->_version  =   _version;
            snap->_entries.reserve(_index.size());
            for (auto& slot : _slots)
            {
                if (!slot._active || !slot._handler)
                    continue;
                Entry   entry;
                entry._id       =   slot._id;
                entry._module   =   slot._module;
                entry._handler  =   slot._handler;
                snap->_entries.push_back(std::move(entry));
            }
            return  snap;
        }
    protected:
        /// <summary>
        /// 主题编号
        /// </summary>
        TopicId         _id     =   InvalidTopicId;
        /// <summary>
        /// 主题名称
        /// </summary>
        String          _name;
        /// <summary>
        /// 订阅表锁:保护槽位数组、索引表与快照指针
        /// </summary>
        mutable Mutex   _mutex;
        /// <summary>
        /// 稠密订阅槽位:取消订阅只置空闲标记,不搬移元素
        /// </summary>
        Slots               _slots;
        /// <summary>
        /// 空闲槽位索引栈:订阅时 O(1) 复用已释放的槽位
        /// </summary>
        SlotIndices         _freeSlots;
        /// <summary>
        /// 订阅编号到槽位索引的映射:取消订阅 O(1) 定位
        /// </summary>
        SlotIndexMap        _index;
        /// <summary>
        /// 当前版本的不可变分发快照
        /// </summary>
        SharedPtr<Snapshot> _snapshot;
        /// <summary>
        /// 订阅表版本号:每次增删订阅递增,用于判断快照是否过期
        /// </summary>
        uint64              _version        =   0;
        /// <summary>
        /// 发布序号:每次发布递增,供消费方排序与幂等判断
        /// </summary>
        AtomicUint64        _publishSequence{0};
        /// <summary>
        /// 主题是否可用:注销后拒绝新订阅与分发
        /// </summary>
        AtomicBool          _alive{true};
    };

    /// <summary>
    /// 主题分发快照的引用别名:管理器侧统一使用,避免重复书写嵌套类型
    /// </summary>
    using   TopicSnapshot = SharedPtr<FETopic::Snapshot>;

    /// <summary>
    /// 主题管理器:负责主题注册/注销、订阅/取消订阅、消息发布与全量分发。
    /// 线程模型:
    ///   1. 主题注册表由共享互斥量保护,查找走读锁,增删走写锁;
    ///   2. 每个主题的订阅表由主题自身互斥量保护;
    ///   3. 分发在锁外执行,回调中可以安全地再次订阅/取消订阅/发布;
    ///   4. 锁顺序固定为 管理器 -> 主题,主题方法绝不反向获取管理器锁。
    /// 性能:
    ///   1. 主题查找、订阅、取消订阅均为 O(1) 均摊;
    ///   2. 稳定状态下发布只做一次快照引用拷贝,不复制订阅表;
    ///   3. 订阅变化后的首次发布重建一次快照,后续发布复用。
    /// </summary>
    class   FETopicMgr
    {
    protected:
        /// <summary>
        /// 主题注册表共享互斥量别名
        /// </summary>
        using   SharedMutex =   std::shared_mutex;
        /// <summary>
        /// 主题注册表共享读锁别名
        /// </summary>
        using   ReadLock    =   std::shared_lock<SharedMutex>;
        /// <summary>
        /// 主题注册表独占写锁别名
        /// </summary>
        using   WriteLock   =   std::unique_lock<SharedMutex>;
    public:
        /// <summary>
        /// 构造空的主题管理器
        /// </summary>
        FETopicMgr()
        {
        }
        /// <summary>
        /// 析构:调用 destroy 释放全部主题。
        /// 调用前必须确保没有其它线程再访问本对象
        /// </summary>
        ~FETopicMgr()
        {
            destroy();
        }
        /// <summary>
        /// 禁止拷贝构造:管理器持有注册表与同步原语
        /// </summary>
        FETopicMgr(const FETopicMgr&) = delete;
        /// <summary>
        /// 禁止拷贝赋值
        /// </summary>
        FETopicMgr& operator = (const FETopicMgr&) = delete;
    public:
        /// <summary>
        /// 注册主题:名称已存在时直接返回已有编号,不重复创建
        /// </summary>
        /// <param name="name">主题名称,不能为空</param>
        /// <returns>主题编号,失败返回 InvalidTopicId</returns>
        TopicId registerTopic(PCSTR name)
        {
            if (name == nullptr || *name == '\0')
                return  InvalidTopicId;
            const   String  key(name);
            WriteLock    lock(_mutex);
            auto    itr =   _topics.find(key);
            if (itr != _topics.end())
                return  itr->second->id();
            const   TopicId id  =   _nextTopicId.fetch_add(1,std::memory_order_relaxed) + 1;
            if (id == InvalidTopicId)
                return  InvalidTopicId;
            try
            {
                Topic  topic(new FETopic(id,key));
                _topics.emplace(key,topic);
                _topicsById.emplace(id,topic);
            }
            catch (...)
            {
                /// 两个表必须同时存在:中途失败时回滚已插入的条目
                _topics.erase(key);
                _topicsById.erase(id);
                return  InvalidTopicId;
            }
            return  id;
        }
        /// <summary>
        /// 按名称注销主题:清空其全部订阅并移除注册表,不影响已开始的分发
        /// </summary>
        /// <param name="name">主题名称</param>
        /// <returns>true 表示找到并注销</returns>
        bool    unregisterTopic(PCSTR name)
        {
            if (name == nullptr || *name == '\0')
                return  false;
            Topic  topic;
            TopicHandlers   retired;
            {
                WriteLock    lock(_mutex);
                auto    itr =   _topics.find(String(name));
                if (itr == _topics.end())
                    return  false;
                topic   =   itr->second;
                _topics.erase(itr);
                _topicsById.erase(topic->id());
                /// 锁顺序:管理器锁内可以获取主题锁,反向不允许
                topic->retire(retired);
                eraseSubscriptions(*topic);
            }
            return  true;
        }
        /// <summary>
        /// 按编号注销主题
        /// </summary>
        /// <param name="id">主题编号</param>
        /// <returns>true 表示找到并注销</returns>
        bool    unregisterTopic(TopicId id)
        {
            if (id == InvalidTopicId)
                return  false;
            TopicHandlers   retired;
            WriteLock    lock(_mutex);
            auto    itr =   _topicsById.find(id);
            if (itr == _topicsById.end())
                return  false;
            Topic  topic   =   itr->second;
            _topicsById.erase(itr);
            _topics.erase(topic->name());
            topic->retire(retired);
            eraseSubscriptions(*topic);
            return  true;
        }
        /// <summary>
        /// 查询主题编号
        /// </summary>
        /// <param name="name">主题名称</param>
        /// <returns>主题编号,不存在返回 InvalidTopicId</returns>
        TopicId topicId(PCSTR name) const
        {
            Topic  topic   =   findTopic(name);
            return  (topic != nullptr) ? topic->id() : InvalidTopicId;
        }
        /// <summary>
        /// 主题是否已注册
        /// </summary>
        /// <param name="name">主题名称</param>
        /// <returns>true 表示存在</returns>
        bool    hasTopic(PCSTR name) const
        {
            return  findTopic(name) != nullptr;
        }
        /// <summary>
        /// 当前已注册主题数量
        /// </summary>
        /// <returns>主题数量</returns>
        size_t  topicCount() const
        {
            ReadLock    lock(_mutex);
            return  _topics.size();
        }
        /// <summary>
        /// 指定主题的订阅者数量
        /// </summary>
        /// <param name="name">主题名称</param>
        /// <returns>订阅者数量,主题不存在返回 0</returns>
        size_t  subscriberCount(PCSTR name) const
        {
            Topic  topic   =   findTopic(name);
            return  (topic != nullptr) ? topic->subscriberCount() : 0;
        }
        /// <summary>
        /// 订阅主题:主题不存在时自动注册(与 CELLTopicMgr 的订阅即创建语义一致)
        /// </summary>
        /// <param name="name">主题名称</param>
        /// <param name="handler">订阅回调,不能为空</param>
        /// <param name="module">模块名,为空表示接收全部发布</param>
        /// <returns>订阅编号,失败返回 InvalidSubId</returns>
        SubId   subscribe(PCSTR name,TopicHandler handler,PCSTR module = nullptr)
        {
            if (name == nullptr || *name == '\0' || !handler)
                return  InvalidSubId;
            Topic  topic   =   findTopic(name);
            if (topic == nullptr)
            {
                if (registerTopic(name) == InvalidTopicId)
                    return  InvalidSubId;
                topic   =   findTopic(name);
                if (topic == nullptr)
                    return  InvalidSubId;
            }
            const   SubId    sid =   _nextSubId.fetch_add(1,std::memory_order_relaxed) + 1;
            if (sid == InvalidSubId)
                return  InvalidSubId;
            try
            {
                if (!topic->addSubscriber(sid,std::move(handler),module))
                    return  InvalidSubId;
            }
            catch (...)
            {
                return  InvalidSubId;
            }
            /// 最终登记必须与主题注销/清空订阅串行:
            /// 持管理器写锁再取主题锁(与 unregisterTopic 的锁顺序一致),
            /// 重新确认主题仍注册且槽位未被并发清空,避免留下无法取消的悬挂订阅
            bool    registered  =   false;
            try
            {
                WriteLock    lock(_mutex);
                auto    itr =   _topicsById.find(topic->id());
                if (itr != _topicsById.end() && itr->second == topic && topic->hasSubscriber(sid))
                {
                    _subscribers.emplace(sid,topic);
                    registered  =   true;
                }
            }
            catch (...)
            {
                registered  =   false;
            }
            if (!registered)
            {
                topic->removeSubscriber(sid);
                return  InvalidSubId;
            }
            return  sid;
        }
        /// <summary>
        /// 取消订阅:先摘除全局登记,再释放主题槽位
        /// </summary>
        /// <param name="id">订阅编号</param>
        /// <returns>true 表示找到并取消</returns>
        bool    unsubscribe(SubId id)
        {
            if (id == InvalidSubId)
                return  false;
            Topic  topic;
            {
                WriteLock    lock(_mutex);
                auto    itr =   _subscribers.find(id);
                if (itr == _subscribers.end())
                    return  false;
                topic   =   itr->second;
                _subscribers.erase(itr);
            }
            return  (topic != nullptr) ? topic->removeSubscriber(id) : false;
        }
        /// <summary>
        /// 清空指定主题的全部订阅(保留主题注册状态)
        /// </summary>
        /// <param name="name">主题名称</param>
        /// <returns>被清除的订阅数量</returns>
        uint32  unsubscribeAll(PCSTR name)
        {
            Topic  topic   =   findTopic(name);
            if (topic == nullptr)
                return  0;
            TopicHandlers   retired;
            WriteLock    lock(_mutex);
            const   uint32  count   =   topic->clearSubscribers(retired);
            eraseSubscriptions(*topic);
            return  count;
        }
        /// <summary>
        /// 发布消息并全量分发给该主题的全部订阅者。
        /// 同步模式在调用线程完成全部分发;异步模式先投递,失败自动降级为同步。
        /// 回调异常被逐个捕获,不会中断后续订阅者,也不会抛给发布者
        /// </summary>
        /// <param name="sender">发起者指针,可为 nullptr</param>
        /// <param name="name">主题名称</param>
        /// <param name="arg">消息参数指针,可为 nullptr;异步时须保证生命周期覆盖 done</param>
        /// <param name="mode">同步/异步发布模式</param>
        /// <param name="module">模块过滤:nullptr 表示不分模块全量转发,
        ///        非空时只转发给同模块或未指定模块的订阅者</param>
        /// <param name="done">异步发布完成回调,可为空;同步模式不调用</param>
        /// <returns>本次发布的结果统计</returns>
        PubResult    publish(void* sender,PCSTR name,void* arg
                                        ,TopicPublishMode mode = TopicPublishMode::Sync
                                        ,PCSTR module = nullptr
                                        ,TopicDone done = TopicDone())
        {
            PubResult    result;
            Topic      topic;
            TopicTaskPoster         poster;
            TopicErrorHandler       onError;
            {
                ReadLock    lock(_mutex);
                if (name == nullptr || *name == '\0')
                    return  result;
                auto    itr =   _topics.find(String(name));
                if (itr == _topics.end())
                    return  result;
                topic   =   itr->second;
                poster  =   _poster;
                onError =   _errorHandler;
            }
            if (topic == nullptr || !topic->alive())
                return  result;
            const   uint64  sequence    =   topic->nextSequence();
            result._sequence    =   sequence;
            result._ok          =   true;
            if (mode == TopicPublishMode::Async && poster != nullptr)
            {
                /// 任务可能晚于管理器销毁执行:只按值捕获主题、名称与错误回调,
                /// 不捕获 this,主题引用同时保证事件中的名称指针有效
                const   String  topicName   =   topic->name();
                const   String  moduleName  =   (module != nullptr) ? module : "";
                Topic       capturedTopic   =   topic;
                TopicJob    job             =   [capturedTopic,topicName,moduleName,sender,arg,sequence,done,onError]() mutable
                {
                    PubResult       inner;
                    inner._sequence =   sequence;
                    inner._ok       =   true;
                    try
                    {
                        TopicSnapshot    snap    =   capturedTopic->snapshot();
                        dispatchSnapshot(    snap,topicName.c_str()
                                            ,capturedTopic->id()
                                            ,sender
                                            ,arg
                                            ,moduleName.empty() ? nullptr : moduleName.c_str()
                                            ,sequence
                                            ,onError
                                            ,inner);
                    }
                    catch (...)
                    {
                        inner._ok   =   false;
                    }
                    if (done)
                    {
                        try
                        {
                            done(inner);
                        }
                        catch (...)
                        {
                        }
                    }
                };
                bool    posted  =   false;
                try
                {
                    posted  =   poster(std::move(job));
                }
                catch (...)
                {
                    posted  =   false;
                }
                if (posted)
                {
                    result._queued  =   true;
                    return  result;
                }
                /// 投递被拒绝(队列满/线程池已停止)时退化为同步分发,保证不丢消息
            }
            try
            {
                TopicSnapshot    snap    =   topic->snapshot();
                dispatchSnapshot(snap
                                ,topic->name().c_str()
                                ,topic->id()
                                ,sender
                                ,arg
                                ,module
                                ,sequence
                                ,onError
                                ,result);
            }
            catch (...)
            {
                result._ok  =   false;
            }
            return  result;
        }
        /// <summary>
        /// 设置异步发布投递器。
        /// 可传入 FETaskMgr 适配器(见 makeTopicTaskPoster)或自定义事件循环投递函数;
        /// 传空则异步模式退化为同步分发
        /// </summary>
        /// <param name="poster">任务投递器</param>
        void    setTaskPoster(TopicTaskPoster poster)
        {
            WriteLock    lock(_mutex);
            _poster =   std::move(poster);
        }
        /// <summary>
        /// 设置分发异常回调:订阅者回调抛出异常时按订阅逐个通知
        /// </summary>
        /// <param name="handler">异常回调,传空表示静默忽略</param>
        void    setErrorHandler(TopicErrorHandler handler)
        {
            WriteLock    lock(_mutex);
            _errorHandler   =   std::move(handler);
        }
        /// <summary>
        /// 销毁全部主题与订阅。
        /// 不会取消已经投递到异步队列的消息,这些消息仍会完成分发
        /// </summary>
        void    destroy()
        {
            TopicMap   topics;
            /// 声明在锁之前:用户回调/投递器的析构在解锁之后执行,可安全重入管理器
            TopicHandlers   retired;
            TopicTaskPoster             oldPoster;
            TopicErrorHandler           oldError;
            {
                WriteLock    lock(_mutex);
                topics.swap(_topics);
                _topicsById.clear();
                _subscribers.clear();
                oldPoster   =   std::move(_poster);
                oldError    =   std::move(_errorHandler);
            }
            for (auto& item : topics)
            {
                if (item.second != nullptr)
                    item.second->retire(retired);
                retired.clear();
            }
        }
    protected:
        /// <summary>
        /// 按名称查找主题
        /// </summary>
        /// <param name="name">主题名称</param>
        /// <returns>主题引用,不存在返回空</returns>
        Topic   findTopic(PCSTR name) const
        {
            if (name == nullptr || *name == '\0')
                return  Topic();
            ReadLock    lock(_mutex);
            auto    itr =   _topics.find(String(name));
            if (itr == _topics.end())
                return  Topic();
            return  itr->second;
        }
        /// <summary>
        /// 从全局订阅登记中移除属于指定主题的全部条目
        /// (调用方必须持有管理器写锁)
        /// </summary>
        /// <param name="topic">目标主题</param>
        void    eraseSubscriptions(const FETopic& topic)
        {
            for (auto itr = _subscribers.begin();itr != _subscribers.end();)
            {
                if (itr->second != nullptr && itr->second->id() == topic.id())
                    itr =   _subscribers.erase(itr);
                else
                    ++  itr;
            }
        }
        /// <summary>
        /// 按快照逐个调用订阅者:不持任何锁,单个回调异常不影响其余订阅者
        /// </summary>
        /// <param name="snap">分发快照,可为空</param>
        /// <param name="topicName">主题名称</param>
        /// <param name="topicId">主题编号</param>
        /// <param name="sender">发起者</param>
        /// <param name="arg">消息参数</param>
        /// <param name="module">模块过滤条件,可为空</param>
        /// <param name="sequence">发布序号</param>
        /// <param name="onError">异常回调,可为空</param>
        /// <param name="result">分发结果统计,累加写入</param>
        static  void    dispatchSnapshot( const TopicSnapshot& snap
                                         ,PCSTR topicName
                                         ,TopicId topicId
                                         ,void* sender
                                         ,void* arg
                                         ,PCSTR module
                                         ,uint64 sequence
                                         ,const TopicErrorHandler& onError
                                         ,PubResult& result)
        {
            if (snap == nullptr)
                return;
            FETopicEvent    evt;
            evt._topic      =   topicName;
            evt._topicId    =   topicId;
            evt._sender     =   sender;
            evt._arg        =   arg;
            evt._sequence   =   sequence;
            for (auto& entry : snap->_entries)
            {
                /// 发布未指定模块时全量转发;指定模块时,未声明模块的订阅者仍可接收
                if (module != nullptr
                    && !entry._module.empty()
                    && entry._module != module)
                    continue;
                try
                {
                    entry._handler(evt);
                    ++  result._delivered;
                }
                catch (...)
                {
                    ++  result._failed;
                    if (onError)
                    {
                        try
                        {
                            onError(evt._topic,std::current_exception());
                        }
                        catch (...)
                        {
                        }
                    }
                }
            }
        }
    protected:
        /// <summary>
        /// 主题注册表锁:读多写少,使用共享互斥量
        /// </summary>
        mutable SharedMutex     _mutex;
        /// <summary>
        /// 主题名称到主题对象的映射
        /// </summary>
        TopicMap                _topics;
        /// <summary>
        /// 主题编号到主题对象的映射
        /// </summary>
        TopicIdMap              _topicsById;
        /// <summary>
        /// 订阅编号到所属主题的映射:取消订阅 O(1) 反查
        /// </summary>
        TopicSubscriptionMap    _subscribers;
        /// <summary>
        /// 主题编号分配器
        /// </summary>
        AtomicUint64            _nextTopicId{0};
        /// <summary>
        /// 订阅编号分配器
        /// </summary>
        AtomicUint64            _nextSubId{0};
        /// <summary>
        /// 异步发布投递器,为空时异步模式降级为同步
        /// </summary>
        TopicTaskPoster         _poster;
        /// <summary>
        /// 订阅者回调异常处理器
        /// </summary>
        TopicErrorHandler       _errorHandler;
    };

    /// <summary>
    /// 构造基于现有 FETaskMgr 的异步发布投递器:
    /// 每个异步发布生成一个一次性的 FETask,由任务管理器的工作线程执行分发。
    /// 注意:多工作线程并发消费不保证消息顺序;需要严格顺序时改用单线程事件循环投递器
    /// </summary>
    /// <param name="ctx">引擎上下文,任务构造需要</param>
    /// <param name="tasks">现有任务管理器,生命周期必须覆盖投递器使用期</param>
    /// <returns>可传给 FETopicMgr::setTaskPoster 的投递函数</returns>
    FE_API  TopicTaskPoster     makeTopicTaskPoster(FEContext& ctx,const SharedPtr<FETaskMgr>& tasks);
}
