#pragma     once

#include    "../FEFormat.hpp"
#include    "../FEAspect.hpp"
#include    "../FEImageUsage.hpp"
#include    "../FEImageLayout.hpp"
#include    "../FEImageType.hpp"
#include    "RSObject.h"
#include    "FEGImageView.h"
namespace   FE
{

    /// <summary>
    /// GPU 图像抽象基类,描述格式、尺寸、mip 与采样数等图像属性
    /// </summary>
    class   FE_API  FEGImage  :public RSObject
    {
    public:
        /// <summary>
        /// 图像创建参数
        /// </summary>
        struct  CreateInfo
        {
            FEFormat        _format;                    ///< 像素格式
            FEAspect        _aspect =   ASPECT_COLOR_BIT;   ///< 图像切面
            FEImageType     _type   =   IT_2D;          ///< 图像类型
            FEImageLayout   _layout =   IL_UNDEFINED;   ///< 当前图像布局
            ImageUsageBits  _usage  =   USAGE_TRANSFER_SRC | USAGE_TRANSFER_DST | USAGE_SAMPLED;    ///< 图像用途位
            uint            _width  =   0;              ///< 宽
            uint            _height =   0;              ///< 高
            uint            _depth  =   1;              ///< 深
            uint            _mips   =   1;              ///< mip 级数
            uint            _layer  =   1;              ///< 层数
            /// <summary>
            /// 采样数(MSAA):1=单采样,4=4x。多采样图像仅可作为 attachment 使用
            /// </summary>
            uint            _samples    =   1;
        };
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGImage(FEContext& ctx)
            :RSObject(ctx)
        {}

        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源图像</param>
        FEGImage(const FEGImage& other)
            :RSObject(other)
        {
            _cInfo  =   other._cInfo;
        }
        /// <summary>
        /// 获取图像创建参数
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const   auto&   cInfo() const
        {
            return  _cInfo;
        }

        /// <summary>
        /// 更新记录当前图像布局
        /// </summary>
        /// <param name="layout">新的图像布局</param>
        void    setLayout(FEImageLayout layout)
        {
            _cInfo._layout =   layout;
        }
        /// <summary>
        /// 包装外部原生图像(如交换链图像)时填写尺寸/格式信息,不做任何资源分配。
        /// 布局保持原值(默认 UNDEFINED),由渲染时的布局切换按需更新
        /// </summary>
        /// <param name="width">宽</param>
        /// <param name="height">高</param>
        /// <param name="format">像素格式</param>
        void    setNativeInfo(uint width,uint height,FEFormat format)
        {
            _cInfo._width   =   width;
            _cInfo._height  =   height;
            _cInfo._depth   =   1;
            _cInfo._mips    =   1;
            _cInfo._layer   =   1;
            _cInfo._format  =   format;
        }
        /// <summary>
        /// 创建图像
        /// </summary>
        /// <param name="info">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool        create(const CreateInfo& info)    =   0;
        /// <summary>
        /// 销毁图像资源
        /// </summary>
        virtual void        destroy()       =   0;
        /// <summary>
        /// 创建覆盖整张图像的视图
        /// </summary>
        /// <returns>图像视图</returns>
        virtual GImgView    createView()    =   0;
        /// <summary>
        /// 创建指定 mip 范围的 imageView(用于 pass1 只渲 mip0,透明管线采样完整链)
        /// 默认实现用 baseMip=0,levelCount=_cInfo._mips(等价无参版本)
        /// </summary>
        /// <param name="baseMip">起始 mip 级</param>
        /// <param name="levelCount">mip 级数</param>
        /// <returns>图像视图</returns>
        virtual GImgView    createView(uint baseMip,uint levelCount)
        {
            UNUSED(baseMip,levelCount);
            return  createView();
        }
        /// <summary>
        /// 创建覆盖指定 mip + 层范围的 imageView(baseLayer/layerCount 非 0 时建 2D 视图)
        /// 默认忽略层范围,退回 mip 版本;支持逐面渲染的后端(如 Vulkan)需重写
        /// </summary>
        /// <param name="baseMip">起始 mip 级</param>
        /// <param name="levelCount">mip 级数</param>
        /// <param name="baseLayer">起始层</param>
        /// <param name="layerCount">层数</param>
        /// <returns>图像视图</returns>
        virtual GImgView    createView(uint baseMip,uint levelCount,uint baseLayer,uint layerCount)
        {
            UNUSED(baseLayer,layerCount);
            return  createView(baseMip,levelCount);
        }
        /// <summary>
        /// 调整图像尺寸
        /// </summary>
        /// <param name="dims">新的宽高深三维尺寸</param>
        /// <param name="layer">新的层数,0 表示保持原值</param>
        /// <param name="mips">新的 mip 级数,0 表示保持原值</param>
        /// <returns>是否调整成功</returns>
        virtual bool        resize(const uint3& dims,uint layer,uint mips)
        {
            if (   dims.x == _cInfo._width
                && dims.y == _cInfo._height
                && dims.z == _cInfo._depth)
                return  false;

            CreateInfo  info    =   _cInfo;
            info._width         =   dims.x;
            info._height        =   dims.y;
            info._depth         =   dims.z;
            info._layer         =   layer == 0 ? _cInfo._layer : layer;
            info._mips          =   mips == 0  ? _cInfo._mips : mips;
            /// 销毁当前的资源
            destroy();
            /// 创建新的资源
            bool    result     =   create(info);
            if (result)
                fireNotify();
            return  result;
        }
    protected:
        CreateInfo    _cInfo;       ///< 图像创建参数
    };

    /// <summary>
    /// 图像智能指针别名
    /// </summary>
    using   GImage      =   SharedPtr<FEGImage>;
    /// <summary>
    /// 图像指针列表
    /// </summary>
    using   GImages     =   std::vector<GImage>;
}


