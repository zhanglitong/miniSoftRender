#pragma     once

#include    "RSObject.h"

namespace   FE
{
    /// <summary>
    /// GPU 同步围栏抽象基类,用于命令缓冲提交完成后的 CPU 侧同步
    /// </summary>
    class   FE_API  FEFence :public RSObject
    {
    protected:
        /// <summary>
        /// 围栏创建参数
        /// </summary>
        struct  CreateInfo
        {};
    public:
        /// <summary>
        /// 构造围栏
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFence(FEContext& ctx)
            :RSObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造围栏
        /// </summary>
        /// <param name="other">源围栏</param>
        FEFence(const FEFence& other)
            :RSObject(other)
        {}
        /// <summary>
        /// 获取围栏创建参数
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const   auto&   cInfo() const
        {
            return  _cInfo;
        }
        /// <summary>
        /// 重置围栏为未触发状态
        /// </summary>
        virtual void    reset() =   0;
        /// <summary>
        /// 等待围栏被触发
        /// </summary>
        /// <param name="tm">超时时间(纳秒)</param>
        virtual void    wait(uint64 tm) =   0;
        /// <summary>
        /// 创建围栏
        /// </summary>
        /// <param name="cInfo">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool    create(const CreateInfo& cInfo)     =   0;
    protected:
        CreateInfo  _cInfo;     ///< 围栏创建参数
    };
    /// <summary>
    /// 围栏智能指针别名
    /// </summary>
    using   Fence   =   SharedPtr<FEFence>;
}
