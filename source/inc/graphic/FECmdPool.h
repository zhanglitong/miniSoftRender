#pragma     once

#include    "RSObject.h"

namespace   FE
{
    class   FECmdBuffer;
    using   CMDPtr  =   SharedPtr<FECmdBuffer>;
    /// <summary>
    /// 命令池抽象基类,负责分配命令缓冲
    /// </summary>
    class   FE_API  FECmdPool :public RSObject
    {
    public:
        /// <summary>
        /// 命令池创建参数
        /// </summary>
        struct  CreateInfo
        {
            /// <summary>
            ///  swapChain._queueFamilyIndex
            /// </summary>
            uint    _queueFamilyIndex   =   0;      ///< 队列家族索引
        };
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FECmdPool(FEContext& ctx)
            :RSObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源命令池</param>
        FECmdPool(const FECmdPool& other)
            :RSObject(other)
        {}
        /// <summary>
        /// 创建命令池
        /// </summary>
        /// <param name="cInf">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool        create(const CreateInfo& cInf)      =   0;
        /// <summary>
        /// 从命令池分配命令缓冲
        /// </summary>
        /// <returns>命令缓冲指针</returns>
        virtual CMDPtr      createCmd()    =   0;

    };
    /// <summary>
    /// 命令池智能指针别名
    /// </summary>
    using   CMDPool =   SharedPtr<FECmdPool>;
}
