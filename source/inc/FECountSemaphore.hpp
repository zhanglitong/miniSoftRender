#pragma     once

#include    <mutex>
#include    <chrono>
#include    <condition_variable>

#include    "FEUnused.hpp"


namespace   FE
{
    /// <summary>
    /// 计数信号量:跨平台实现(基于 std::mutex + std::condition_variable),
    /// 语义与 FastEarth 的 FESemaphore 保持一致:
    ///   wait() 消费一个计数,计数为 0 时阻塞;
    ///   set(n) 释放 n 个计数。
    /// 命名使用 FECountSemaphore:避免与 graphic/FESemaphore.h 中的渲染信号量重名。
    /// </summary>
    class   FECountSemaphore
    {
    protected:
        /// <summary>
        /// 超过该毫秒数视为无限等待(与原 Win32 的 INFINITE 对齐)
        /// </summary>
        static  constexpr   unsigned long   kInfinite   =   0xFFFFFFFF;
    protected:
        /// <summary>
        /// 保护计数与条件变量等待的互斥锁
        /// </summary>
        std::mutex              _mutex;
        /// <summary>
        /// 计数为 0 时阻塞等待的通知变量
        /// </summary>
        std::condition_variable _cv;
        /// <summary>
        /// 当前可用计数,wait 递减、set 递增
        /// </summary>
        long                    _count;
    public:
        /// <summary>
        /// 构造:用初始计数初始化信号量
        /// </summary>
        /// <param name="lMax">最大计数(仅接口兼容保留,内部不做上限裁剪)</param>
        /// <param name="lInit">初始计数</param>
        FECountSemaphore(long lMax = 0x7FFFFFFF,long lInit = 1)
            :_count(lInit)
        {
            /// lMax 仅为接口兼容保留:内部用 long 计数,不做上限裁剪
            UNUSED(lMax);
        }
        /// <summary>
        /// 析构:本实现没有系统句柄,无需额外释放
        /// </summary>
        virtual ~FECountSemaphore()
        {}
        /// <summary>
        /// 重新初始化计数
        /// </summary>
        /// <param name="lMax">最大计数(仅接口兼容保留,内部不做上限裁剪)</param>
        /// <param name="lInit">重新设置的初始计数</param>
        virtual void    create(long lMax = 0x7FFFFFFF,long lInit = 1)
        {
            UNUSED(lMax);
            std::lock_guard<std::mutex> lock(_mutex);
            _count  =   lInit;
        }
        /// <summary>
        /// 消费一个信号量
        /// </summary>
        /// <param name="ms">超时毫秒数,0xFFFFFFFF 表示无限等待</param>
        /// <returns>true 表示消费成功,false 表示超时</returns>
        virtual bool    wait(unsigned long ms = kInfinite)
        {
            std::unique_lock<std::mutex>    lock(_mutex);
            if (ms == kInfinite)
            {
                _cv.wait(lock,[this]()
                {
                    return  _count > 0;
                });
            }
            else if (!_cv.wait_for(lock,std::chrono::milliseconds(ms),[this]()
            {
                return  _count > 0;
            }))
            {
                return  false;
            }
            --_count;
            return  true;
        }
        /// <summary>
        /// 释放信号量
        /// </summary>
        /// <param name="number">释放的个数</param>
        virtual bool    set(long number = 1)
        {
            if (number <= 0)
            {
                return  false;
            }
            {
                std::lock_guard<std::mutex> lock(_mutex);
                _count  +=  number;
            }
            _cv.notify_all();
            return  true;
        }
        /// <summary>
        /// 销毁:本实现无可释放的系统句柄,保留接口以兼容原调用
        /// </summary>
        virtual void    destroy()
        {}
    };
}
