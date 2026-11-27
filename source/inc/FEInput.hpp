#pragma     once

#include    "FEMessage.hpp"
namespace   FE
{
    /// <summary>
    /// 输入接口:能够接收输入消息的抽象基类,由具体输入组件实现消息处理
    /// </summary>
    class   FE_API FEInput
    {
    public:
        /// <summary>
        /// 处理一条输入消息,具体分发逻辑由实现类完成
        /// </summary>
        /// <param name="msg">输入消息</param>
        virtual void    onMessage(const FEMessage& msg) =   0;
    };
}
