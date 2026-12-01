#pragma     once
#include    <cassert>
#include    <thread>
#include    "../FEObject.h"
#include    "../FEReference.hpp"
#include    "../FEDelegate.hpp"
#include    "../FETask.hpp"
#include    "../node/FENode.hpp"

namespace   FE
{
    class   FEScene;
    /// <summary>
    /// 异步读取任务句柄:一个对象代表一次 openAsync / importModelAsync 请求。
    /// Kind 区分"打开(替换)"与"导入(追加)",状态机/取消/摘表逻辑完全共用。
    /// 状态只在场景主线程迁移(落地/取消/取代),无需加锁;
    /// 工作线程只把结果投递到场景队列,帧首再触碰本对象。
    /// 不进 FEObject 体系,仅引用计数(参照 FETaskMgr 惯例):
    /// 调用方与场景同时持有;受理时登记自摘除订阅,终态触发 Done 前自动摘表
    /// </summary>
    class   FE_API  FEReadJob : public FEReference<Flags>
    {
        friend  class   FEScene;
    public:
        /// <summary>
        /// 任务类别:决定落地方式
        /// </summary>
        enum    Kind :uint8
        {
            /// 打开工程:落地前清空场景(replace)
            Open,
            /// 导入模型:落地追加到当前场景
            Import,
        };
        /// <summary>
        /// 任务状态:只在场景主线程迁移
        /// </summary>
        enum    State : uint8
        {
            /// 读取中,结果未定
            Reading,
            /// 已落地
            Landed,
            /// 读取或落地失败
            Failed,
            /// 已取消(含被新请求取代)
            Canceled,
        };
        /// <summary>
        /// 完成事件委托类型
        /// </summary>
        using   Done    =   FETMultiDelegate<void(bool,const Nodes&)>;
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="id">任务 id</param>
        /// <param name="file">读取的文件路径</param>
        /// <param name="kind">任务类别</param>
        /// <param name="mainThread">场景主线程 id</param>
        FEReadJob(uint64 id,const String& file,Kind kind,std::thread::id mainThread)
            :_id(id)
            ,_file(file)
            ,_kind(kind)
            ,_mainThread(mainThread)
        {}
        /// <summary>
        /// 任务 id:场景内单调递增,不复用
        /// </summary>
        uint64          id() const          {   return  _id;      }
        /// <summary>
        /// 获取任务文件路径
        /// </summary>
        /// <returns>文件路径 C 字符串</returns>
        const char*     file() const        {   return  _file.c_str();    }
        /// <summary>
        /// 获取任务类别
        /// </summary>
        /// <returns>任务类别</returns>
        Kind            kind() const        {   return  _kind;    }
        /// <summary>
        /// 获取任务状态
        /// </summary>
        /// <returns>任务状态</returns>
        State           state() const       {   return  _state;   }
        /// <summary>
        /// 是否仍在读取中
        /// </summary>
        /// <returns>是否处于 Reading 状态</returns>
        bool            isRunning() const   {   return  _state == Reading;    }
        /// <summary>
        /// Landed 后落地的根节点(其余状态为空)
        /// </summary>
        const Nodes&    landed() const      {   return  _landed;  }
        /// <summary>
        /// 取消 Reading 中的任务:置 Canceled、中断读取任务,并同步触发 Done(false,{})。
        /// 需在场景主线程调用;非在途任务返回 false
        /// </summary>
        /// <returns>是否取消成功</returns>
        bool            cancel()
        {
            assert(std::this_thread::get_id() == _mainThread);
            if (_state != Reading)
                return  false;
            _state  =   Canceled;
            if (_task != nullptr)
                _task->cancel();
            _onDone(false,Nodes());
            return  true;
        }
    public:
        /// <summary>
        /// 完成事件(公有订阅):落地/失败在场景主线程帧首触发(ok=true 时 roots 为落地根节点);
        /// cancel/被取代同步触发 Done(false,{});场景销毁时清空订阅不触发
        /// </summary>
        Done            _onDone;
    private:
        uint64          _id;                        ///< 任务 id
        String          _file;                      ///< 读取的文件路径
        Kind            _kind;                      ///< 任务类别
        State           _state  =   Reading;        ///< 任务状态
        std::thread::id _mainThread;                ///< 场景主线程 id
        Nodes           _landed;                    ///< 落地后的根节点
        /// <summary>
        /// 底层读取任务(FEStreamReader:FETask):提交/取消由 FEScene 友元操作
        /// </summary>
        Task            _task;
    };
    /// <summary>
    /// 异步读取任务智能指针别名
    /// </summary>
    using   ReadJob =   SharedPtr<FEReadJob>;
}
