#pragma     once
#include    "FEObject.h"
#include    "FEPlatform.h"
#include    "FEInput.hpp"

namespace   FE
{
    class   FEContext;

    /// <summary>
    /// 窗口基类:定义窗口尺寸查询接口,具体平台实现见 FEWinApp 派生类
    /// </summary>
    class   FE_API FEWindow
        :public FEObject
        ,public FEInput
    {
    public:
        /// <summary>
        /// 构造窗口对象
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FEWindow(FEContext& ctx)
            :FEObject(ctx)
        {
        }
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源窗口对象</param>
        FEWindow(const FEWindow& other)
            :FEObject(other)
        {
        }
        /// <summary>
        /// 析构窗口对象
        /// </summary>
        virtual ~FEWindow()
        {
        }
        /// <summary>
        /// 获取窗口矩形区域(由平台实现)
        /// </summary>
        /// <returns>窗口矩形区域</returns>
        virtual RectU32     rect() const = 0;

        /// <summary>
        /// 获取窗口宽度
        /// </summary>
        /// <returns>窗口宽度(像素)</returns>
        inline uint32_t     width() const
        {
            return  rect().width();
        }
        /// <summary>
        /// 获取窗口高度
        /// </summary>
        /// <returns>窗口高度(像素)</returns>
        inline uint32_t    height() const
        {
            return  rect().height();
        }
    };
    using   Window      =   SharedPtr<FEWindow>;
}
