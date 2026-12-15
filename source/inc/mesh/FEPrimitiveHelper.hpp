#pragma     once

#include    "FEDrawArray.hpp"
#include    "FEDrawElementUint8.hpp"
#include    "FEDrawElementUint16.hpp"
#include    "FEDrawElementUint32.hpp"

namespace   FE
{
    /// <summary>
    /// 图元辅助:按索引数据范围选择合适的索引位宽并生成索引绘制图元
    /// </summary>
    class   FEPrimitiveHelper
    {
    public:
        /// <summary>
        /// 根据索引最大值自动选择 8/16/32 位索引图元
        /// </summary>
        /// <typeparam name="T">索引元素类型</typeparam>
        /// <param name="ctx">上下文对象</param>
        /// <param name="data">索引数据</param>
        /// <returns>生成的索引绘制图元</returns>
        template<class T>
        static  Primitive   createIndex(FEContext& ctx, const std::vector<T>& data)
        {
            auto    nMax    =   maxValue(data);
            /// 取值落在 0-255 区间时用 8 位存储节省内存,渲染上传时再统一展开为 16 位
            if (nMax <= (std::numeric_limits<uint8>::max)())
                return  createIndex8(ctx,data);
            if (nMax <= (std::numeric_limits<uint16>::max)())
                return  createIndex16(ctx,data);
            else
                return  createIndex32(ctx,data);
        }
        /// <summary>
        /// 创建 8 位索引图元
        /// </summary>
        /// <typeparam name="T">索引元素类型</typeparam>
        /// <param name="ctx">上下文对象</param>
        /// <param name="data">索引数据</param>
        /// <returns>生成的 8 位索引绘制图元</returns>
        template<class T>
        static  Primitive   createIndex8(FEContext& ctx,const std::vector<T>& data)
        {
            static_assert(is_any_type<T, uint8,  int8,   int8x2, uint8x3, uint8x4
                                        ,uint16, uint16x2,uint16x3,uint16x4
                                        ,int16,  int16x2, int16x3, int16x4
                                        ,uint32, uint32x2,uint32x3,uint32x4
                                        ,int32,  int32x2, int32x3, int32x4, uint32x4>);
            auto    pri     =   new FEDrawElementUint8(ctx);
            if constexpr(std::is_same_v<T,uint8>)
            {
                pri->index().resize(data.size());
                auto    pData   =   pri->index().data();
                memcpy(pData,data.data(),data.size() * sizeof(uint8));
            }
            else if constexpr(std::is_same_v<T,uint8x2>)
            {
                pri->index().resize(data.size() * 2);
                auto    pData   =   pri->index().data();
                memcpy(pData,data.data(),data.size() * sizeof(uint8x2));
            }
            else if constexpr(std::is_same_v<T,uint8x3>)
            {
                pri->index().resize(data.size() * 3);
                auto    pData   =   pri->index().data();
                memcpy(pData,data.data(),data.size() * sizeof(uint8x3));
            }
            else if constexpr(std::is_same_v<T,uint8x4>)
            {
                pri->index().resize(data.size() * 4);
                auto    pData   =   pri->index().data();
                memcpy(pData,data.data(),data.size() * sizeof(uint8x4));
            }
            else if constexpr(is_any_type<T,int8,uint16,int16,int32,uint32>)
            {
                pri->index().resize(data.size());
                auto    pData   =   pri->index().data();
                for (size_t i = 0; i < data.size(); i++)
                {
                    pData[i]    =   uint8(data[i]);
                }
            }
            else if constexpr(is_any_type<T,int8x2,uint16x2,int16x2,int32x2,uint32x2>)
            {
                pri->index().resize(data.size() * 2);
                auto    pData   =   pri->index().data();
                for (size_t i = 0; i < data.size(); i++)
                {
                    pData[i * 2 + 0]    =   uint8(data[i][0]);
                    pData[i * 2 + 1]    =   uint8(data[i][1]);
                }
            }
            else if constexpr(is_any_type<T,int8x3,uint16x3,int16x3,int32x3,uint32x3>)
            {
                pri->index().resize(data.size() * 3);
                auto    pData   =   pri->index().data();
                for (size_t i = 0; i < data.size(); i++)
                {
                    pData[i * 3 + 0]    =   uint8(data[i][0]);
                    pData[i * 3 + 1]    =   uint8(data[i][1]);
                    pData[i * 3 + 2]    =   uint8(data[i][2]);
                }
            }
            else if constexpr(is_any_type<T,int8x4,uint16x4,int16x4,int32x4,uint32x4>)
            {
                pri->index().resize(data.size() * 4);
                auto    pData   =   pri->index().data();
                for (size_t i = 0; i < data.size(); i++)
                {
                    pData[i * 4 + 0]    =   uint8(data[i][0]);
                    pData[i * 4 + 1]    =   uint8(data[i][1]);
                    pData[i * 4 + 2]    =   uint8(data[i][2]);
                    pData[i * 4 + 3]    =   uint8(data[i][3]);
                }
            }
            return  pri;
        }
        /// <summary>
        /// 创建 16 位索引图元
        /// </summary>
        /// <typeparam name="T">索引元素类型</typeparam>
        /// <param name="ctx">上下文对象</param>
        /// <param name="data">索引数据</param>
        /// <returns>生成的 16 位索引绘制图元</returns>
        template<class T>
        static  Primitive   createIndex16(FEContext& ctx,const std::vector<T>& data)
        {
            static_assert(is_any_type<T, uint8,  int8,   int8x2, uint8x3, uint8x4
                                        ,uint16, uint16x2,uint16x3,uint16x4
                                        ,int16,  int16x2, int16x3, int16x4
                                        ,uint32, uint32x2,uint32x3,uint32x4
                                        ,int32,  int32x2, int32x3, int32x4, uint32x4>);
            auto    pri     =   new FEDrawElementUint16(ctx);
            if constexpr(std::is_same_v<T,uint16>)
            {
                pri->index().resize(data.size());
                auto    pData   =   pri->index().data();
                memcpy(pData,data.data(),data.size() * sizeof(uint16));
            }
            else if constexpr(std::is_same_v<T,uint16x2>)
            {
                pri->index().resize(data.size() * 2);
                auto    pData   =   pri->index().data();
                memcpy(pData,data.data(),data.size() * sizeof(uint16x2));
            }
            else if constexpr(std::is_same_v<T,uint16x3>)
            {
                pri->index().resize(data.size() * 3);
                auto    pData   =   pri->index().data();
                memcpy(pData,data.data(),data.size() * sizeof(uint16x3));
            }
            else if constexpr(std::is_same_v<T,uint16x4>)
            {
                pri->index().resize(data.size() * 4);
                auto    pData   =   pri->index().data();
                memcpy(pData,data.data(),data.size() * sizeof(uint16x4));
            }
            else if constexpr(is_any_type<T,int8,uint8,int16,int32,uint32>)
            {
                pri->index().resize(data.size());
                auto    pData   =   pri->index().data();
                for (size_t i = 0; i < data.size(); i++)
                {
                    pData[i]    =   uint16(data[i]);
                }
            }
            else if constexpr(is_any_type<T,uint8x2,int8x2,int16x2,int32x2,uint32x2>)
            {
                pri->index().resize(data.size() * 2);
                auto    pData   =   pri->index().data();
                for (size_t i = 0; i < data.size(); i++)
                {
                    pData[i * 2 + 0]    =   uint16(data[i][0]);
                    pData[i * 2 + 1]    =   uint16(data[i][1]);
                }
            }
            else if constexpr(is_any_type<T,uint8x3,int8x3,int16x3,int32x3,uint32x3>)
            {
                pri->index().resize(data.size() * 3);
                auto    pData   =   pri->index().data();
                for (size_t i = 0; i < data.size(); i++)
                {
                    pData[i * 3 + 0]    =   uint16(data[i][0]);
                    pData[i * 3 + 1]    =   uint16(data[i][1]);
                    pData[i * 3 + 2]    =   uint16(data[i][2]);
                }
            }
            else if constexpr(is_any_type<T,uint8x4,int8x4,int16x4,int32x4,uint32x4>)
            {
                pri->index().resize(data.size() * 4);
                auto    pData   =   pri->index().data();
                for (size_t i = 0; i < data.size(); i++)
                {
                    pData[i * 4 + 0]    =   uint16(data[i][0]);
                    pData[i * 4 + 1]    =   uint16(data[i][1]);
                    pData[i * 4 + 2]    =   uint16(data[i][2]);
                    pData[i * 4 + 3]    =   uint16(data[i][3]);
                }
            }
            return  pri;
        }
        /// <summary>
        /// 创建 32 位索引图元
        /// </summary>
        /// <typeparam name="T">索引元素类型</typeparam>
        /// <param name="ctx">上下文对象</param>
        /// <param name="data">索引数据</param>
        /// <returns>生成的 32 位索引绘制图元</returns>
        template<class T>
        static  Primitive   createIndex32(FEContext& ctx,const std::vector<T>& data)
        {
            static_assert(is_any_type<T, uint8,  int8,   int8x2, uint8x3, uint8x4
                                        ,uint16, uint16x2,uint16x3,uint16x4
                                        ,int16,  int16x2, int16x3, int16x4
                                        ,uint32, uint32x2,uint32x3,uint32x4
                                        ,int32,  int32x2, int32x3, int32x4, uint32x4>);
            auto    pri     =   new FEDrawElementUint32(ctx);
            if constexpr(std::is_same_v<T,uint32>)
            {
                pri->index().resize(data.size());
                auto    pData   =   pri->index().data();
                memcpy(pData,data.data(),data.size() * sizeof(uint32));
            }
            else if constexpr(std::is_same_v<T,uint32x2>)
            {
                pri->index().resize(data.size() * 2);
                auto    pData   =   pri->index().data();
                memcpy(pData,data.data(),data.size() * sizeof(uint32x2));
            }
            else if constexpr(std::is_same_v<T,uint32x3>)
            {
                pri->index().resize(data.size() * 3);
                auto    pData   =   pri->index().data();
                memcpy(pData,data.data(),data.size() * sizeof(uint32x3));
            }
            else if constexpr(std::is_same_v<T,uint32x4>)
            {
                pri->index().resize(data.size() * 4);
                auto    pData   =   pri->index().data();
                memcpy(pData,data.data(),data.size() * sizeof(uint32x4));
            }
            else if constexpr(is_any_type<T,int8,uint8,uint16,int16,int32>)
            {
                pri->index().resize(data.size());
                auto    pData   =   pri->index().data();
                for (size_t i = 0; i < data.size(); i++)
                {
                    pData[i]    =   uint32(data[i]);
                }
            }
            else if constexpr(is_any_type<T,uint8x2,int8x2,uint16x2,int16x2,int32x2>)
            {
                pri->index().resize(data.size() * 2);
                auto    pData   =   pri->index().data();
                for (size_t i = 0; i < data.size(); i++)
                {
                    pData[i * 2 + 0]    =   uint32(data[i][0]);
                    pData[i * 2 + 1]    =   uint32(data[i][1]);
                }
            }
            else if constexpr(is_any_type<T,uint8x3,int8x3,uint16x3,int16x3,int32x3>)
            {
                pri->index().resize(data.size() * 3);
                auto    pData   =   pri->index().data();
                for (size_t i = 0; i < data.size(); i++)
                {
                    pData[i * 3 + 0]    =   uint32(data[i][0]);
                    pData[i * 3 + 1]    =   uint32(data[i][1]);
                    pData[i * 3 + 2]    =   uint32(data[i][2]);
                }
            }
            else if constexpr(is_any_type<T,uint8x4,int8x4,uint16x4,int16x4,int32x4>)
            {
                pri->index().resize(data.size() * 4);
                auto    pData   =   pri->index().data();
                for (size_t i = 0; i < data.size(); i++)
                {
                    pData[i * 4 + 0]    =   uint32(data[i][0]);
                    pData[i * 4 + 1]    =   uint32(data[i][1]);
                    pData[i * 4 + 2]    =   uint32(data[i][2]);
                    pData[i * 4 + 3]    =   uint32(data[i][3]);
                }
            }
            return  pri;
        }
    public:
        /// <summary>
        /// 计算索引数据中的最大值(向量元素取各分量最大值)
        /// </summary>
        /// <typeparam name="T">索引元素类型</typeparam>
        /// <param name="data">索引数据</param>
        /// <returns>索引最大值,数据为空时返回 0</returns>
        template<class T>
        static  uint        maxValue(const std::vector<T>& data)
        {
            if (data.empty())
                return  0;
            static_assert(is_any_type<T, uint8,  int8,   int8x2, uint8x3, uint8x4
                                        ,uint16, uint16x2,uint16x3,uint16x4
                                        ,int16,  int16x2, int16x3, int16x4
                                        ,uint32, uint32x2,uint32x3,uint32x4
                                        ,int32,  int32x2, int32x3, int32x4, uint32x4>);
            if constexpr(is_any_type<T,uint8,uint16,int16,uint32,int32>)
            {
                return  *std::max_element(data.begin(),data.end());
            }
            else
            {
                uint    nMax    =   0;
                for (auto& var : data)
                {
                    nMax    =   std::max((uint)var.maxValue(),nMax);
                }
                return  nMax;
            }
        }
    };
}

