#pragma     once

#include    "FEPipeline.h"

namespace   FE
{
    /// <summary>
    /// 图形管线抽象基类,在 FEPipeline 基础上固定管线类型为图形管线
    /// </summary>
    class   FE_API  FEGPipeline :public FEPipeline
    {
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGPipeline(FEContext& ctx)
            :FEPipeline(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源图形管线</param>
        FEGPipeline(const FEGPipeline& other)
            :FEPipeline(other)
        {
            _cInfo  =   other._cInfo;
        }
        /// <summary>
        /// 创建图形管线
        /// </summary>
        /// <param name="info">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool    create(const CreateInfo& info)  =   0;
        /// <summary>
        /// 获取管线类型
        /// </summary>
        /// <returns>固定为图形管线类型</returns>
        virtual PLType  type() const override
        {
            return  PL_GRAPIC;
        }
    };
    /// <summary>
    /// 图形管线智能指针别名
    /// </summary>
    using   GPipeline       =   SharedPtr<FEGPipeline>;
    /// <summary>
    /// 图形管线智能指针别名
    /// </summary>
    using   GPipelinePtr    =   SharedPtr<FEGPipeline>;
}
