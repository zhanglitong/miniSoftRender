#pragma     once
#include    <string>
#include    "../inc/FEObject.h"
#include    "../inc/FEMath.hpp"
#include    "../inc/FEColor.hpp"
#include    "../inc/FEFlags.hpp"
#include    "../inc/FEFormat.hpp"
#include    "../inc/FEFormatHelper.hpp"

namespace   FE
{
    /// <summary>
    /// 图像的最基本单元: [x*y*z*fmt]
    /// 数组[layers] * ( [x*y*z*fmt] + [x>>1*y>>1*z>>1*fmt] + ...]
    /// </summary>
    struct  FEImageSource
    {
        uint8_t*    _buffer =   nullptr;
        uint32_t    _width  =   0;
        uint32_t    _height =   0;
        FEFormat    _format =   FMT_NONE;
        /// <summary>
        /// 单位字节
        /// </summary>
        uint16_t    _align  =   4;
        /// <summary>
        /// 缓存，可以通过 _align + _format 得出
        /// </summary>
        uint32_t    _pitch  =   0;
        /// <summary>
        /// 如果 _align / format 发生变化，需要更新一下
        /// </summary>
        inline  void    update()
        {
            _pitch  =   FEFormatHelper::pitch(_width,_align,_format);
        }
        /// <summary>
        /// 格式
        /// </summary>
        /// <returns>像素格式</returns>
        inline  auto    format() const
        {
            return  _format;
        }
        /// <summary>
        /// 宽度
        /// </summary>
        /// <returns>图像宽度(像素)</returns>
        inline  auto    width()  const
        {
            return  _width;
        }
        /// <summary>
        /// 高度
        /// </summary>
        /// <returns>图像高度(像素)</returns>
        inline  auto    height() const
        {
            return  _height;
        }
        /// <summary>
        /// 一行数据大小
        /// </summary>
        /// <returns>一行数据的字节数(含对齐填充)</returns>
        inline  auto    pitch()  const
        {
            return  _pitch;
        }
        /// <summary>
        /// 原始数据地址
        /// </summary>
        /// <returns>原始数据首地址</returns>
        inline  auto    data()
        {
            return  _buffer;
        }
        /// <summary>
        /// 原始数据地址(只读)
        /// </summary>
        /// <returns>只读原始数据首地址</returns>
        const   auto    data() const
        {
            return  _buffer;
        }
        /// <summary>
        /// 按指定类型访问原始数据首地址
        /// </summary>
        /// <returns>强转为 TType 指针的数据首地址</returns>
        template<class TType>
        inline  TType*  dataAs()
        {
            return  (TType*)_buffer;
        }
        /// <summary>
        /// 得到当前数据的首地址(只读)
        /// </summary>
        /// <returns>强转为 TType 指针的只读数据首地址</returns>
        template<class TType>
        const   TType*  dataAs()  const
        {
            return  (const TType*)_buffer;
        }
        /// <summary>
        /// 获取指定行数据首地址
        /// </summary>
        /// <param name="row">行索引</param>
        /// <param name="col">列索引</param>
        /// <returns>该行该列像素的首地址</returns>
        template<class TType = uint8>
        inline  TType*  dataOffset(uint32_t row,uint32_t col)
        {
            return  (TType*)(_buffer + row * pitch() + col * FEFormatHelper::sizeOf(_format));
        }
        /// <summary>
        /// 获取指定行数据首地址(只读)
        /// </summary>
        /// <param name="row">行索引</param>
        /// <param name="col">列索引</param>
        /// <returns>该行该列像素的只读首地址</returns>
        template<class TType = uint8>
        const   TType*  dataOffset(uint32_t row,uint32_t col) const
        {
            return  (TType*)(_buffer + row * pitch() + col *  FEFormatHelper::sizeOf(_format));
        }
        /// <summary>
        /// 得到一行数据的首地址
        /// </summary>
        /// <param name="row">行索引</param>
        /// <returns>该行数据首地址</returns>
        template<class TType  = uint8>
        inline  TType*  rowAt(uint32_t row)
        {
            auto    pData   =   _buffer + pitch() * row;
            return  (TType*)pData;
        }
        /// <summary>
        /// 得到一行数据的首地址(只读)
        /// </summary>
        /// <param name="row">行索引</param>
        /// <returns>该行数据只读首地址</returns>
        template<class TType  = uint8>
        const   TType*  rowAt(uint32_t row)  const
        {
            const auto  pData   =   _buffer + pitch() * row;
            return  (const TType*)pData;
        }
        /// <summary>
        /// 设置一个像素
        /// </summary>
        /// <param name="x">列索引</param>
        /// <param name="y">行索引</param>
        /// <param name="data">要写入的像素值</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<class TType>
        inline  auto&   setPixel(uint32_t x,uint32_t y,const TType& data)
        {
            TType*  pRow    =   rowAt<TType>(y);
            TType*  pixel   =   pRow + x;
                    *pixel  =   data;
            return  *this;
        }
        /// <summary>
        /// 对指定的区域填充固定值
        /// </summary>
        /// <typeparam name="TFrom">颜色对象类型</typeparam>
        /// <param name="rect">区域范围</param>
        /// <param name="color">颜色值</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<class TFrom>
        inline  auto&   fillRect(const RectU32& rect,const TFrom& color)
        {
            switch(_format)
            {
            case FMT_R8_UNORM               :  return  convert<TFrom,TypeOfFormat<FMT_R8_UNORM             >>(rect,color);
            case FMT_R8_SNORM               :  return  convert<TFrom,TypeOfFormat<FMT_R8_SNORM             >>(rect,color);
            case FMT_R8_USCALED             :  return  convert<TFrom,TypeOfFormat<FMT_R8_USCALED           >>(rect,color);
            case FMT_R8_SSCALED             :  return  convert<TFrom,TypeOfFormat<FMT_R8_SSCALED           >>(rect,color);
            case FMT_R8_UINT                :  return  convert<TFrom,TypeOfFormat<FMT_R8_UINT              >>(rect,color);
            case FMT_R8_SINT                :  return  convert<TFrom,TypeOfFormat<FMT_R8_SINT              >>(rect,color);
            case FMT_R4G4_UNORM             :  return  convert<TFrom,TypeOfFormat<FMT_R4G4_UNORM           >>(rect,color);

            case FMT_R8G8_UNORM             :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_UNORM            >>(rect,color);
            case FMT_R8G8_SNORM             :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_SNORM            >>(rect,color);
            case FMT_R8G8_USCALED           :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_USCALED          >>(rect,color);
            case FMT_R8G8_SSCALED           :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_SSCALED          >>(rect,color);
            case FMT_R8G8_UINT              :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_UINT             >>(rect,color);
            case FMT_R8G8_SINT              :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_SINT             >>(rect,color);

            case FMT_R4G4B4A4_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_R4G4B4A4_UNORM       >>(rect,color);
            case FMT_B4G4R4A4_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_B4G4R4A4_UNORM       >>(rect,color);
            case FMT_R5G6B5_UNORM           :  return  convert<TFrom,TypeOfFormat<FMT_R5G6B5_UNORM         >>(rect,color);
            case FMT_B5G6R5_UNORM           :  return  convert<TFrom,TypeOfFormat<FMT_B5G6R5_UNORM         >>(rect,color);
            case FMT_R5G5B5A1_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_R5G5B5A1_UNORM       >>(rect,color);
            case FMT_B5G5R5A1_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_B5G5R5A1_UNORM       >>(rect,color);
            case FMT_A1R5G5B5_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_A1R5G5B5_UNORM       >>(rect,color);

            case FMT_R8G8B8_UNORM           :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_UNORM          >>(rect,color);
            case FMT_R8G8B8_SNORM           :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_SNORM          >>(rect,color);
            case FMT_R8G8B8_USCALED         :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_USCALED        >>(rect,color);
            case FMT_R8G8B8_SSCALED         :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_SSCALED        >>(rect,color);
            case FMT_R8G8B8_UINT            :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_UINT           >>(rect,color);
            case FMT_R8G8B8_SINT            :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_SINT           >>(rect,color);

            case FMT_R8G8B8A8_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_UNORM        >>(rect,color);
            case FMT_R8G8B8A8_SNORM         :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_SNORM        >>(rect,color);
            case FMT_R8G8B8A8_USCALED       :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_USCALED      >>(rect,color);
            case FMT_R8G8B8A8_SSCALED       :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_SSCALED      >>(rect,color);
            case FMT_R8G8B8A8_UINT          :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_UINT         >>(rect,color);
            case FMT_R8G8B8A8_SINT          :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_SINT         >>(rect,color);

            case FMT_A2B10G10R10_UNORM      :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_UNORM    >>(rect,color);
            case FMT_A2B10G10R10_SNORM      :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_SNORM    >>(rect,color);
            case FMT_A2B10G10R10_USCALED    :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_USCALED  >>(rect,color);
            case FMT_A2B10G10R10_SSCALED    :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_SSCALED  >>(rect,color);
            case FMT_A2B10G10R10_UINT       :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_UINT     >>(rect,color);
            case FMT_A2B10G10R10_SINT       :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_SINT     >>(rect,color);

            case FMT_R16_UNORM              :  return  convert<TFrom,TypeOfFormat<FMT_R16_UNORM            >>(rect,color);
            case FMT_R16_SNORM              :  return  convert<TFrom,TypeOfFormat<FMT_R16_SNORM            >>(rect,color);
            case FMT_R16_USCALED            :  return  convert<TFrom,TypeOfFormat<FMT_R16_USCALED          >>(rect,color);
            case FMT_R16_SSCALED            :  return  convert<TFrom,TypeOfFormat<FMT_R16_SSCALED          >>(rect,color);
            case FMT_R16_UINT               :  return  convert<TFrom,TypeOfFormat<FMT_R16_UINT             >>(rect,color);
            case FMT_R16_SINT               :  return  convert<TFrom,TypeOfFormat<FMT_R16_SINT             >>(rect,color);

            case FMT_R16G16_UNORM           :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_UNORM          >>(rect,color);
            case FMT_R16G16_SNORM           :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_SNORM          >>(rect,color);
            case FMT_R16G16_USCALED         :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_USCALED        >>(rect,color);
            case FMT_R16G16_SSCALED         :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_SSCALED        >>(rect,color);
            case FMT_R16G16_UINT            :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_UINT           >>(rect,color);
            case FMT_R16G16_SINT            :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_SINT           >>(rect,color);

            case FMT_R16G16B16_UNORM        :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_UNORM       >>(rect,color);
            case FMT_R16G16B16_SNORM        :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_SNORM       >>(rect,color);
            case FMT_R16G16B16_USCALED      :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_USCALED     >>(rect,color);
            case FMT_R16G16B16_SSCALED      :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_SSCALED     >>(rect,color);
            case FMT_R16G16B16_UINT         :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_UINT        >>(rect,color);
            case FMT_R16G16B16_SINT         :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_SINT        >>(rect,color);

            case FMT_R16G16B16A16_UNORM     :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_UNORM    >>(rect,color);
            case FMT_R16G16B16A16_SNORM     :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_SNORM    >>(rect,color);
            case FMT_R16G16B16A16_USCALED   :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_USCALED  >>(rect,color);
            case FMT_R16G16B16A16_SSCALED   :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_SSCALED  >>(rect,color);
            case FMT_R16G16B16A16_UINT      :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_UINT     >>(rect,color);
            case FMT_R16G16B16A16_SINT      :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_SINT     >>(rect,color);

            case FMT_R32_UINT               :  return  convert<TFrom,TypeOfFormat<FMT_R32_UINT              >>(rect,color);
            case FMT_R32_SINT               :  return  convert<TFrom,TypeOfFormat<FMT_R32_SINT              >>(rect,color);

            case FMT_R32G32_UINT            :  return  convert<TFrom,TypeOfFormat<FMT_R32G32_UINT           >>(rect,color);
            case FMT_R32G32_SINT            :  return  convert<TFrom,TypeOfFormat<FMT_R32G32_SINT           >>(rect,color);

            case FMT_R32G32B32_UINT         :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32_UINT        >>(rect,color);
            case FMT_R32G32B32_SINT         :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32_SINT        >>(rect,color);

            case FMT_R32G32B32A32_UINT      :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32A32_UINT     >>(rect,color);
            case FMT_R32G32B32A32_SINT      :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32A32_SINT     >>(rect,color);

            case FMT_R16_FLOAT              :  return  convert<TFrom,TypeOfFormat<FMT_R16_FLOAT             >>(rect,color);
            case FMT_R16G16_FLOAT           :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_FLOAT          >>(rect,color);
            case FMT_R16G16B16_FLOAT        :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_FLOAT       >>(rect,color);
            case FMT_R16G16B16A16_FLOAT     :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_FLOAT    >>(rect,color);

            case FMT_R32_FLOAT              :  return  convert<TFrom,TypeOfFormat<FMT_R32_FLOAT             >>(rect,color);
            case FMT_R32G32_FLOAT           :  return  convert<TFrom,TypeOfFormat<FMT_R32G32_FLOAT          >>(rect,color);
            case FMT_R32G32B32_FLOAT        :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32_FLOAT       >>(rect,color);
            case FMT_R32G32B32A32_FLOAT     :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32A32_FLOAT    >>(rect,color);

            case FMT_D16_UNORM              :  return  convert<TFrom,TypeOfFormat<FMT_D16_UNORM             >>(rect,color);
            case FMT_D32_UNORM              :  return  convert<TFrom,TypeOfFormat<FMT_D32_UNORM             >>(rect,color);
            }
            return  *this;
        }
        /// <summary>
        /// 对指定的区域填充值
        /// </summary>
        /// <typeparam name="TFrom">颜色对象类型</typeparam>
        /// <param name="rect">区域范围</param>
        /// <param name="color">颜色数组(必须连续)</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<class TFrom>
        inline  auto&   fillRect(const RectU32& rect,const TFrom* color)
        {
            switch(_format)
            {
            case FMT_R8_UNORM               :  return  convert<TFrom,TypeOfFormat<FMT_R8_UNORM              >>(rect,color);
            case FMT_R8_SNORM               :  return  convert<TFrom,TypeOfFormat<FMT_R8_SNORM              >>(rect,color);
            case FMT_R8_USCALED             :  return  convert<TFrom,TypeOfFormat<FMT_R8_USCALED            >>(rect,color);
            case FMT_R8_SSCALED             :  return  convert<TFrom,TypeOfFormat<FMT_R8_SSCALED            >>(rect,color);
            case FMT_R8_UINT                :  return  convert<TFrom,TypeOfFormat<FMT_R8_UINT               >>(rect,color);
            case FMT_R8_SINT                :  return  convert<TFrom,TypeOfFormat<FMT_R8_SINT               >>(rect,color);
            case FMT_R4G4_UNORM             :  return  convert<TFrom,TypeOfFormat<FMT_R4G4_UNORM            >>(rect,color);

            case FMT_R8G8_UNORM             :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_UNORM            >>(rect,color);
            case FMT_R8G8_SNORM             :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_SNORM            >>(rect,color);
            case FMT_R8G8_USCALED           :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_USCALED          >>(rect,color);
            case FMT_R8G8_SSCALED           :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_SSCALED          >>(rect,color);
            case FMT_R8G8_UINT              :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_UINT             >>(rect,color);
            case FMT_R8G8_SINT              :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_SINT             >>(rect,color);

            case FMT_R4G4B4A4_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_R4G4B4A4_UNORM        >>(rect,color);
            case FMT_B4G4R4A4_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_B4G4R4A4_UNORM        >>(rect,color);
            case FMT_R5G6B5_UNORM           :  return  convert<TFrom,TypeOfFormat<FMT_R5G6B5_UNORM          >>(rect,color);
            case FMT_B5G6R5_UNORM           :  return  convert<TFrom,TypeOfFormat<FMT_B5G6R5_UNORM          >>(rect,color);
            case FMT_R5G5B5A1_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_R5G5B5A1_UNORM        >>(rect,color);
            case FMT_B5G5R5A1_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_B5G5R5A1_UNORM        >>(rect,color);
            case FMT_A1R5G5B5_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_A1R5G5B5_UNORM        >>(rect,color);

            case FMT_R8G8B8_UNORM           :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_UNORM          >>(rect,color);
            case FMT_R8G8B8_SNORM           :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_SNORM          >>(rect,color);
            case FMT_R8G8B8_USCALED         :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_USCALED        >>(rect,color);
            case FMT_R8G8B8_SSCALED         :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_SSCALED        >>(rect,color);
            case FMT_R8G8B8_UINT            :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_UINT           >>(rect,color);
            case FMT_R8G8B8_SINT            :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_SINT           >>(rect,color);

            case FMT_R8G8B8A8_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_UNORM        >>(rect,color);
            case FMT_R8G8B8A8_SNORM         :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_SNORM        >>(rect,color);
            case FMT_R8G8B8A8_USCALED       :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_USCALED      >>(rect,color);
            case FMT_R8G8B8A8_SSCALED       :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_SSCALED      >>(rect,color);
            case FMT_R8G8B8A8_UINT          :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_UINT         >>(rect,color);
            case FMT_R8G8B8A8_SINT          :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_SINT         >>(rect,color);

            case FMT_A2B10G10R10_UNORM      :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_UNORM     >>(rect,color);
            case FMT_A2B10G10R10_SNORM      :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_SNORM     >>(rect,color);
            case FMT_A2B10G10R10_USCALED    :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_USCALED   >>(rect,color);
            case FMT_A2B10G10R10_SSCALED    :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_SSCALED   >>(rect,color);
            case FMT_A2B10G10R10_UINT       :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_UINT      >>(rect,color);
            case FMT_A2B10G10R10_SINT       :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_SINT      >>(rect,color);

            case FMT_R16_UNORM              :  return  convert<TFrom,TypeOfFormat<FMT_R16_UNORM             >>(rect,color);
            case FMT_R16_SNORM              :  return  convert<TFrom,TypeOfFormat<FMT_R16_SNORM             >>(rect,color);
            case FMT_R16_USCALED            :  return  convert<TFrom,TypeOfFormat<FMT_R16_USCALED           >>(rect,color);
            case FMT_R16_SSCALED            :  return  convert<TFrom,TypeOfFormat<FMT_R16_SSCALED           >>(rect,color);
            case FMT_R16_UINT               :  return  convert<TFrom,TypeOfFormat<FMT_R16_UINT              >>(rect,color);
            case FMT_R16_SINT               :  return  convert<TFrom,TypeOfFormat<FMT_R16_SINT              >>(rect,color);

            case FMT_R16G16_UNORM           :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_UNORM          >>(rect,color);
            case FMT_R16G16_SNORM           :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_SNORM          >>(rect,color);
            case FMT_R16G16_USCALED         :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_USCALED        >>(rect,color);
            case FMT_R16G16_SSCALED         :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_SSCALED        >>(rect,color);
            case FMT_R16G16_UINT            :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_UINT           >>(rect,color);
            case FMT_R16G16_SINT            :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_SINT           >>(rect,color);

            case FMT_R16G16B16_UNORM        :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_UNORM       >>(rect,color);
            case FMT_R16G16B16_SNORM        :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_SNORM       >>(rect,color);
            case FMT_R16G16B16_USCALED      :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_USCALED     >>(rect,color);
            case FMT_R16G16B16_SSCALED      :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_SSCALED     >>(rect,color);
            case FMT_R16G16B16_UINT         :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_UINT        >>(rect,color);
            case FMT_R16G16B16_SINT         :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_SINT        >>(rect,color);

            case FMT_R16G16B16A16_UNORM     :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_UNORM    >>(rect,color);
            case FMT_R16G16B16A16_SNORM     :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_SNORM    >>(rect,color);
            case FMT_R16G16B16A16_USCALED   :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_USCALED  >>(rect,color);
            case FMT_R16G16B16A16_SSCALED   :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_SSCALED  >>(rect,color);
            case FMT_R16G16B16A16_UINT      :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_UINT     >>(rect,color);
            case FMT_R16G16B16A16_SINT      :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_SINT     >>(rect,color);

            case FMT_R32_UINT               :  return  convert<TFrom,TypeOfFormat<FMT_R32_UINT              >>(rect,color);
            case FMT_R32_SINT               :  return  convert<TFrom,TypeOfFormat<FMT_R32_SINT              >>(rect,color);

            case FMT_R32G32_UINT            :  return  convert<TFrom,TypeOfFormat<FMT_R32G32_UINT           >>(rect,color);
            case FMT_R32G32_SINT            :  return  convert<TFrom,TypeOfFormat<FMT_R32G32_SINT           >>(rect,color);

            case FMT_R32G32B32_UINT         :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32_UINT        >>(rect,color);
            case FMT_R32G32B32_SINT         :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32_SINT        >>(rect,color);

            case FMT_R32G32B32A32_UINT      :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32A32_UINT     >>(rect,color);
            case FMT_R32G32B32A32_SINT      :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32A32_SINT     >>(rect,color);

            case FMT_R16_FLOAT              :  return  convert<TFrom,TypeOfFormat<FMT_R16_FLOAT             >>(rect,color);
            case FMT_R16G16_FLOAT           :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_FLOAT          >>(rect,color);
            case FMT_R16G16B16_FLOAT        :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_FLOAT       >>(rect,color);
            case FMT_R16G16B16A16_FLOAT     :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_FLOAT    >>(rect,color);

            case FMT_R32_FLOAT              :  return  convert<TFrom,TypeOfFormat<FMT_R32_FLOAT             >>(rect,color);
            case FMT_R32G32_FLOAT           :  return  convert<TFrom,TypeOfFormat<FMT_R32G32_FLOAT          >>(rect,color);
            case FMT_R32G32B32_FLOAT        :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32_FLOAT       >>(rect,color);
            case FMT_R32G32B32A32_FLOAT     :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32A32_FLOAT    >>(rect,color);

            case FMT_D16_UNORM              :  return  convert<TFrom,TypeOfFormat<FMT_D16_UNORM             >>(rect,color);
            case FMT_D32_UNORM              :  return  convert<TFrom,TypeOfFormat<FMT_D32_UNORM             >>(rect,color);
            }
            return  *this;
        }
        /// <summary>
        /// 对指定的区域填充值
        /// rtSrc.width()  == rtDst.width()
        /// rtSrc.height() == rtDst.height()
        ///
        /// </summary>
        /// <typeparam name="TFrom">数据类型</typeparam>
        /// <param name="rtDst">目标矩形区域，数据覆盖的区域</param>
        /// <param name="src">数据源</param>
        /// <param name="rtSrc">数据源区域,主要top,left有效,right,bottom 暂时无效,</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<class TFrom>
        inline  auto&   fillRect(const RectU32& rtDst,const FEImageSource& src,const RectU32& rtSrc)
        {
            switch(_format)
            {
            case FMT_R8_UNORM               :  return  convert<TFrom,TypeOfFormat<FMT_R8_UNORM              >>(rtDst,src,rtSrc);
            case FMT_R8_SNORM               :  return  convert<TFrom,TypeOfFormat<FMT_R8_SNORM              >>(rtDst,src,rtSrc);
            case FMT_R8_USCALED             :  return  convert<TFrom,TypeOfFormat<FMT_R8_USCALED            >>(rtDst,src,rtSrc);
            case FMT_R8_SSCALED             :  return  convert<TFrom,TypeOfFormat<FMT_R8_SSCALED            >>(rtDst,src,rtSrc);
            case FMT_R8_UINT                :  return  convert<TFrom,TypeOfFormat<FMT_R8_UINT               >>(rtDst,src,rtSrc);
            case FMT_R8_SINT                :  return  convert<TFrom,TypeOfFormat<FMT_R8_SINT               >>(rtDst,src,rtSrc);
            case FMT_R4G4_UNORM             :  return  convert<TFrom,TypeOfFormat<FMT_R4G4_UNORM            >>(rtDst,src,rtSrc);

            case FMT_R8G8_UNORM             :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_UNORM            >>(rtDst,src,rtSrc);
            case FMT_R8G8_SNORM             :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_SNORM            >>(rtDst,src,rtSrc);
            case FMT_R8G8_USCALED           :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_USCALED          >>(rtDst,src,rtSrc);
            case FMT_R8G8_SSCALED           :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_SSCALED          >>(rtDst,src,rtSrc);
            case FMT_R8G8_UINT              :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_UINT             >>(rtDst,src,rtSrc);
            case FMT_R8G8_SINT              :  return  convert<TFrom,TypeOfFormat<FMT_R8G8_SINT             >>(rtDst,src,rtSrc);

            case FMT_R4G4B4A4_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_R4G4B4A4_UNORM        >>(rtDst,src,rtSrc);
            case FMT_B4G4R4A4_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_B4G4R4A4_UNORM        >>(rtDst,src,rtSrc);
            case FMT_R5G6B5_UNORM           :  return  convert<TFrom,TypeOfFormat<FMT_R5G6B5_UNORM          >>(rtDst,src,rtSrc);
            case FMT_B5G6R5_UNORM           :  return  convert<TFrom,TypeOfFormat<FMT_B5G6R5_UNORM          >>(rtDst,src,rtSrc);
            case FMT_R5G5B5A1_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_R5G5B5A1_UNORM        >>(rtDst,src,rtSrc);
            case FMT_B5G5R5A1_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_B5G5R5A1_UNORM        >>(rtDst,src,rtSrc);
            case FMT_A1R5G5B5_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_A1R5G5B5_UNORM        >>(rtDst,src,rtSrc);

            case FMT_R8G8B8_UNORM           :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_UNORM          >>(rtDst,src,rtSrc);
            case FMT_R8G8B8_SNORM           :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_SNORM          >>(rtDst,src,rtSrc);
            case FMT_R8G8B8_USCALED         :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_USCALED        >>(rtDst,src,rtSrc);
            case FMT_R8G8B8_SSCALED         :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_SSCALED        >>(rtDst,src,rtSrc);
            case FMT_R8G8B8_UINT            :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_UINT           >>(rtDst,src,rtSrc);
            case FMT_R8G8B8_SINT            :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8_SINT           >>(rtDst,src,rtSrc);

            case FMT_R8G8B8A8_UNORM         :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_UNORM        >>(rtDst,src,rtSrc);
            case FMT_R8G8B8A8_SNORM         :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_SNORM        >>(rtDst,src,rtSrc);
            case FMT_R8G8B8A8_USCALED       :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_USCALED      >>(rtDst,src,rtSrc);
            case FMT_R8G8B8A8_SSCALED       :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_SSCALED      >>(rtDst,src,rtSrc);
            case FMT_R8G8B8A8_UINT          :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_UINT         >>(rtDst,src,rtSrc);
            case FMT_R8G8B8A8_SINT          :  return  convert<TFrom,TypeOfFormat<FMT_R8G8B8A8_SINT         >>(rtDst,src,rtSrc);

            case FMT_A2B10G10R10_UNORM      :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_UNORM     >>(rtDst,src,rtSrc);
            case FMT_A2B10G10R10_SNORM      :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_SNORM     >>(rtDst,src,rtSrc);
            case FMT_A2B10G10R10_USCALED    :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_USCALED   >>(rtDst,src,rtSrc);
            case FMT_A2B10G10R10_SSCALED    :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_SSCALED   >>(rtDst,src,rtSrc);
            case FMT_A2B10G10R10_UINT       :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_UINT      >>(rtDst,src,rtSrc);
            case FMT_A2B10G10R10_SINT       :  return  convert<TFrom,TypeOfFormat<FMT_A2B10G10R10_SINT      >>(rtDst,src,rtSrc);

            case FMT_R16_UNORM              :  return  convert<TFrom,TypeOfFormat<FMT_R16_UNORM             >>(rtDst,src,rtSrc);
            case FMT_R16_SNORM              :  return  convert<TFrom,TypeOfFormat<FMT_R16_SNORM             >>(rtDst,src,rtSrc);
            case FMT_R16_USCALED            :  return  convert<TFrom,TypeOfFormat<FMT_R16_USCALED           >>(rtDst,src,rtSrc);
            case FMT_R16_SSCALED            :  return  convert<TFrom,TypeOfFormat<FMT_R16_SSCALED           >>(rtDst,src,rtSrc);
            case FMT_R16_UINT               :  return  convert<TFrom,TypeOfFormat<FMT_R16_UINT              >>(rtDst,src,rtSrc);
            case FMT_R16_SINT               :  return  convert<TFrom,TypeOfFormat<FMT_R16_SINT              >>(rtDst,src,rtSrc);

            case FMT_R16G16_UNORM           :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_UNORM          >>(rtDst,src,rtSrc);
            case FMT_R16G16_SNORM           :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_SNORM          >>(rtDst,src,rtSrc);
            case FMT_R16G16_USCALED         :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_USCALED        >>(rtDst,src,rtSrc);
            case FMT_R16G16_SSCALED         :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_SSCALED        >>(rtDst,src,rtSrc);
            case FMT_R16G16_UINT            :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_UINT           >>(rtDst,src,rtSrc);
            case FMT_R16G16_SINT            :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_SINT           >>(rtDst,src,rtSrc);

            case FMT_R16G16B16_UNORM        :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_UNORM       >>(rtDst,src,rtSrc);
            case FMT_R16G16B16_SNORM        :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_SNORM       >>(rtDst,src,rtSrc);
            case FMT_R16G16B16_USCALED      :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_USCALED     >>(rtDst,src,rtSrc);
            case FMT_R16G16B16_SSCALED      :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_SSCALED     >>(rtDst,src,rtSrc);
            case FMT_R16G16B16_UINT         :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_UINT        >>(rtDst,src,rtSrc);
            case FMT_R16G16B16_SINT         :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_SINT        >>(rtDst,src,rtSrc);

            case FMT_R16G16B16A16_UNORM     :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_UNORM    >>(rtDst,src,rtSrc);
            case FMT_R16G16B16A16_SNORM     :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_SNORM    >>(rtDst,src,rtSrc);
            case FMT_R16G16B16A16_USCALED   :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_USCALED  >>(rtDst,src,rtSrc);
            case FMT_R16G16B16A16_SSCALED   :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_SSCALED  >>(rtDst,src,rtSrc);
            case FMT_R16G16B16A16_UINT      :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_UINT     >>(rtDst,src,rtSrc);
            case FMT_R16G16B16A16_SINT      :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_SINT     >>(rtDst,src,rtSrc);

            case FMT_R32_UINT               :  return  convert<TFrom,TypeOfFormat<FMT_R32_UINT              >>(rtDst,src,rtSrc);
            case FMT_R32_SINT               :  return  convert<TFrom,TypeOfFormat<FMT_R32_SINT              >>(rtDst,src,rtSrc);

            case FMT_R32G32_UINT            :  return  convert<TFrom,TypeOfFormat<FMT_R32G32_UINT           >>(rtDst,src,rtSrc);
            case FMT_R32G32_SINT            :  return  convert<TFrom,TypeOfFormat<FMT_R32G32_SINT           >>(rtDst,src,rtSrc);

            case FMT_R32G32B32_UINT         :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32_UINT        >>(rtDst,src,rtSrc);
            case FMT_R32G32B32_SINT         :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32_SINT        >>(rtDst,src,rtSrc);

            case FMT_R32G32B32A32_UINT      :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32A32_UINT     >>(rtDst,src,rtSrc);
            case FMT_R32G32B32A32_SINT      :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32A32_SINT     >>(rtDst,src,rtSrc);

            case FMT_R16_FLOAT              :  return  convert<TFrom,TypeOfFormat<FMT_R16_FLOAT             >>(rtDst,src,rtSrc);
            case FMT_R16G16_FLOAT           :  return  convert<TFrom,TypeOfFormat<FMT_R16G16_FLOAT          >>(rtDst,src,rtSrc);
            case FMT_R16G16B16_FLOAT        :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16_FLOAT       >>(rtDst,src,rtSrc);
            case FMT_R16G16B16A16_FLOAT     :  return  convert<TFrom,TypeOfFormat<FMT_R16G16B16A16_FLOAT    >>(rtDst,src,rtSrc);

            case FMT_R32_FLOAT              :  return  convert<TFrom,TypeOfFormat<FMT_R32_FLOAT             >>(rtDst,src,rtSrc);
            case FMT_R32G32_FLOAT           :  return  convert<TFrom,TypeOfFormat<FMT_R32G32_FLOAT          >>(rtDst,src,rtSrc);
            case FMT_R32G32B32_FLOAT        :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32_FLOAT       >>(rtDst,src,rtSrc);
            case FMT_R32G32B32A32_FLOAT     :  return  convert<TFrom,TypeOfFormat<FMT_R32G32B32A32_FLOAT    >>(rtDst,src,rtSrc);

            case FMT_D16_UNORM              :  return  convert<TFrom,TypeOfFormat<FMT_D16_UNORM             >>(rtDst,src,rtSrc);
            case FMT_D32_UNORM              :  return  convert<TFrom,TypeOfFormat<FMT_D32_UNORM             >>(rtDst,src,rtSrc);
            }
            return  *this;
        }
        /// <summary>
        /// 对指定的一行填充颜色
        /// </summary>
        /// <param name="x">起始列索引</param>
        /// <param name="y">行索引</param>
        /// <param name="width">像素数量</param>
        /// <param name="color">颜色值</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<class TFrom>
        inline  auto&   fillLine(uint32 x,uint32 y,uint32 width,const TFrom& color)
        {
            const   RectU32 rect(x,y,x + width,y + 1);
            return  fillRect<TFrom>(rect,color);
        }
        /// <summary>
        /// 一行数据的真实数据大小，不包含对齐填补部分
        /// 与pitch区别 bytesOfRow() <= pitch
        /// pitch有对齐信息
        /// 块压缩格式:一行 = ceil(w/块宽) 个块 × 每块字节
        /// </summary>
        /// <returns>一行数据的真实字节数</returns>
        inline  uint64  bytesOfRow() const
        {
            uint32  w   =   _width;
            if (FEFormatHelper::isBlockFormat(_format))
            {
                const auto  be  =   FEFormatHelper::blockExtent(_format);
                w               =   (w + be.x - 1) / be.x;
            }
            return  uint64(FEFormatHelper::sizeOf(_format)) * w;
        }
        /// <summary>
        /// 数据大小,单位字节;块压缩格式按块行数折算
        /// </summary>
        /// <returns>整幅图像数据的字节数</returns>
        inline  uint64  size() const
        {
            uint32  h   =   _height;
            if (FEFormatHelper::isBlockFormat(_format))
            {
                const auto  be  =   FEFormatHelper::blockExtent(_format);
                h               =   (h + be.y - 1) / be.y;
            }
            return  uint64(pitch()) * h;
        }
        /// <summary>
        /// 水平反转图像
        /// </summary>
        inline  void    flipY()
        {
            uint32  halfH       =   _height >> 1;
            auto    pData       =   _buffer;
            uint8   temp[1<<12] =   {};

            uint32  nBlock      =   _pitch >> 12;
            uint32  nLast       =   _pitch - nBlock * sizeof(temp);
            for (uint32 y = 0; y < halfH; ++y)
            {
                auto    pTop    =   (uint8_t*)(pData + y * _pitch);
                auto    pBottom =   (uint8_t*)(pData + (_height - 1 - y) * _pitch);
                for (uint32 i = 0; i < nBlock; i++)
                {
                    std::memcpy(temp,    pTop,       sizeof(temp));
                    std::memcpy(pTop,    pBottom,    sizeof(temp));
                    std::memcpy(pBottom, temp,       sizeof(temp));
                    pTop        +=  sizeof(temp);
                    pBottom     +=  sizeof(temp);
                }
                if (nLast)
                {
                    std::memcpy(temp,    pTop,       nLast);
                    std::memcpy(pTop,    pBottom,    nLast);
                    std::memcpy(pBottom, temp,       nLast);
                }
            }
        }
        /// <summary>
        /// 垂直反转
        /// </summary>
        inline  void    flipX()
        {
            auto    nByte   =   FEFormatHelper::sizeOf(_format);
            for (uint32 y = 0; y < _height; ++y)
            {
                auto    pRow    =   _buffer + y * _pitch;
                auto    left    =   pRow;
                auto    right   =   pRow + (_width - 1) * nByte;

                while (left < right)
                {
                    for (uint c = 0; c < nByte; ++c)
                    {
                        std::swap(left[c], right[c]);
                    }
                    left    +=  nByte;
                    right   -=  nByte;
                }
            }
        }
    protected:
        /// <summary>
        /// Tag: TypeOfFormat<FMT>标签,携带宿存储类型type与宿格式value(决定宿量化语义)
        /// 不支持的转换对直接返回*this,避免实例化产生编译错误
        /// </summary>
        /// <summary>
        /// 把单个颜色值转换到目标格式后填充矩形区域
        /// </summary>
        /// <param name="rect">目标区域</param>
        /// <param name="src">源颜色值</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<class TFrom,class Tag>
        inline  auto&   convert(const RectU32& rect,const TFrom& src)
        {
            using   TTo                 =   typename Tag::type;
            constexpr FEFormat  toFMT   =   Tag::value;
            if constexpr (!IsTConvertible<ExtractColorValueType<TFrom>,TTo,toFMT,ColorFormatOf<TFrom>::value>::value)
            {
                return  *this;
            }
            else
            {
                const auto  tSrc    =   castTo<TFrom,TTo,toFMT>(src);
                return  fill<TTo>(rect,tSrc);
            }
        }
        /// <summary>
        /// 把连续颜色数组逐像素转换到目标格式后填充矩形区域
        /// </summary>
        /// <param name="rect">目标区域</param>
        /// <param name="src">源颜色数组(必须连续)</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<class TFrom,class Tag>
        inline  auto&   convert(const RectU32& rect,const TFrom* src)
        {
            using   TTo                 =   typename Tag::type;
            constexpr FEFormat  toFMT   =   Tag::value;
            if constexpr (!IsTConvertible<ExtractColorValueType<TFrom>,TTo,toFMT,ColorFormatOf<TFrom>::value>::value)
            {
                return  *this;
            }
            else
            {
            const auto  width   =   rect.width();
            const auto  height  =   rect.height();
            const auto  left    =   rect.left();
            const auto  top     =   rect.top();
            const auto  bottom  =   rect.bottom();
            for (uint32_t r = top; r < bottom; ++r)
            {
                TTo*    pData   =   dataOffset<TTo>(r,0);
                for (uint32_t c = 0; c < width; c++)
                {
                    pData[c]  =   castTo<TFrom,TTo,toFMT>(src[c]);
                }
            }
            return  *this;
            }
        }
        /// <summary>
        /// 把另一图像数据源的指定区域转换到目标格式后复制到矩形区域
        /// </summary>
        /// <param name="rect">目标区域</param>
        /// <param name="src">数据源图像</param>
        /// <param name="rtSrc">数据源区域(宽高必须与目标区域一致)</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<class TFrom,class Tag>
        inline  auto&   convert(const RectU32& rect,const FEImageSource& src,const RectU32& rtSrc)
        {
            using   TTo                 =   typename Tag::type;
            constexpr FEFormat  toFMT   =   Tag::value;
            if constexpr (!IsTConvertible<ExtractColorValueType<TFrom>,TTo,toFMT,ColorFormatOf<TFrom>::value>::value)
            {
                return  *this;
            }
            else
            {
            assert(rect.width() == rtSrc.width());
            assert(rect.height()== rtSrc.height());

            const auto  width   =   rect.width();
            const auto  height  =   rect.height();
            const auto  left    =   rect.left();
            const auto  top     =   rect.top();
            const auto  bottom  =   rect.bottom();

            const auto  srcTop  =   rtSrc.top();
            const auto  srcLeft =   rtSrc.left();

            for (uint32_t r = top; r < bottom; ++r)
            {
                TTo*    pDst    =   dataOffset<TTo>(r,0);
                TFrom*  pSrc    =   src.dataOffset<TFrom>(srcTop + r,srcLeft);
                if constexpr (std::is_same_v<TTo,TFrom>)
                {
                    std::memcpy(pDst,pSrc,sizeof(TTo) * width);
                }
                else
                {
                    for (uint32_t c = 0; c < width; c++)
                    {
                        pDst[c]  =   castTo<TFrom,TTo,toFMT>(pSrc[c]);
                    }
                }
            }
            return  *this;
            }
        }
        /// <summary>
        /// 用单个颜色值逐行填充矩形区域
        /// </summary>
        /// <param name="rect">目标区域</param>
        /// <param name="color">颜色值</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<class TTo>
        inline  auto&   fill(const RectU32& rect,const TTo& color)
        {
            const auto  width   =   rect.width();
            const auto  height  =   rect.height();
            const auto  col     =   rect.left();
            const auto  top     =   rect.top();
            const auto  bottom  =   rect.bottom();
            for (uint32_t r = top; r < bottom; ++r)
            {
                fill<TTo>(r,col,width,color);
            }
            return  *this;
        }
        /// <summary>
        /// 用颜色数组逐行填充矩形区域,每行从数组中连续取 width 个像素
        /// </summary>
        /// <param name="rect">目标区域</param>
        /// <param name="pColor">颜色数组(必须连续)</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<class TTo>
        inline  auto&   fill(const RectU32& rect,const TTo* pColor)
        {
            const auto  width   =   rect.width();
            const auto  height  =   rect.height();
            const auto  col     =   rect.left();
            const auto  top     =   rect.top();
            const auto  bottom  =   rect.bottom();
            for (uint32_t r = top; r < bottom; ++r)
            {
                fill<TTo>(r,col,width,pColor);
                pColor  +=  width;
            }
            return  *this;
        }
        /// <summary>
        /// 用单个颜色值填充指定行的一段像素
        /// </summary>
        /// <param name="r">行索引</param>
        /// <param name="c">起始列索引</param>
        /// <param name="width">像素数</param>
        /// <param name="color">颜色值</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<class TTo>
        inline  auto&   fill(uint32 r,uint32 c,uint32 width,const TTo& color)
        {
            TTo*    pData   =   dataOffset<TTo>(r,c);
            std::fill(pData, pData + width, color);
            return  *this;
        }
        /// <summary>
        /// 用颜色数组复制填充指定行的一段像素
        /// </summary>
        /// <param name="r">行索引</param>
        /// <param name="c">起始列索引</param>
        /// <param name="width">像素数</param>
        /// <param name="pColor">颜色数组(必须连续)</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<class TTo>
        inline  auto&   fill(uint32 r,uint32 c,uint32 width,const TTo* pColor)
        {
            TTo*    pData   =   dataOffset<TTo>(r,c);
            std::memcpy(pData,pColor,sizeof(TTo) * width);
            return  *this;
        }
    };
}
