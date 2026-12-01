#pragma     once
#include    "../FEObject.h"
#include    "../FENotify.hpp"
#include    "../FEResult.hpp"
#include    "../FEContext.hpp"
#include    "../FEKeyValues.hpp"


namespace   FE
{
    /// <summary>
    /// 通用句柄类型
    /// </summary>
    using   Handle      =   void*;
    /// <summary>
    /// 句柄列表
    /// </summary>
    using   Handles     =   std::vector<Handle>;
    /// <summary>
    /// C 风格字符串常量指针列表
    /// </summary>
    using   PCSTRs      =   std::vector<const char*>;

    class   FEDevice;
    /// <summary>
    /// Render System Object
    /// </summary>
    class   FE_API  RSObject : public FENotify
    {
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        RSObject(FEContext& ctx);

        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源对象</param>
        RSObject(const RSObject& other);

        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~RSObject();

        /// <summary>
        /// 对象是否是有效的
        /// </summary>
        virtual bool    isValid() const
        {
            return  false;
        }
        /// <summary>
        /// 如果对象是在引擎创建之前创建，函数中调用渲染相关函数会报错
        /// 所以需要在创建引擎成功后才能在调用渲染相关函数
        /// 该函数在引擎成功创建后调用
        /// </summary>
        virtual void    initialize()
        {}
        /// <summary>
        /// 如果对象是在引擎销毁之前创建，
        /// </summary>
        virtual void    destroy()
        {}
        /// <summary>
        /// 对象句柄,具体实现的原始对象
        /// </summary>
        virtual Handle  native()  const
        {
            return  Handle(nullptr);
        }
    };

    /// <summary>
    /// 绑定原生句柄的 RSObject 模板实现
    /// </summary>
    template<typename TNative,typename TInterface>
    class   TRSObject:public TInterface
    {
    public:
        TNative     _native;        ///< 后端原生对象句柄
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="native">原生对象句柄</param>
        /// <param name="args">转发给接口基类的构造参数</param>
        template<class ... Args>
        TRSObject(FEContext& ctx,TNative native = {},Args&&... args)
            :TInterface(ctx,std::forward<Args>(args)...)
            ,_native(native)
        {}
        /// <summary>
        /// 对象是否是有效的
        /// </summary>
        virtual bool    isValid() const override
        {
            return  _native != nullptr;
        }
        /// <summary>
        /// 如果对象是在引擎创建之前创建，函数中调用渲染相关函数会报错
        /// 所以需要在创建引擎成功后才能在调用渲染相关函数
        /// 该函数在引擎成功创建后调用
        /// </summary>
        virtual void    initialize() override
        {}
        /// <summary>
        /// 如果对象是在引擎销毁之前创建，
        /// </summary>
        virtual void    destroy() override
        {}
        /// <summary>
        /// 对象句柄,具体实现的原始对象
        /// </summary>
        virtual Handle  native()  const override
        {
            return  Handle(_native);
        }
    };
}
