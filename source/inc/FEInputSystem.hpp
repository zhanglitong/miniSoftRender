#pragma     once

#include    "FEInputCom.hpp"
#include    "FEComponentSys.hpp"
#include    "FEObjectsTemplate.hpp"
namespace   FE
{
    /// <summary>
    /// 按照优先级排序,优先级相同的按照order排序
    /// </summary>
    constexpr   auto    InputComLessFunc = [](const InputCom& l, const InputCom& r)
    {
        if( l->priority().priority() == r->priority().priority())
            return  l->priority().order() < r->priority().order();
        else
            return  l->priority().priority() < r->priority().priority();
    };
    /// <summary>
    /// 推导出来类型
    /// </summary>
    using   InputComLess    =   decltype(InputComLessFunc);

    DEFINE_CLASS_UUID(FEInputSystem, "{FB707EC2-26C6-4C33-9CBC-825389F650FB}");

    /// <summary>
    /// 输入系统:统一管理所有输入组件并按优先级分发输入消息;
    /// 支持组件独占捕获,捕获后消息只投递给捕获者
    /// </summary>
    class   FE_API  FEInputSystem :public FEComponentSys
    {
        IMPLEMENT_CLASS_REFLECT(FEInputSystem)
    public:
        using InputComs = FEObjectsTemplate<InputCom, InputComLess>;
    public:
        /// <summary>
        /// 构造输入系统
        /// </summary>
        /// <param name="ctx">所属上下文</param>
        FEInputSystem(FEContext& ctx)
            :FEComponentSys(ctx)
            ,_input(InputComLessFunc)
        {}

        /// <summary>
        /// 拷贝构造,新对象持有独立的输入组件容器与排序器
        /// </summary>
        /// <param name="other">被拷贝的输入系统</param>
        FEInputSystem(const FEInputSystem& other)
            :FEComponentSys(other)
            ,_input(InputComLessFunc)
        {}

        /// <summary>
        /// 根据Id查找
        /// </summary>
        /// <param name="objectId">要查找的对象唯一标识</param>
        /// <returns>匹配到的组件;未找到时返回空组件</returns>
        inline  auto    query(const FEUuid& objectId)const ->Component
        {
            return  _input.query(objectId).get();
        }
        /// <summary>
        /// 添加输入组件,非 FEInputCom 类型的组件会被忽略
        /// </summary>
        /// <param name="com">待添加的组件</param>
        /// <returns>实际添加的数量(成功为 1,类型不符为 0)</returns>
        virtual size_t  addObject(Component  com) override
        {
            if (com->cast<FEInputCom>())
                return  _input.addObject(com->cast<FEInputCom>());
            else
                return  0;
        }
        /// <summary>
        /// 批量添加输入组件
        /// </summary>
        /// <param name="coms">待添加的组件列表</param>
        /// <returns>成功添加的组件总数</returns>
        virtual size_t  addObjects(const Components&  coms) override
        {
            size_t  result = 0;
            for (auto var : coms)
            {
                result += addObject(var);
            }
            return  result;
        }
        /// <summary>
        /// 移除输入组件,非 FEInputCom 类型的组件会被忽略
        /// </summary>
        /// <param name="com">待移除的组件</param>
        /// <returns>实际移除的数量(成功为 1,不存在为 0)</returns>
        virtual size_t  removeObject(Component com) override
        {
            if (com->cast<FEInputCom>())
                return  _input.removeObject(com->cast<FEInputCom>());
            else
                return  0;
        }
        /// <summary>
        /// 批量移除输入组件
        /// </summary>
        /// <param name="coms">待移除的组件列表</param>
        /// <returns>成功移除的组件总数</returns>
        virtual size_t  removeObjects(const Components& coms) override
        {
            size_t  result  = 0;
            for (auto var : coms)
            {
                result += removeObject(var);
            }
            return  result;
        }
        /// <summary>
        /// 清空
        /// </summary>
        virtual void    clear() override
        {
            _input.clearObjects();
        }
        /// <summary>
        /// 分发输入消息:按优先级从高到低投递,已被捕获时只投递给捕获者
        /// </summary>
        /// <param name="msg">输入消息</param>
        virtual void    onMessage(const FEMessage& msg)
        {
            /// 组件已经按照优先级排序
            /// 消息首先传递给优先级高的组件
            /// 如果消息被标记消费过，则不处理
            /// 消息是否被标记，由处理消息的组件决定
            for (auto var : _input.objects())
            {
                /// 没有捕获，传递消息
                if (var->captureObject() == nullptr)
                    var->onMessage(msg);
                /// 如果消息系统被捕获，只传递给捕获者
                else if (var->captureObject() == var)
                {
                    var->onMessage(msg);
                    break;
                }
            }
        }
        /// <summary>
        /// 获取当前的捕获对象，可用来判断是否被捕获
        /// </summary>
        /// <returns>当前独占捕获输入的组件;无人捕获时返回空组件</returns>
        const InputCom  captureObject() const
        {
            return  _capture;
        }
        /// <summary>
        /// 捕获 _capture != nullptr,说明已经被其他的组件捕获
        /// </summary>
        /// <param name="com">要设为捕获者的输入组件</param>
        /// <returns>true 表示捕获成功,false 表示已有其它捕获者</returns>
        inline  bool    setCapture(InputCom com)
        {
            if (_capture != nullptr)
                return  false;
            _capture    =   com;
            return  true;
        }
        /// <summary>
        /// 释放捕获,只有传入的组件与当前捕获者一致时才释放
        /// </summary>
        /// <param name="com">请求释放捕获的输入组件</param>
        /// <returns>true 表示释放成功,false 表示该组件并非当前捕获者</returns>
        inline  bool    releaseCapture(InputCom com)
        {
            if (com != _capture)
                return  false;
            _capture    =   nullptr;
            return  true;
        }
    protected:
        /// <summary>
        /// 按优先级排序的输入组件容器
        /// </summary>
        InputComs   _input;
        /// <summary>
        /// 当前独占捕获输入的组件,nullptr 表示无捕获
        /// </summary>
        InputCom    _capture;
    };

    /// <summary>
    /// 输入系统的共享指针别名
    /// </summary>
    using   InputSys    =   SharedPtr<FEInputSystem>;
}
