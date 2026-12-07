#pragma     once
#include    <utility>
#include    <vector>
#include    "RSObject.h"
#include    "../FEFormat.hpp"
#include    "FEGraphicEnums.h"
#include    "FEGImage.h"

namespace   FE
{
    /// <summary>
    /// 纹理对象:封装 2D 图像 + 视图 + 采样器,
    /// 作为 combined image sampler 绑定到描述符集
    /// (FEFilter/FEAddressMode 定义于 FEGraphicEnums.h)
    /// </summary>
    class   FE_API  FETexture : public RSObject
    {
    public:
        struct  CreateInfo
        {
            uint            _width      =   0;                      ///< 纹理宽
            uint            _height     =   0;                      ///< 纹理高
            FEFormat        _format     =   FMT_R8G8B8A8_UNORM;     ///< 像素格式
            FEFilter        _magFilter  =   FILTER_LINEAR;          ///< 放大过滤
            FEFilter        _minFilter  =   FILTER_LINEAR;          ///< 缩小过滤
            FEAddressMode   _addressMode =  ADDRESS_REPEAT;         ///< 寻址模式
            /// <summary>
            /// mip 级数(>1 时 update 需按 mip 逐级提供数据,采样器 maxLod=mips-1)
            /// </summary>
            uint8_t         _mips       =   1;
            /// <summary>
            /// 是否为 cubemap(6 面;update 数据按 面主序、面内 mip 顺序 紧密排布)
            /// </summary>
            bool            _cube       =   false;
            /// <summary>
            /// 数组层数(2D_ARRAY;数据按 层主序、层内 mip 顺序 紧密排布)。
            /// cubemap 时固定 6 层,此值忽略
            /// </summary>
            uint            _layers     =   1;
            /// <summary>
            /// 按 2D_ARRAY 视图创建(即使只有 1 层)。
            /// 着色器以 sampler2DArray 采样时必须开启,否则单层会退化成 2D 视图
            /// </summary>
            bool            _array      =   false;
            /// <summary>
            /// 是否作为渲染目标(color attachment + sampled 双用途,
            /// 如 transmission 场景折射纹理;此时无需 update 上传像素)
            /// </summary>
            bool            _renderTarget = false;
            /// <summary>
            /// 是否为深度/模板纹理(阴影图等):使用深度附件 + 采样双用途
            /// </summary>
            bool            _depth      =   false;
            /// <summary>
            /// 参数比较(含影响图像分配与采样器的全部字段,不含像素数据):
            /// create 重复调用时据此判断是否需要重建 GPU 资源
            /// </summary>
            /// <param name="other">对比的创建参数</param>
            /// <returns>全部字段是否一致</returns>
            bool    operator==(const CreateInfo& other) const
            {
                return  _width          ==  other._width
                    &&  _height         ==  other._height
                    &&  _format         ==  other._format
                    &&  _magFilter      ==  other._magFilter
                    &&  _minFilter      ==  other._minFilter
                    &&  _addressMode    ==  other._addressMode
                    &&  _mips           ==  other._mips
                    &&  _cube           ==  other._cube
                    &&  _layers         ==  other._layers
                    &&  _array          ==  other._array
                    &&  _renderTarget   ==  other._renderTarget
                    &&  _depth          ==  other._depth;
            }
            /// <summary>
            /// 参数不等比较
            /// </summary>
            /// <param name="other">对比的创建参数</param>
            /// <returns>字段是否存在差异</returns>
            bool    operator!=(const CreateInfo& other) const
            {
                return  !(*this == other);
            }
        };
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FETexture(FEContext& ctx)
            :RSObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源纹理</param>
        FETexture(const FETexture& other)
            :RSObject(other)
        {
            _cInfo  =   other._cInfo;
            _source =   other._source;
        }
        /// <summary>
        /// 设置纹理的来源对象(持有引用,可为 nullptr):
        /// FEFileBuffer(原始压缩文件字节)或 FEImage(CPU 图像)。
        /// 保存工程时只序列化该来源,打开时再解码/上传,避免在纹理里长期克隆一份像素。
        /// </summary>
        inline  void    setSource(const Object& source)
        {
            _source =   source;
        }
        /// <summary>
        /// 纹理来源对象;nullptr 表示该纹理没有可序列化的来源
        /// (如 1x1 默认纹理、渲染目标、程序生成的纹理)
        /// </summary>
        inline  Object  source() const
        {
            return  _source;
        }
        /// <summary>
        /// 获取创建信息
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const   auto&   cInfo() const
        {
            return  _cInfo;
        }
        /// <summary>
        /// 获取纹理宽度
        /// </summary>
        /// <returns>像素宽</returns>
        inline  uint    width() const
        {
            return  _cInfo._width;
        }
        /// <summary>
        /// 获取纹理高度
        /// </summary>
        /// <returns>像素高</returns>
        inline  uint    height() const
        {
            return  _cInfo._height;
        }
        /// <summary>
        /// 获取像素格式
        /// </summary>
        /// <returns>像素格式</returns>
        inline  auto    format() const
        {
            return  _cInfo._format;
        }
        /// <summary>
        /// mip 级数
        /// </summary>
        inline  uint    mips() const
        {
            return  _cInfo._mips;
        }
        /// <summary>
        /// 是否为 cubemap
        /// </summary>
        inline  bool    isCube() const
        {
            return  _cInfo._cube;
        }
        /// <summary>
        /// 数组层数(cubemap 为 6)
        /// </summary>
        inline  uint    layers() const
        {
            return  _cInfo._cube ? 6 : (_cInfo._layers > 0 ? _cInfo._layers : 1);
        }
        /// <summary>
        /// 是否按 2D_ARRAY 视图创建(单层数组也算)
        /// </summary>
        inline  bool    isArray() const
        {
            return  _cInfo._cube ? false : (_cInfo._array || _cInfo._layers > 1);
        }
        /// <summary>
        /// 创建 GPU 资源(image + view + sampler),可重复调用:
        /// 1. 已创建且参数一致:直接复用,不重建(像素内容保持不变,新数据用 update 上传)
        /// 2. 参数变化或上次未创建完整:先 destroy 旧资源,再按新参数重建
        /// </summary>
        virtual bool    create(const CreateInfo& info)  =   0;
        /// <summary>
        /// 上传像素数据(RAW 像素,按 format 紧密排布,行尾无 padding)
        /// </summary>
        virtual bool    update(const void* data,uint64 size)    =   0;
        /// <summary>
        /// 销毁释放 GPU 资源(image + view + sampler)
        /// </summary>
        virtual void    destroy() = 0;
        /// <summary>
        /// 底层 GPU 图像(用于创建指定 mip 范围的 imageView 等高级操作)
        /// </summary>
        virtual GImage  image() {   return  nullptr;    }
        /// <summary>
        /// 图像视图(render target 用法下作为 color attachment 挂到 RenderInfo._colors)
        /// </summary>
        virtual GImgView    imageView() {   return  nullptr;    }
    protected:
        CreateInfo  _cInfo;     ///< 纹理创建参数
        /// <summary>
        /// 纹理来源对象(FEFileBuffer / FEImage);保存工程时序列化它并据此重建纹理
        /// </summary>
        Object      _source;
    };

    /// <summary>
    /// 纹理智能指针别名
    /// </summary>
    using   TexPtr  =   SharedPtr<FETexture>;
    /// <summary>
    /// 纹理指针列表
    /// </summary>
    using   TexPtrs =   std::vector<TexPtr>;
}
