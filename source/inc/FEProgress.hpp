#pragma     once

#include    "FEMath.hpp"
#include    "FEObject.h"
#include    <atomic>

namespace   FE
{
    /// <summary>
    /// 进度对象: 以原子变量保存 0~1 的进度值, 支持工作线程写入、主线程读取
    /// </summary>
    class   FE_API FEProgress :public FEObject
    {
    public:
        /// <summary>
        /// 构造进度对象
        /// </summary>
        /// <param name="ctx">所属应用上下文</param>
        FEProgress(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造, 复制当前进度值
        /// </summary>
        /// <param name="other">被拷贝的进度对象</param>
        FEProgress(const FEProgress& other)
            :FEObject(other)
            ,_progress(other._progress.load())
        {}
        /// <summary>
        /// 获取进度
        /// </summary>
        /// <returns>当前进度值, 范围 0~1</returns>
        real    progress() const
        {
            return  _progress.load();
        }
        /// <summary>
        /// 设置进度, 值会被夹取到 0~1 并触发 onProgress 回调
        /// </summary>
        /// <param name="val">新进度值(超出范围自动夹取)</param>
        /// <returns>this, 支持链式调用</returns>
        auto&   setProgress(real val)
        {
            const   real    clamped =   std::clamp(val,real(0.0),real(1.0));
            _progress.store(clamped);
            onProgress(clamped);
            return  *this;
        }
    protected:
        /// <summary>
        /// 进度变化回调, 子类可重写以更新界面
        /// </summary>
        /// <param name="val">夹取后的新进度值</param>
        virtual void    onProgress(real val)
        {
            UNUSED(val);
        }
    protected:
        /// <summary>
        /// 原子进度:允许工作线程写入、主线程读取(进度条)
        /// </summary>
        std::atomic<real>   _progress{real(0)};
    };

    /// <summary>
    /// 进度对象智能指针别名
    /// </summary>
    using   Progress =   SharedPtr<FEProgress>;
}
