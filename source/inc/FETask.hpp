#pragma     once
#include    <atomic>
#include    <functional>
#include    "FEMath.hpp"
#include    "FEObject.h"
#include    "FEProgress.hpp"
#include    "FEBuffer.hpp"
#include    "FEReaderHelper.hpp"
#include    "FEWriterHelper.hpp"
namespace   FE
{
    enum TaskState : uint32_t
    {
        TS_Waiting,
        TS_Run,
        TS_Pause,
        TS_Finished,
        /// 执行体抛异常:任务以失败结束,不派发完成回调
        TS_Failed,
        TS_Max,
    };
    using   AtomicState    =   std::atomic<TaskState>;
    /// 跨线程同步标志位:单一原子字承载,后续新增状态只加位,
    /// 不再逐个增殖 atomic<bool> 成员
    enum TaskFlag : uint32_t
    {
        /// 已请求取消:执行体经 isCanceled() 观测后提前退出
        TF_Canceled     =   1 << 0,
        /// 终态已定:finish/fail/cancel 只有最先到达的一个生效
        TF_Terminal     =   1 << 1,
        /// 调度占用中:防止同一任务被重复提交并发执行
        TF_Scheduled    =   1 << 2,
    };
    /// <summary>
    /// 内置变量
    /// </summary>
    constexpr   const char* TBCXSerialize    =   "CTXSerialize";
    /// <summary>
    /// 读取时是否合并内容相同的材质(true 开启,默认开启)
    /// </summary>
    constexpr   const char* TBCXDedupMaterials  =   "CTXDedupMaterials";
    /// <summary>
    /// 读取时是否按内容指纹复用网格(true 开启;默认关闭,
    /// 内容哈希需遍历全部顶点数据,大批量模型上开销明显且命中率通常为 0)
    /// </summary>
    constexpr   const char* TBCXMeshDedup       =   "CTXMeshDedup";
    /// <summary>
    /// Task Buildin Param
    /// 内置参数
    /// </summary>
    constexpr   const char* TBWriteFile      =   "TBWriteFile";
    constexpr   const char* TBWriteBuffer    =   "TBWriteBuffer";
    /// <summary>
    /// Task Buildin Param
    /// 内置参数
    /// </summary>
    constexpr   const char* TBReadFiles     =   "TBReadFiles";
    constexpr   const char* TBReadBuffers   =   "TBReadBuffers";

    using   TaskParam   =   std::variant<std::monostate,bool,int16_t,uint16_t,uint32_t,int32_t,uint64_t,int64_t,float,double
                                        ,String,Strings
                                        ,Object,Objects,Buffer,Buffers
                                        ,FESerializeCtx*
                                        ,FEWriterPtr
                                        >;
    using   TaskParams  =   std::map<String,TaskParam>;


    class   FE_API  FETask :public FEProgress
    {
    public:
        /// <summary>
        /// 执行体(工作线程调用)
        /// </summary>
        /// <returns>true 表示任务已完成,false 表示未完成,任务系统会继续调度</returns>
        using   ExecFunc    =   std::function<bool(FETask&)>;
        /// <summary>
        /// 完成回调(任务完成后由工作线程立即调用,不是主线程)
        /// </summary>
        using   FinishFunc  =   std::function<void(FETask&)>;
        /// <summary>
        /// 失败回调(执行体抛异常后由工作线程调用,不是主线程)
        /// </summary>
        using   FailFunc    =   std::function<void(FETask&)>;
    protected:
        /// <summary>
        /// 任务状态:工作线程与主线程都会访问,使用原子变量
        /// </summary>
        AtomicState _state{TS_Waiting};
        /// <summary>
        /// 跨线程同步标志(TF_*):一个原子字承载多个标志位,
        /// 取消+终态可以在一次原子操作中同时置位;
        /// 后续新增状态只加 TF_ 位,不再增殖 atomic<bool> 成员。
        /// 命名避让基类 FEReference 的非原子 _flags(对象标志,主线程专用)
        /// </summary>
        AtomicUint32    _syncFlags{0};
        /// <summary>
        /// 如果是reader,则是结果
        /// 如果是writer,则是被操作对象
        /// </summary>
        Objects     _objects;
        /// <summary>
        /// _code >= 0 ,成功, _code < 0 失败。工作线程写、主线程读,使用原子变量
        /// </summary>
        AtomicInt64 _code{0};
        /// <summary>
        /// 正常情况下
        /// </summary>
        TaskParams  _param;
        /// <summary>
        /// 任务名称，方便调试使用,无实际业务价值
        /// </summary>
        String      _name;
        /// <summary>
        /// 自定义执行体(工作线程)
        /// </summary>
        ExecFunc    _execFunc;
        /// <summary>
        /// 自定义完成回调(工作线程)
        /// </summary>
        FinishFunc  _finishFunc;
        /// <summary>
        /// 自定义失败回调(工作线程)
        /// </summary>
        FailFunc    _failFunc;
    public:
        FETask(FEContext& ctx)
            :FEProgress(ctx)
        {
        }
        FETask(const FETask& other)
            :FEProgress(other)
            ,_state(other._state.load())
            /// _scheduled 不拷贝:副本是独立对象,不能被原对象的调度状态占用
            ,_syncFlags(other._syncFlags.load() & ~uint32_t(TF_Scheduled))
            ,_objects(other._objects)
            ,_code(other._code.load())
            ,_param(other._param)
            ,_execFunc(other._execFunc)
            ,_finishFunc(other._finishFunc)
            ,_failFunc(other._failFunc)
        {
        }
        /// <summary>
        /// 每一次任务执行前都应调用 reset() 清理状态,避免上次执行的残留影响本次执行
        /// </summary>
        /// <returns></returns>
        inline  auto&   reset()
        {
            _state.store(TS_Waiting);
            _syncFlags.store(0);
            _code.store(0);
            _param.clear();
            _execFunc   =   {};
            _finishFunc =   {};
            _failFunc   =   {};
            return  *this;
        }
        /// <summary>
        /// 获取任务名称
        /// </summary>
        /// <returns>任务名称</returns>
        const   String& name() const
        {
            return  _name;
        }

        /// <summary>
        /// 设置任务名称
        /// </summary>
        /// <param name="name">任务名称</param>
        /// <returns>自身引用,支持链式调用</returns>
        inline  auto&   setName(const String& name)
        {
            _name   =   name;
            return  *this;
        }
        /// <summary>
        /// 设置执行体(工作线程中执行)
        /// </summary>
        inline  auto&   setExec(ExecFunc func)
        {
            _execFunc   =   std::move(func);
            return  *this;
        }
        /// <summary>
        /// 设置完成回调(工作线程中执行)
        /// </summary>
        inline  auto&   setFinish(FinishFunc func)
        {
            _finishFunc =   std::move(func);
            return  *this;
        }
        /// <summary>
        /// 设置失败回调(工作线程中执行)
        /// </summary>
        inline  auto&   setFail(FailFunc func)
        {
            _failFunc   =   std::move(func);
            return  *this;
        }
        /// <summary>
        /// 任务是否已完成
        /// </summary>
        inline  bool    isFinished() const
        {
            return  _state.load() == TS_Finished;
        }
        /// <summary>
        /// 任务是否以失败结束(执行体抛异常)
        /// </summary>
        inline  bool    isFailed() const
        {
            return  _state.load() == TS_Failed;
        }
        /// <summary>
        /// 是否已被取消
        /// </summary>
        inline  bool    isCanceled() const
        {
            return  testFlag(TF_Canceled);
        }
        /// <summary>
        /// 结果码:>= 0 成功,< 0 失败
        /// </summary>
        inline  int64   code() const
        {
            return  _code.load();
        }
        /// <summary>
        /// 设置任务结果码
        /// </summary>
        /// <param name="code">结果码,负值通常表示失败</param>
        /// <returns>自身引用,支持链式调用</returns>
        inline  auto&   setCode(int64 code)
        {
            _code.store(code);
            return  *this;
        }
        // <summary>
        /// 任务执行体,系统会优先调用该函数执行任务，如果返回false
        /// 任务会调用  _evtRun;
        /// </summary>
        /// <returns>返回true,说明是已经执行了任务，如果false 系统会认为任务还没有执行,会调用任务管理继续执行任务</returns>
        inline  bool    exec()
        {
            /// 已进入终态(完成/失败/取消)的任务不再执行
            if (testFlag(TF_Terminal))
                return  true;
            /// 只在未进入终态时把状态推进到运行中:避免覆盖 cancel 写入的 TS_Finished
            for (;;)
            {
                TaskState   state   =   _state.load();
                if (state == TS_Finished || state == TS_Failed)
                    return  true;
                if (_state.compare_exchange_weak(state,TS_Run))
                    break;
            }
            /// 上面最后一次检查到写入之间仍可能被取消
            if (testFlag(TF_Terminal))
                return  true;
            /// <summary>
            /// 1. 先调用开始
            /// </summary>
            onStart();
            /// 2. 执行
            return  onExec();
        }
        /// <summary>
        /// 尝试占用调度权(任务管理器 addTask 时调用)
        /// </summary>
        /// <returns>false 表示任务已进入终态或已在调度中,不应再次提交</returns>
        inline  bool    trySchedule()
        {
            if (testFlag(TF_Terminal))
                return  false;
            return  tryMarkFlag(TF_Scheduled);
        }
        /// <summary>
        /// 释放调度权(任务离开管理器时由管理器调用)
        /// </summary>
        inline  void    unschedule()
        {
            clearFlag(TF_Scheduled);
        }
        /// <summary>
        /// 只记录失败终态,不触发回调:用于完成回调自身抛异常的场景
        /// </summary>
        inline  void    markFailed(int64 code)
        {
            _code.store(code);
            _state.store(TS_Failed);
        }
        /// <summary>
        /// 取消通知:幂等,重复调用不会再触发 onCancel
        /// </summary>
        /// <returns>false 表示任务已进入其它终态(完成/失败),本次未触发取消回调</returns>
        inline  bool    cancel()
        {
            /// 先夺终态,赢方才有资格置取消位:
            /// 避免对已完成的任务误标 isCanceled()
            if (!tryMarkFlag(TF_Terminal))
                return  false;
            _syncFlags.fetch_or(TF_Canceled);
            _state.store(TS_Finished);
            return  onCancel();
        }
        /// <summary>
        /// 任务完成:幂等,与 cancel/fail 互斥
        /// </summary>
        inline  bool    finish()
        {
            if (!tryMarkFlag(TF_Terminal))
                return  false;
            _state.store(TS_Finished);
            return  onFinish();
        }
        /// <summary>
        /// 任务失败:执行体抛异常时由任务系统调用,不会派发完成回调
        /// </summary>
        inline  bool    fail()
        {
            if (!tryMarkFlag(TF_Terminal))
                return  false;
            _state.store(TS_Failed);
            return  onFailed();
        }
        /// <summary>
        /// 读取结果或者是被写入数据
        /// </summary>
        /// <returns></returns>
        const   Objects&objects() const
        {
            return  _objects;
        }
        /// <summary>
        /// 设置被写入对象数据
        /// </summary>
        /// <param name="objects"></param>
        /// <returns></returns>
        inline   auto&  setObjects(const Objects& objects)
        {
            _objects    =   objects;
            return  *this;
        }
        /// <summary>
        /// 设置任务携带的对象列表(移动语义)
        /// </summary>
        /// <param name="objects">对象列表</param>
        /// <returns>自身引用,支持链式调用</returns>
        inline   auto&  setObjects(Objects&& objects)
        {
            _objects    =   std::move(objects);
            return  *this;
        }
        /// <summary>
        /// 设置参数
        /// </summary>
        /// <param name="name"></param>
        /// <param name="param"></param>
        /// <returns></returns>
        inline  auto&   setParam(const String& name,const TaskParam& param)
        {
            _param[name]    =   param;
            return  *this;
        }
        /// <summary>
        /// 获取参数
        /// </summary>
        /// <param name="name"></param>
        /// <returns></returns>
        inline  auto    param(const String& name)
        {
            auto    itr =   _param.find(name);
            if (itr != _param.end())
                return  itr->second;
            else
                return  TaskParam();
        }
    protected:
        /// <summary>
        /// 跨线程标志访问器:统一封装原子操作,业务代码不直接触碰 _syncFlags。
        /// 均为顺序一致性(与原 atomic<bool> 默认行为一致)
        /// </summary>
        inline  bool    testFlag(uint32_t mask) const
        {
            return  (_syncFlags.load() & mask) != 0;
        }
        /// <summary>
        /// 清除同步标志位
        /// </summary>
        /// <param name="mask">要清除的标志位掩码</param>
        inline  void    clearFlag(uint32_t mask)
        {
            _syncFlags.fetch_and(~mask);
        }
        /// 置位并判断是否第一个到达者:mask 中任一位原本已置则返回 false
        inline  bool    tryMarkFlag(uint32_t mask)
        {
            return  (_syncFlags.fetch_or(mask) & mask) == 0;
        }
        /// <summary>
        /// 通知开始执行，用来打印一些信息等
        /// </summary>
        virtual bool    onStart()
        {
            return  true;
        }
        // <summary>
        /// 任务执行体,系统会优先调用该函数执行任务，如果返回false
        /// 任务会调用  _evtRun;
        /// </summary>
        /// <returns>返回true,说明是已经执行了任务，如果false 系统会认为任务还没有执行,会调用任务管理继续执行任务</returns>
        virtual bool    onExec()
        {
            return  _execFunc ? _execFunc(*this) : false;
        }
        /// <summary>
        /// 任务取消通知
        /// </summary>
        /// <returns></returns>
        virtual bool    onCancel()
        {
            return  false;
        }
        /// <summary>
        /// 任务完成通知
        /// </summary>
        virtual bool    onFinish()
        {
            if (_finishFunc)
            {
                _finishFunc(*this);
                return  true;
            }
            return  false;
        }
        /// <summary>
        /// 任务失败通知(执行体抛异常)
        /// </summary>
        virtual bool    onFailed()
        {
            if (_failFunc)
            {
                _failFunc(*this);
                return  true;
            }
            return  false;
        }
    };


    using   Task    =   SharedPtr<FETask>;
    using   Tasks   =   FEVector<FETask>;
}
