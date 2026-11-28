#pragma     once

#include    "FEMessage.hpp"
#include    "FEInput.hpp"
#include    "FEComponent.hpp"
namespace   FE
{
    DEFINE_CLASS_UUID(FEInputCom, "{4AAA639C-889E-4D10-B287-FB9C6F23BD1E}");

    /// <summary>
    /// 输入组件:既可挂载到场景对象上接收输入消息,也可独占捕获整条输入流;
    /// 捕获后其它输入组件不再收到消息,由 FEInputSystem 统一分发
    /// </summary>
    class   FE_API FEInputCom
        :public FEComponent
        ,public FEInput
    {
        IMPLEMENT_CLASS_REFLECT(FEInputCom)
    public:
        using   Input   =   SharedPtr<FEInputCom>;
    public:
        /// <summary>
        /// 构造输入组件
        /// </summary>
        /// <param name="ctx">所属上下文</param>
        FEInputCom(FEContext& ctx);

        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">被拷贝的输入组件</param>
        FEInputCom(const FEInputCom& other);
        /// <summary>
        /// 获取捕获组件,是哪一个组件捕获了
        /// </summary>
        /// <returns>当前独占捕获输入的组件;无人捕获时返回空组件</returns>
        Input   captureObject() const;
        /// <summary>
        /// 捕获消息输入，如果已经被其他系统捕获了，返回失败
        /// </summary>
        /// <returns>true 表示捕获成功,false 表示已被其它组件捕获</returns>
        bool    setCapture() ;
        /// <summary>
        /// 释放捕获,如果不是当前对象捕获的，释放会失败返回false
        /// </summary>
        /// <returns>true 表示释放成功,false 表示当前对象并未持有所需捕获</returns>
        bool    releaseCapture();
        /// <summary>
        /// 需要被其他子类重写，处理消息
        /// </summary>
        /// <param name="">输入消息(形参未命名)</param>
        void    onMessage(const FEMessage& ) override;
    };

    /// <summary>
    /// 输入组件的共享指针别名
    /// </summary>
    using   InputCom    =   SharedPtr<FEInputCom>;
    /// <summary>
    /// 输入组件的共享指针别名(简写形式)
    /// </summary>
    using   Input       =   InputCom;
}
