#pragma     once

#include    <mutex>

namespace   FE
{
    /// <summary>
    /// 递归互斥量封装:同一线程可重复加锁,配套 ScopeLock 实现作用域自动解锁
    /// </summary>
    class   FEMutex
    {
    protected:
        /// <summary>
        /// 底层递归互斥量
        /// </summary>
        std::recursive_mutex  _mutex;
    public:
        /// <summary>
        /// 作用域锁:构造时加锁,析构时自动解锁,保证异常安全
        /// </summary>
        class ScopeLock
        {
        protected:
            /// <summary>
            /// 被管理的互斥量
            /// </summary>
            FEMutex&  _mutex;
        public:
            /// <summary>
            /// 构造即加锁
            /// </summary>
            /// <param name="mutex">要加锁的互斥量</param>
            ScopeLock(FEMutex& mutex)
                :_mutex(mutex)
            {
                _mutex.lock();
            }
            /// <summary>
            /// 析构即解锁
            /// </summary>
            ~ScopeLock()
            {
                _mutex.unLock();
            }
        private:
            /// <summary>
            /// 禁止拷贝构造,锁不可复制
            /// </summary>
            ScopeLock(const ScopeLock&);
            /// <summary>
            /// 禁止拷贝赋值
            /// </summary>
            void operator = (const ScopeLock&);
        };
    public:
        /// <summary>
        /// 构造互斥量
        /// </summary>
        FEMutex()
        {
        }
        /// <summary>
        /// 析构互斥量
        /// </summary>
        virtual ~FEMutex()
        {
        }
        /// <summary>
        /// 加锁,已持有锁的同一线程可重复进入
        /// </summary>
        void    lock()
        {
            _mutex.lock();
        }

        /// <summary>
        /// 解锁,与 lock 配对
        /// </summary>
        void    unLock()
        {
            _mutex.unlock();
        }

        /// <summary>
        /// 尝试加锁,不阻塞
        /// </summary>
        /// <returns>true 表示成功获得锁</returns>
        bool    tryLock()
        {
            return  _mutex.try_lock();
        }
    private:
        /// <summary>
        /// 禁止拷贝赋值,锁不可复制
        /// </summary>
        void operator = (const FEMutex&);
    };
}
