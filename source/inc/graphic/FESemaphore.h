#pragma     once

#include    "RSObject.h"

namespace   FE
{
    /// <summary>
    /// GPU 信号量抽象基类,用于队列之间的执行顺序同步
    /// </summary>
    class   FE_API  FESemaphore :public RSObject
    {
    protected:
        /// <summary>
        /// 信号量创建参数
        /// </summary>
        struct  CreateInfo
        {};
    public:
        /// <summary>
        /// 构造信号量
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FESemaphore(FEContext& ctx)
            :RSObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造信号量
        /// </summary>
        /// <param name="other">源信号量</param>
        FESemaphore(const FESemaphore& other)
            :RSObject(other)
        {}
        /// <summary>
        /// 获取信号量创建参数
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const   auto&   cInfo() const
        {
            return  _cInfo;
        }
        /// <summary>
        /// 创建信号量
        /// </summary>
        /// <param name="cInfo">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool    create(const CreateInfo& cInfo) =   0;
    protected:
        CreateInfo  _cInfo;     ///< 信号量创建参数
    };
    /// <summary>
    /// 信号量智能指针别名
    /// </summary>
    using   Semaphore   =   SharedPtr<FESemaphore>;

    /// <summary>
    /// 信号量指针列表
    /// </summary>
    using   Semaphores  =   std::vector<Semaphore>;

}
