#pragma     once

#include    "graphic/FEFactoryRender.hpp"
#include    "material/FEMaterialLibrary.hpp"
#include    "FEInputCom.hpp"


namespace   FE
{
    /// <summary>
    /// 渲染插件基类:实现逻辑简单,开发者可自由发挥更新与渲染函数
    /// </summary>
    class   FERenderPlugin :public FEFactoryRender
    {
    public:
        /// <summary>
        /// 绑定上下文构造
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FERenderPlugin(FEContext& ctx)
            :FEFactoryRender(ctx)
        {}
        /// <summary>
        /// 拷贝构造:复制基类状态
        /// </summary>
        /// <param name="other">被拷贝的插件</param>
        FERenderPlugin(const FERenderPlugin& other)
            :FEFactoryRender(other)
        {}
        /// <summary>
        /// 输入组件工厂方法,供工厂创建输入组件
        /// </summary>
        /// <returns>输入组件指针,默认不提供时返回 nullptr</returns>
        virtual Input   inputComponent()
        {
            return  nullptr;
        }
        /// <summary>
        /// 每一帧调用
        /// </summary>
        /// <param name="">渲染命令,默认实现忽略</param>
        virtual void    update(CMDPtr ) override
        {}
        /// <summary>
        /// 每一帧调用
        /// </summary>
        /// <param name="cmd">渲染命令</param>
        /// <param name="pass">渲染通道信息,缺省为默认通道</param>
        virtual void    render(CMDPtr cmd,const FERenderPassInfo& pass = FERenderPassInfo()) override
        {}
        /// <summary>
        /// 工厂销毁时由基类 destroy() 调用,派生出可在此释放自有资源
        /// </summary>
        virtual void    onDestroy() override
        {}
    };
    using   FactorySimple   =   SharedPtr<FERenderPlugin>;
}

