#pragma     once

#include    "RSObject.h"

namespace   FE
{
    class   FEGImage;
    using   GImage  =   SharedPtr<FEGImage>;

    /// <summary>
    /// GPU 图像视图抽象基类,描述图像被访问的 mip/层范围
    /// </summary>
    class   FE_API  FEGImageView :public RSObject
    {
    public:
        /// <summary>
        /// 图像视图创建参数
        /// </summary>
        struct  CreateInfo
        {
            GImage  _image;                     ///< 关联的图像
            /// <summary>
            /// imageView 覆盖的 mip 范围(默认 0 和 image 的完整 mip 数)
            /// 用于 pass1 只渲 mip0(levelCount=1)、透明管线采样完整链
            /// </summary>
            uint    _baseMip    =   0;
            uint    _levelCount =   0;   /// 0 = 用 image._cInfo._mips
            /// <summary>
            /// imageView 覆盖的层范围(仅 2D/2D_ARRAY 语义)。
            /// _layerCount=0 表示用 image 的全部层:层数=6 时建 CUBE 视图,
            /// 否则建单层 2D 视图;非 0 时强制建 2D 视图,
            /// 用于把 cubemap 的某一个面单独作为渲染目标(反射探针逐面渲染)
            /// </summary>
            uint    _baseLayer  =   0;
            uint    _layerCount =   0;
        };
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGImageView(FEContext& ctx)
            :RSObject(ctx)
        {}

        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源图像视图</param>
        FEGImageView(const FEGImageView& other)
            :RSObject(other)
        {
            _cInfo  =   other._cInfo;
        }
        /// <summary>
        /// 获取图像视图创建参数
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const   auto&   cInfo() const
        {
            return  _cInfo;
        }
        /// <summary>
        /// 创建图像视图
        /// </summary>
        /// <param name="info">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool    create(const CreateInfo& info)  =   0;
    protected:
        CreateInfo    _cInfo;       ///< 图像视图创建参数
    };

    /// <summary>
    /// 图像视图智能指针别名
    /// </summary>
    using   GImgView        =   SharedPtr<FEGImageView>;
    /// <summary>
    /// 图像视图指针列表
    /// </summary>
    using   GImgViews       =   std::vector<GImgView>;
}


