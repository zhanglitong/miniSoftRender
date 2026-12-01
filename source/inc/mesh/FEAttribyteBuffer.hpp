#pragma     once

#include    "../FEObject.h"
#include    "../FEBuffer.hpp"
#include    "../FEUserObject.hpp"
#include    "../graphic/FEGPUBuffer.h"
#include    "FEPrimitive.hpp"
#include    "FEAttribute.hpp"

namespace   FE
{
    /// <summary>
    /// 属性缓冲区:一个顶点属性对应一份 CPU 侧缓冲数据,
    /// 由属性标识(槽位+格式)与 FEBuffer 组成,负责长度/数量换算与包围盒估算
    /// </summary>
    struct  FEAttribyteBuffer
    {
    public:
        /// <summary>
        /// 构造属性缓冲区
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="buf">底层缓冲区(可为 nullptr)</param>
        /// <param name="id">属性标识</param>
        FEAttribyteBuffer(FEContext& ctx,Buffer buf,FEAttribute id)
            :_ctx(ctx)
        {
            _buffer     =   buf;
            _attrId     =   id;
        }
        /// <summary>
        /// 拷贝构造,共享同一底层缓冲区
        /// </summary>
        /// <param name="other">源属性缓冲区</param>
        FEAttribyteBuffer(const FEAttribyteBuffer& other)
            :_ctx(other._ctx)
        {
            _buffer     =   other._buffer;
            _attrId     =   other._attrId;
        }
        /// <summary>
        /// 赋值运算,共享同一底层缓冲区
        /// </summary>
        /// <param name="other">源属性缓冲区</param>
        /// <returns>自身引用</returns>
        auto&   operator    =   (const FE::FEAttribyteBuffer& other)
        {
            _buffer     =   other._buffer;
            _attrId     =   other._attrId;
            return  *this;
        }
        /// <summary>
        /// 返回字节数量
        /// </summary>
        /// <returns>缓冲区字节数,无缓冲区时为 0</returns>
        inline  uint64  length() const
        {
            assert(_buffer!=nullptr);
            if (_buffer)
                return  _buffer->length();
            else
                return  0;
        }
        /// <summary>
        /// 获取元素数量(字节数 / 元素步长)
        /// </summary>
        /// <returns>元素个数,无缓冲区时为 0</returns>
        inline  uint    count() const
        {
            assert(_buffer!=nullptr);
            if (_buffer)
                return  uint(_buffer->length() / _attrId.stride());
            else
                return  0;
        }
        /// <summary>
        /// 获取只读数据指针
        /// </summary>
        /// <returns>底层数据指针,无缓冲区时为 nullptr</returns>
        const   uint8*  data() const
        {
            assert(_buffer!=nullptr);
            if (_buffer)
                return  _buffer->data();
            else
                return  nullptr;
        }
        /// <summary>
        /// 获取底层缓冲区
        /// </summary>
        /// <returns>底层缓冲区引用</returns>
        const   auto&   buffer() const
        {
            return  _buffer;
        }
        /// <summary>
        /// 用原始内存数据写入缓冲区(必要时创建底层缓冲)
        /// </summary>
        /// <param name="pData">源数据指针</param>
        /// <param name="length">数据字节数</param>
        /// <returns>自身引用</returns>
        inline  auto&   setBuffer(const void* pData,size_t length)
        {
            if (_buffer == nullptr)
                _buffer =   new FEBuffer(_ctx);

            auto&   buffer  =   _buffer->cInfo()._buffer;
            buffer.resize(length);
            memcpy(buffer.data(),pData,length);
            return  *this;
        }
        /// <summary>
        /// 设置缓冲区
        /// </summary>
        /// <param name="buffer">新的底层缓冲区</param>
        /// <returns>自身引用</returns>
        inline  auto&   setBuffer(Buffer buffer)
        {
            if (_buffer == buffer)
                return  *this;
            _buffer =   buffer;
            return  *this;
        }
        /// <summary>
        /// 设置缓冲区(移交内存数据)
        /// </summary>
        /// <param name="buffer">待移交的字节数据</param>
        /// <returns>自身引用</returns>
        inline  auto&   setBuffer(uint8s&& buffer)
        {
            if (_buffer == nullptr)
            {
                _buffer =   new FEBuffer(_ctx);
                _buffer->cInfo()._buffer = std::move(buffer);
            }
            else
            {
                _buffer->cInfo()._buffer = std::move(buffer);
            }
            return  *this;
        }
        /// <summary>
        /// 获取属性标识
        /// </summary>
        /// <returns>属性标识(槽位+格式)</returns>
        FEAttribute     attr() const
        {
            return  _attrId;
        }
        /// <summary>
        /// 设置属性标识
        /// </summary>
        /// <param name="attrId">新的属性标识</param>
        /// <returns>自身引用</returns>
        inline  auto&   setAttr(FEAttribute attrId)
        {
            _attrId =   attrId;
            return  *this;
        }
    public:
        /// <summary>
        /// 统一读取内核:按向量类型 V 与分量数 N 逐元素还原位置分量(缺失分量补 0),
        /// 由转换器完成各格式族的取值语义后并入包围盒
        /// </summary>
        /// <typeparam name="V">顶点分量向量类型</typeparam>
        /// <typeparam name="N">参与计算的分量数</typeparam>
        /// <typeparam name="Conv">分量到 float 的转换器类型</typeparam>
        /// <param name="box">待合并的包围盒</param>
        /// <param name="buff">顶点数据缓冲区</param>
        /// <param name="elements">元素个数</param>
        /// <param name="conv">分量转换函数</param>
        template<typename V,uint N,typename Conv>
        inline  static  void    mergeElements(aabb3f& box,const Buffer& buff,size_t elements,Conv conv)
        {
            auto    pData   =   buff->dataAs<V>();
            for (size_t i = 0; i < elements; i++)
            {
                float3  value(0.0f);
                if constexpr (N == 1)
                {
                    value.x =   conv(pData[i]);
                }
                else
                {
                    value.x =   conv(pData[i].x);
                    value.y =   conv(pData[i].y);
                    if constexpr (N > 2)
                        value.z =   conv(pData[i].z);
                }
                box.merge(value);
            }
        }
        /// <summary>
        /// 会更新包围盒信息并返回
        /// </summary>
        /// <returns>由位置属性计算出的包围盒</returns>
        inline  aabb3f  calcAabb() const
        {
            aabb3f  box;
            do
            {
                if (_buffer == nullptr)
                    break;
                auto    attr    =   _attrId;
                auto    buff    =   _buffer;

                if (buff == nullptr)
                    break;
                auto    stride      =   attr.stride();
                auto    length      =   buff->length();
                auto    elements    =   length / stride;

                /// 分量转换器:各格式族共用的取值语义
                auto    asFloat     =   [](auto v) { return  float(v); };
                auto    asUnorm     =   [](auto v) { return  float(v) / 65535.0f; };
                auto    asSnorm     =   [](auto v) { float r = float(v) / 32767.0f; return  r < -1.0f ? -1.0f : r; };

                switch(attr.format())
                {
                /// FLOAT 族:直读 half/float
                case FMT_R16_FLOAT              :   mergeElements<half,  1>(box,buff,elements,asFloat);  break;
                case FMT_R16G16_FLOAT           :   mergeElements<half2, 2>(box,buff,elements,asFloat);  break;
                case FMT_R16G16B16_FLOAT        :   mergeElements<half3, 3>(box,buff,elements,asFloat);  break;
                case FMT_R16G16B16A16_FLOAT     :   mergeElements<half4, 3>(box,buff,elements,asFloat);  break;
                case FMT_R32_FLOAT              :   mergeElements<float, 1>(box,buff,elements,asFloat);  break;
                case FMT_R32G32_FLOAT           :   mergeElements<float2,2>(box,buff,elements,asFloat);  break;
                case FMT_R32G32B32_FLOAT        :   mergeElements<float3,3>(box,buff,elements,asFloat);  break;
                case FMT_R32G32B32A32_FLOAT     :   mergeElements<float4,3>(box,buff,elements,asFloat);  break;
                /// 16bit UNORM:[0,65535] -> [0,1]
                case FMT_R16G16B16_UNORM        :   mergeElements<ushort3,3>(box,buff,elements,asUnorm); break;
                case FMT_R16G16B16A16_UNORM     :   mergeElements<ushort4,3>(box,buff,elements,asUnorm); break;
                /// 16bit SNORM:[-32767,32767] -> [-1,1]
                case FMT_R16G16B16_SNORM        :   mergeElements<short3,3>(box,buff,elements,asSnorm);  break;
                case FMT_R16G16B16A16_SNORM     :   mergeElements<short4,3>(box,buff,elements,asSnorm);  break;
                /// 16bit 无符号整数族(USCALED/UINT):原值
                case FMT_R16G16B16_USCALED      :
                case FMT_R16G16B16_UINT         :   mergeElements<ushort3,3>(box,buff,elements,asFloat); break;
                case FMT_R16G16B16A16_USCALED   :
                case FMT_R16G16B16A16_UINT      :   mergeElements<ushort4,3>(box,buff,elements,asFloat); break;
                /// 16bit 有符号整数族(SSCALED/SINT):原值
                case FMT_R16G16B16_SSCALED      :
                case FMT_R16G16B16_SINT         :   mergeElements<short3,3>(box,buff,elements,asFloat); break;
                case FMT_R16G16B16A16_SSCALED   :
                case FMT_R16G16B16A16_SINT      :   mergeElements<short4,3>(box,buff,elements,asFloat); break;
                /// 8 字节打包顶点:word0 = x(int16)|y(int16)<<16,word1 = z(int16)|rgb565<<16,
                /// 位置分量按有符号 16 位整数解包(与 point565 管线一致)
                case FMT_R32G32_UINT            :
                    {
                        const   uint32* pData   =   (const uint32*)buff->data();
                        for (size_t i = 0; i < elements; ++i)
                        {
                            const   uint32  w0  =   pData[i * 2 + 0];
                            const   uint32  w1  =   pData[i * 2 + 1];
                            box.merge(float3(float(int16(w0 & 0xFFFFu)),
                                             float(int16(w0 >> 16)),
                                             float(int16(w1 & 0xFFFFu))));
                        }
                    }
                    break;
                }
                return  box;
            } while (false);
            return  {};
        }
    protected:
        /// <summary>
        /// 上下文对象
        /// </summary>
        FEContext&      _ctx;
        /// <summary>
        /// 底层缓冲区
        /// </summary>
        Buffer          _buffer;
        /// <summary>
        /// 属性标识(槽位+格式)
        /// </summary>
        FEAttribute     _attrId;
    };
}
