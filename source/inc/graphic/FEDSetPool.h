#pragma     once

#include    "RSObject.h"
#include    "FEDSetLayout.h"
#include    "FEDSet.h"
namespace   FE
{
    /// <summary>
    /// 描述符集池抽象基类,统一分配同布局的描述符集
    /// </summary>
    class   FE_API  FEDSetPool :public RSObject
    {
    public:
        /// <summary>
        /// 描述符集池创建参数
        /// </summary>
        struct  CreateInfo
        {
            DSetLayouts     _layouts;               ///< 描述符集布局列表
            uint32_t        _maxSets    =   64;     ///< 最大可分配描述符集数量
        };
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEDSetPool(FEContext& ctx)
            :RSObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源描述符集池</param>
        FEDSetPool(const FEDSetPool& other)
            :RSObject(other)
        {
            _cInfo  =   other._cInfo;
        }
        /// <summary>
        /// 获取描述符集池创建参数
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const   auto&   cInfo() const
        {
            return  _cInfo;
        }
        /// <summary>
        /// 创建描述符集池
        /// </summary>
        /// <param name="info">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool    create(const CreateInfo& info)  =   0;
    protected:
        CreateInfo  _cInfo;     ///< 描述符集池创建参数
    };

    /// <summary>
    /// 描述符集池智能指针别名
    /// </summary>
    using   DSetPool    =   SharedPtr<FEDSetPool>;
    /// <summary>
    /// 描述符集池智能指针别名
    /// </summary>
    using   DSetPools   =   SharedPtr<DSetPool>;
}
