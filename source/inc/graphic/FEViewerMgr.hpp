#pragma     once

#include    "FEViewer.h"
#include    "../FEFactoryTemplate.hpp"

namespace   FE
{

    /// <summary>
    /// lambda 表达式作为类型别名，确保ViewerLess是类型名
    /// </summary>
    constexpr auto    ViewerLessLambda = [](const Viewer& l, const Viewer& r)
    {
        return  l < r ;
    };
    /// <summary>
    /// 先定义类型别名，确保ViewerLess是类型名
    /// </summary>
    using   ViewerLess    =   decltype(ViewerLessLambda);

    /// <summary>
    /// 查看器管理器,按名称/激活状态管理场景中的所有 viewer
    /// </summary>
    class   FE_API  FEViewerMgr : public FEFactoryTemplate<Viewer,ViewerLess>
    {
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEViewerMgr(FEContext& ctx)
            :FEFactoryTemplate(ctx,ViewerLessLambda)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源管理器</param>
        FEViewerMgr(const FEViewerMgr& other)
            :FEFactoryTemplate(other)
        {}

        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEViewerMgr() = default;
        /// <summary>
        /// 查找工厂对象,如果没有返回nullptr
        /// </summary>
        /// <param name="name">查看器名称</param>
        /// <returns>查到的查看器,未找到返回空</returns>
        Viewer  findObject(const String& name) const
        {
            for (auto& var: objects())
            {
                if (var->name() == name)
                    return  var;
            }
            return  nullptr;
        }
        /// <summary>
        /// 获取当前激活状态的viewer,如果没有激活则为nullptr
        /// </summary>
        /// <returns>激活的查看器</returns>
        Viewer  activeViewer() const
        {
            return  _viewerActive;
        }
        /// <summary>
        /// 设置当前激活状态的viewer
        /// </summary>
        /// <param name="viewer">新的激活查看器</param>
        void   setActiveViewer(Viewer viewer)
        {
            _viewerActive   =   viewer;
        }
    protected:
        /// <summary>
        /// 当前激活状态的viewer,如果没有激活则为nullptr
        /// 只有激活状态，才会接收输入事件
        /// </summary>
        Viewer  _viewerActive   =   nullptr;
    };
}
