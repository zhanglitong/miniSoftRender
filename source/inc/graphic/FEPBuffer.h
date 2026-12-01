#pragma     once

#include    "../FEDefine.h"
#include    "../FEObject.h"
#include    "../FEColor.hpp"
#include    "../FEMath.hpp"

namespace   FE
{
    /// <summary>
    /// 像素缓冲区基类(类型擦除用)
    /// </summary>
    class   PixelBuffer
    {
    public:
    };
    /// <summary>
    /// 定长二维像素缓冲区
    /// </summary>
    template<class T,size_t _W,size_t _H>
    class   TPixelBuffer :public PixelBuffer
    {
    public:
        /// <summary>
        /// 获取宽度
        /// </summary>
        /// <returns>像素列数</returns>
        inline  size_t  width() const
        {
            return  _W;
        }
        /// <summary>
        /// 获取高度
        /// </summary>
        /// <returns>像素行数</returns>
        inline  size_t  height() const
        {
            return  _H;
        }
        /// <summary>
        /// 获取像素总数
        /// </summary>
        /// <returns>像素总数</returns>
        inline  size_t  size() const
        {
            return  _W * _H;
        }
        /// <summary>
        /// 获取只读数据指针
        /// </summary>
        /// <returns>数据首地址</returns>
        const   T*      ptr() const
        {
            return  _data.data();
        }
        /// <summary>
        /// 获取可写数据指针
        /// </summary>
        /// <returns>数据首地址</returns>
        inline  T*      ptr()
        {
            return  _data.data();
        }
        /// <summary>
        /// 获取指定行的只读首地址
        /// </summary>
        /// <param name="row">行号</param>
        /// <returns>该行数据首地址</returns>
        const   T*      rowAt(uint16_t row) const
        {
            return  _data.data()  + row * _W;
        }
        /// <summary>
        /// 获取指定行的可写首地址
        /// </summary>
        /// <param name="row">行号</param>
        /// <returns>该行数据首地址</returns>
        inline  T*      rowAt(uint16_t row)
        {
            return  _data.data()  + row * _W;
        }
        /// <summary>
        /// 获取指定行列的只读数据地址
        /// </summary>
        /// <param name="row">行号</param>
        /// <param name="col">列号</param>
        /// <returns>该像素数据地址</returns>
        const   T*      dataOffset(uint16_t row,uint16_t col) const
        {
            return  _data.data()  + (row * _W + col );
        }
        /// <summary>
        /// 获取指定行列的可写数据地址
        /// </summary>
        /// <param name="row">行号</param>
        /// <param name="col">列号</param>
        /// <returns>该像素数据地址</returns>
        inline  T*      dataOffset(uint16_t row ,uint16_t col)
        {
            return  _data.data()  + (row * _W + col );
        }
        /// <summary>
        /// 获取在大缓冲区上的坐标范围
        /// </summary>
        /// <returns>矩形范围常量引用</returns>
        inline  auto&   rect() const
        {
            return  _rect;
        }
    public:
        /// <summary>
        /// 在大缓冲区上的坐标范围
        /// </summary>
        RectU16                 _rect;
        std::array<T,_W * _H>   _data;      ///< 像素数据
    };


    static  constexpr   uint16  _TileW  =   32;     ///< 瓦片宽
    static  constexpr   uint16  _TileH  =   32;     ///< 瓦片高

    /// <summary>
    /// 瓦片存储类型必须随颜色类型变化(原硬编码float4导致瓦片元素类型与ColorT不匹配)
    /// </summary>
    template<class T>
    using   PTileBuffer =   TPixelBuffer<T,_TileW,_TileH>;
    /// <summary>
    /// 32x32 浮点四元组瓦片
    /// </summary>
    using   PB32x32     =   PTileBuffer<float4>;
    /// <summary>
    /// 32x32 浮点四元组瓦片列表
    /// </summary>
    using   PB32x32s    =   std::vector<PB32x32>;
    /// <summary>
    /// 分块像素缓冲基类
    /// </summary>
    class   FEPBuffer :public FEObject
    {
    public:
        /// <summary>
        /// FEObject没有默认构造,派生类必须显式转发上下文
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEPBuffer(FEContext& ctx)
            :FEObject(ctx)
        {}
    };

    /// <summary>
    /// 分块像素缓冲智能指针别名
    /// </summary>
    using   PBufferPtr  =   SharedPtr<FEPBuffer>;
    /// <summary>
    /// 带颜色类型的分块像素缓冲
    /// </summary>
    template<class ColorT>
    class   TPBuffer :public FEPBuffer
    {
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        TPBuffer(FEContext& ctx)
            :FEPBuffer(ctx)
        {}
        /// <summary>
        /// 一个快的大小
        /// </summary>
        /// <returns>单个瓦片的宽高</returns>
        ushort2     cellSize() const
        {
            return  ushort2(_TileW,_TileH);
        }
        /// <summary>
        /// 横向与纵向共有多少个块
        /// </summary>
        /// <returns>横向与纵向的块数</returns>
        ushort2     gridSize() const
        {
            return  _blocks;
        }
        /// <summary>
        /// 获取裁剪范围
        /// </summary>
        /// <returns>裁剪矩形</returns>
        RectU16     clip() const
        {
            return  _clip;
        }
        /// <summary>
        /// 获取视口范围
        /// </summary>
        /// <returns>视口矩形</returns>
        RectU16     viewport() const
        {
            return  _viewport;
        }
        /// <summary>
        /// 获取瓦片列表
        /// </summary>
        /// <returns>瓦片列表引用</returns>
        auto&       tiles()
        {
            return  _tiles;
        }
        /// <summary>
        /// 获取瓦片列表(const)
        /// </summary>
        /// <returns>瓦片列表常量引用</returns>
        auto&       tiles() const
        {
            return  _tiles;
        }
        /// <summary>
        /// 按宽高创建分块缓冲
        /// </summary>
        /// <param name="w">缓冲宽度</param>
        /// <param name="h">缓冲高度</param>
        /// <returns>是否创建成功</returns>
        bool    create(uint16 w,uint16 h)
        {
            _clip       =   RectU16(0,0,w,h);
            _viewport   =   RectU16(0,0,w,h);
            /// 每个方向向上取整的块数(+优先级高于?:,必须加括号,否则恒为1)
            _blocks.x   =   w/_TileW + ((w%_TileW) ? 1 : 0);
            _blocks.y   =   h/_TileH + ((h%_TileH) ? 1 : 0);
            _tiles.resize(_blocks.x * _blocks.y);
            for (uint16_t y = 0; y < _blocks.y; ++y)
            {
                for (uint16_t x = 0; x < _blocks.x ; ++x)
                {
                    /// 瓦片在大缓冲区上的坐标范围(左,上,右,下),右下角必须是起点加边长
                    RectU16 temp(x * _TileW ,y * _TileH,x * _TileW + _TileW,y * _TileH + _TileH);
                    _tiles[y * _blocks.x + x]._rect  =   _clip.intersection(temp);
                }
            }
            return  true;
        }
        /// <summary>
        /// 销毁分块缓冲
        /// </summary>
        void    destroy()
        {}
    protected:
        RectU16     _clip       =   {0,0,1,1};  ///< 裁剪范围
        RectU16     _viewport   =   {0,0,1,1};  ///< 视口范围
        ushort2     _blocks;                    ///< 横向与纵向的块数
        std::vector<PTileBuffer<ColorT>>    _tiles;     ///< 瓦片列表
    };

    /// <summary>
    /// 浮点四元组分块像素缓冲别名
    /// </summary>
    using   PBOFloat4   =   TPBuffer<float4>;
}
