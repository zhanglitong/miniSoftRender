#pragma     once

#include    "../FEInputCom.hpp"
#include    "../FECamera.hpp"

namespace   FE
{
    /// <summary>
    /// 场景浏览输入组件:鼠标旋转/平移、滚轮缩放、键盘移动相机
    /// </summary>
    class   FE_API  FESceneBrowse:public FEInputCom
    {
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FESceneBrowse(FEContext& ctx);

        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源浏览组件</param>
        FESceneBrowse(const FESceneBrowse& other);

        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FESceneBrowse();
    protected:
        /// <summary>
        /// 需要被其他子类重写，处理消息
        /// </summary>
        /// <param name="">待处理的消息</param>
        void    onMessage(const FEMessage& ) override;
    protected:
        /// <summary>
        /// 处理鼠标左键按下
        /// </summary>
        /// <param name="msg">按键消息</param>
        void    onLButtonDown(const MsgLButtonDown& msg);
        /// <summary>
        /// 处理鼠标右键按下
        /// </summary>
        /// <param name="msg">按键消息</param>
        void    onRButtonDown(const MsgRButtonDown& msg);
        /// <summary>
        /// 处理鼠标移动
        /// </summary>
        /// <param name="msg">移动消息</param>
        void    onMouseMove(const MsgMouseMove& msg);
        /// <summary>
        /// 处理滚轮消息
        /// </summary>
        /// <param name="">滚轮消息</param>
        void    onMouseWheel(const MsgMouseWheel&);
        /// <summary>
        /// 处理按键按下
        /// </summary>
        /// <param name="">按键消息</param>
        void    onKeyDown(const MsgKeyDown&);
        /// <summary>
        /// 处理按键抬起
        /// </summary>
        /// <param name="">按键消息</param>
        void    onKeyUp(const MsgKeyUp&);
    };


    /// <summary>
    /// 场景浏览组件智能指针别名
    /// </summary>
    using   SceneBrowse  =    SharedPtr<FESceneBrowse>;
}
