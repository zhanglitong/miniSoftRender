#pragma     once

#include    <cstdint>
#include    <cstdio>
#include    <cstdlib>
#include    <cstring>
#include    <string>
#include    <type_traits>
#include    <unordered_map>
#include    <vector>
#include    <algorithm>

#include    "../../../FEXML.hpp"
#include    "../../../FEObject.h"
#include    "../../../FEUuid.h"
#include    "../../../FEMath.hpp"
#include    "../../../FEColor.hpp"
#include    "../../../FEFormatHelper.hpp"
#include    "../../../graphic/FEGraphicEnumsHelper.hpp"
#include    "../../../geometry/curve/FECurve.hpp"
#include    "../../../mesh/FEAttribute.hpp"
#include    "../../../mesh/FEPrimitive.hpp"

namespace   FE
{
    /// <summary>
    /// 属性明文 XML(.axml)的文本工具:数值/向量/矩阵的编解码、元素属性读取、
    /// 顶点缓冲的文本编码以及对象 id 登记表。
    /// 说明:只服务于属性表的明文读写;场景 .mxml 走 FEXMLWriter/FEXMLReader。
    /// </summary>
    class   FEAXMLText
    {
    public:
        /// <summary>
        /// 对象 id 到对象指针的登记表,读写两阶段共用(第一阶段创建对象,第二阶段回填引用)
        /// </summary>
        using   ObjectMap   =   std::unordered_map<FEUuid,Object>;

        /// <summary>
        /// 顶点缓冲的文本编码方式
        /// </summary>
        enum    class   BufferEnc
        {
            /// <summary>
            /// 32 位浮点分量
            /// </summary>
            F32,
            /// <summary>
            /// 16 位浮点分量(以 float 文本往返)
            /// </summary>
            F16,
            /// <summary>
            /// 8 位无符号分量
            /// </summary>
            U8,
            /// <summary>
            /// 16 位无符号分量
            /// </summary>
            U16,
            /// <summary>
            /// 32 位无符号分量
            /// </summary>
            U32,
            /// <summary>
            /// 无法按分量解释的格式:按字节十六进制输出
            /// </summary>
            Hex,
        };

        /// <summary>
        /// 一个顶点格式在文本层的布局描述
        /// </summary>
        struct  BufferLayout
        {
            /// <summary>
            /// 分量编码方式
            /// </summary>
            BufferEnc   _enc    =   BufferEnc::Hex;
            /// <summary>
            /// 每个顶点元素的分量个数
            /// </summary>
            uint        _comps  =   1;
            /// <summary>
            /// 每个顶点元素的字节数,Hex 编码时为 0(逐字节输出)
            /// </summary>
            uint        _stride =   0;
        };
    public:
        /// <summary>
        /// 文本编码缓冲区最大长度保护(单个属性缓冲,避免异常数据写出超大文本)
        /// </summary>
        static  constexpr   uint64  kMaxTextBuffer  =   512ull << 20;
    public:
        /// <summary>
        /// 数值转文本(double,17 位有效数字保证可精确回读)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的数值</param>
        static  void    number(std::string& out,double val)
        {
            char    buf[48] =   {0};
            sprintf_s(buf,sizeof(buf),"%.17g",val);
            out +=  buf;
        }
        /// <summary>
        /// 数值转文本(float,9 位有效数字保证可精确回读)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的数值</param>
        static  void    number(std::string& out,float val)
        {
            char    buf[40] =   {0};
            sprintf_s(buf,sizeof(buf),"%.9g",val);
            out +=  buf;
        }
        /// <summary>
        /// 整数转文本(有符号/无符号自动区分)
        /// </summary>
        /// <typeparam name="T">整数类型</typeparam>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的整数</param>
        template<class T,std::enable_if_t<std::is_integral<T>::value && !std::is_same<T,bool>::value,int> = 0>
        static  void    number(std::string& out,T val)
        {
            char    buf[32] =   {0};
            if constexpr(std::is_signed<T>::value)
                sprintf_s(buf,sizeof(buf),"%lld",static_cast<long long>(val));
            else
                sprintf_s(buf,sizeof(buf),"%llu",static_cast<unsigned long long>(val));
            out +=  buf;
        }
        /// <summary>
        /// 布尔转文本(1/0)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的布尔值</param>
        static  void    number(std::string& out,bool val)
        {
            out +=  val ? "1" : "0";
        }
    public:
        /// <summary>
        /// 单个值转文本(标量/向量/矩阵/颜色/枚举/数组)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的值</param>
        static  void    value(std::string& out,float val)
        {
            number(out,val);
        }
        /// <summary>
        /// 单个值转文本(double)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的值</param>
        static  void    value(std::string& out,double val)
        {
            number(out,val);
        }
        /// <summary>
        /// 单个值转文本(bool)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的值</param>
        static  void    value(std::string& out,bool val)
        {
            number(out,val);
        }
        /// <summary>
        /// 单个值转文本(整数)
        /// </summary>
        /// <typeparam name="T">整数类型</typeparam>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的值</param>
        template<class T,std::enable_if_t<std::is_integral<T>::value && !std::is_same<T,bool>::value,int> = 0>
        static  void    value(std::string& out,T val)
        {
            number(out,val);
        }
        /// <summary>
        /// 二维浮点向量转文本
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的向量</param>
        static  void    value(std::string& out,const float2& val)
        {
            number(out,val.x);  out += ' ';
            number(out,val.y);
        }
        /// <summary>
        /// 三维浮点向量转文本
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的向量</param>
        static  void    value(std::string& out,const float3& val)
        {
            number(out,val.x);  out += ' ';
            number(out,val.y);  out += ' ';
            number(out,val.z);
        }
        /// <summary>
        /// 四维浮点向量转文本
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的向量</param>
        static  void    value(std::string& out,const float4& val)
        {
            number(out,val.x);  out += ' ';
            number(out,val.y);  out += ' ';
            number(out,val.z);  out += ' ';
            number(out,val.w);
        }
        /// <summary>
        /// 二维实数向量转文本
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的向量</param>
        static  void    value(std::string& out,const real2& val)
        {
            number(out,val.x);  out += ' ';
            number(out,val.y);
        }
        /// <summary>
        /// 三维实数向量转文本
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的向量</param>
        static  void    value(std::string& out,const real3& val)
        {
            number(out,val.x);  out += ' ';
            number(out,val.y);  out += ' ';
            number(out,val.z);
        }
        /// <summary>
        /// 四维实数向量转文本
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的向量</param>
        static  void    value(std::string& out,const real4& val)
        {
            number(out,val.x);  out += ' ';
            number(out,val.y);  out += ' ';
            number(out,val.z);  out += ' ';
            number(out,val.w);
        }
        /// <summary>
        /// 三维无符号整数向量转文本
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的向量</param>
        static  void    value(std::string& out,const uint3& val)
        {
            number(out,val.x);  out += ' ';
            number(out,val.y);  out += ' ';
            number(out,val.z);
        }
        /// <summary>
        /// RGBA8 颜色转文本(r g b a)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的颜色</param>
        static  void    value(std::string& out,const Rgba8& val)
        {
            const   auto&   c   =   val.value();
            number(out,c.r);    out += ' ';
            number(out,c.g);    out += ' ';
            number(out,c.b);    out += ' ';
            number(out,c.a);
        }
        /// <summary>
        /// 四元数转文本(x y z w)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的四元数</param>
        static  void    value(std::string& out,const quatr& val)
        {
            number(out,val.x);  out += ' ';
            number(out,val.y);  out += ' ';
            number(out,val.z);  out += ' ';
            number(out,val.w);
        }
        /// <summary>
        /// 单精度四元数转文本(x y z w)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的四元数</param>
        static  void    value(std::string& out,const quatf& val)
        {
            number(out,val.x);  out += ' ';
            number(out,val.y);  out += ' ';
            number(out,val.z);  out += ' ';
            number(out,val.w);
        }
        /// <summary>
        /// 4x4 实数矩阵转文本(16 个分量,按列优先)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的矩阵</param>
        static  void    value(std::string& out,const mat4r& val)
        {
            for (int c = 0; c < 4; ++c)
            {
                for (int r = 0; r < 4; ++r)
                {
                    if (c != 0 || r != 0)
                        out += ' ';
                    number(out,val[c][r]);
                }
            }
        }
        /// <summary>
        /// 曲线类型枚举转文本(数值)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的枚举</param>
        static  void    value(std::string& out,FECurveType val)
        {
            number(out,uint(val));
        }
        /// <summary>
        /// Catmull-Rom 参数化类型枚举转文本(数值)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的枚举</param>
        static  void    value(std::string& out,FECatmullRomType val)
        {
            number(out,uint(val));
        }
        /// <summary>
        /// 浮点数组转文本(空格分隔)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的数组</param>
        static  void    value(std::string& out,const floats& val)
        {
            for (size_t i = 0; i < val.size(); ++i)
            {
                if (i)  out += ' ';
                number(out,val[i]);
            }
        }
        /// <summary>
        /// 无符号整数数组转文本(空格分隔)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的数组</param>
        static  void    value(std::string& out,const uints& val)
        {
            for (size_t i = 0; i < val.size(); ++i)
            {
                if (i)  out += ' ';
                number(out,val[i]);
            }
        }
        /// <summary>
        /// 二维点数组转文本(空格分隔)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的数组</param>
        static  void    value(std::string& out,const float2s& val)
        {
            for (size_t i = 0; i < val.size(); ++i)
            {
                if (i)  out += ' ';
                value(out,val[i]);
            }
        }
        /// <summary>
        /// 三维点数组转文本(空格分隔)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的数组</param>
        static  void    value(std::string& out,const float3s& val)
        {
            for (size_t i = 0; i < val.size(); ++i)
            {
                if (i)  out += ' ';
                value(out,val[i]);
            }
        }
        /// <summary>
        /// 截面数组转文本(每个截面以 ';' 分隔,内部点以空格分隔)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="val">待写入的截面数组</param>
        static  void    value(std::string& out,const std::vector<float3s>& val)
        {
            for (size_t i = 0; i < val.size(); ++i)
            {
                if (i)  out += ';';
                value(out,val[i]);
            }
        }
    public:
        /// <summary>
        /// 跳过空白字符
        /// </summary>
        /// <param name="pos">当前解析位置</param>
        /// <returns>下一个非空白字符位置</returns>
        static  const   char*   skipSpace(const char* pos)
        {
            while (pos != nullptr && *pos != '\0' && isspace(static_cast<unsigned char>(*pos)))
                ++ pos;
            return  pos;
        }
        /// <summary>
        /// 读取一个 double
        /// </summary>
        /// <param name="pos">解析位置,成功时前进到数值之后</param>
        /// <param name="val">输出数值</param>
        /// <returns>true 表示读到了数值</returns>
        static  bool    readDouble(const char*& pos,double& val)
        {
            pos =   skipSpace(pos);
            if (pos == nullptr || *pos == '\0')
                return  false;
            char*       end =   nullptr;
            const   double  v   =   strtod(pos,&end);
            if (end == pos)
                return  false;
            pos =   end;
            val =   v;
            return  true;
        }
        /// <summary>
        /// 读取一个无符号整数
        /// </summary>
        /// <param name="pos">解析位置,成功时前进到数值之后</param>
        /// <param name="val">输出数值</param>
        /// <returns>true 表示读到了数值</returns>
        static  bool    readUint64(const char*& pos,uint64& val)
        {
            pos =   skipSpace(pos);
            if (pos == nullptr || *pos == '\0')
                return  false;
            char*       end =   nullptr;
            const   auto    v   =   strtoull(pos,&end,10);
            if (end == pos)
                return  false;
            pos =   end;
            val =   v;
            return  true;
        }
        /// <summary>
        /// 读取一个有符号整数
        /// </summary>
        /// <param name="pos">解析位置,成功时前进到数值之后</param>
        /// <param name="val">输出数值</param>
        /// <returns>true 表示读到了数值</returns>
        static  bool    readInt64(const char*& pos,int64& val)
        {
            pos =   skipSpace(pos);
            if (pos == nullptr || *pos == '\0')
                return  false;
            char*       end =   nullptr;
            const   auto    v   =   strtoll(pos,&end,10);
            if (end == pos)
                return  false;
            pos =   end;
            val =   v;
            return  true;
        }
        /// <summary>
        /// 文本解析为单个值(float)
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,float& val)
        {
            double  v   =   0.0;
            if (!readDouble(text,v))
                return  false;
            val =   float(v);
            return  true;
        }
        /// <summary>
        /// 文本解析为单个值(double)
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,double& val)
        {
            return  readDouble(text,val);
        }
        /// <summary>
        /// 文本解析为单个值(bool)
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,bool& val)
        {
            const   char*   pos =   text;
            int64           v   =   0;
            if (!readInt64(pos,v))
                return  false;
            val =   v != 0;
            return  true;
        }
        /// <summary>
        /// 文本解析为整数
        /// </summary>
        /// <typeparam name="T">整数类型</typeparam>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        template<class T,std::enable_if_t<std::is_integral<T>::value && !std::is_same<T,bool>::value,int> = 0>
        static  bool    value(const char* text,T& val)
        {
            const   char*   pos =   text;
            if constexpr(std::is_signed<T>::value)
            {
                int64   v   =   0;
                if (!readInt64(pos,v))
                    return  false;
                val =   static_cast<T>(v);
            }
            else
            {
                uint64  v   =   0;
                if (!readUint64(pos,v))
                    return  false;
                val =   static_cast<T>(v);
            }
            return  true;
        }
        /// <summary>
        /// 文本解析为二维浮点向量
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,float2& val)
        {
            double  x   =   0.0;
            double  y   =   0.0;
            if (!readDouble(text,x) || !readDouble(text,y))
                return  false;
            val =   float2(float(x),float(y));
            return  true;
        }
        /// <summary>
        /// 文本解析为三维浮点向量
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,float3& val)
        {
            double  v[3]    =   {0,0,0};
            for (int i = 0; i < 3; ++i)
            {
                if (!readDouble(text,v[i]))
                    return  false;
            }
            val =   float3(float(v[0]),float(v[1]),float(v[2]));
            return  true;
        }
        /// <summary>
        /// 文本解析为四维浮点向量
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,float4& val)
        {
            double  v[4]    =   {0,0,0,0};
            for (int i = 0; i < 4; ++i)
            {
                if (!readDouble(text,v[i]))
                    return  false;
            }
            val =   float4(float(v[0]),float(v[1]),float(v[2]),float(v[3]));
            return  true;
        }
        /// <summary>
        /// 文本解析为二维实数向量
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,real2& val)
        {
            double  x   =   0.0;
            double  y   =   0.0;
            if (!readDouble(text,x) || !readDouble(text,y))
                return  false;
            val =   real2(real(x),real(y));
            return  true;
        }
        /// <summary>
        /// 文本解析为三维实数向量
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,real3& val)
        {
            real    v[3]    =   {0,0,0};
            for (int i = 0; i < 3; ++i)
            {
                if (!readDouble(text,v[i]))
                    return  false;
            }
            val =   real3(v[0],v[1],v[2]);
            return  true;
        }
        /// <summary>
        /// 文本解析为四维实数向量
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,real4& val)
        {
            real    v[4]    =   {0,0,0,0};
            for (int i = 0; i < 4; ++i)
            {
                if (!readDouble(text,v[i]))
                    return  false;
            }
            val =   real4(v[0],v[1],v[2],v[3]);
            return  true;
        }
        /// <summary>
        /// 文本解析为三维无符号整数向量
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,uint3& val)
        {
            uint64  v[3]    =   {0,0,0};
            for (int i = 0; i < 3; ++i)
            {
                if (!readUint64(text,v[i]))
                    return  false;
            }
            val =   uint3(uint32(v[0]),uint32(v[1]),uint32(v[2]));
            return  true;
        }
        /// <summary>
        /// 文本解析为 RGBA8 颜色
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,Rgba8& val)
        {
            uint64  v[4]    =   {0,0,0,255};
            for (int i = 0; i < 4; ++i)
            {
                if (!readUint64(text,v[i]))
                    return  false;
            }
            val =   Rgba8(uint8(v[0]),uint8(v[1]),uint8(v[2]),uint8(v[3]));
            return  true;
        }
        /// <summary>
        /// 文本解析为四元数(x y z w)
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,quatr& val)
        {
            real    v[4]    =   {0,0,0,1};
            for (int i = 0; i < 4; ++i)
            {
                if (!readDouble(text,v[i]))
                    return  false;
            }
            val =   quatr(v[3],v[0],v[1],v[2]);
            return  true;
        }
        /// <summary>
        /// 文本解析为 4x4 实数矩阵(列优先)
        /// </summary>        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,mat4r& val)
        {
            for (int c = 0; c < 4; ++c)
            {
                for (int r = 0; r < 4; ++r)
                {
                    real    v   =   0.0;
                    if (!readDouble(text,v))
                        return  false;
                    val[c][r]   =   v;
                }
            }
            return  true;
        }
        /// <summary>
        /// 文本解析为曲线类型枚举
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,FECurveType& val)
        {
            const   char*   pos =   text;
            uint64          v   =   0;
            if (!readUint64(pos,v) || v > 3)
                return  false;
            val =   FECurveType(uint(v));
            return  true;
        }
        /// <summary>
        /// 文本解析为 Catmull-Rom 参数化类型枚举
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,FECatmullRomType& val)
        {
            const   char*   pos =   text;
            uint64          v   =   0;
            if (!readUint64(pos,v) || v > 2)
                return  false;
            val =   FECatmullRomType(uint(v));
            return  true;
        }
        /// <summary>
        /// 文本解析为浮点数组
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,floats& val)
        {
            double  v   =   0.0;
            while (readDouble(text,v))
                val.push_back(float(v));
            return  true;
        }
        /// <summary>
        /// 文本解析为无符号整数数组
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,uints& val)
        {
            uint64  v   =   0;
            while (readUint64(text,v))
                val.push_back(uint32(v));
            return  true;
        }
        /// <summary>
        /// 文本解析为二维点数组
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,float2s& val)
        {
            for (;;)
            {
                float2  p;
                if (!value(text,p))
                    break;
                val.push_back(p);
            }
            return  true;
        }
        /// <summary>
        /// 文本解析为三维点数组
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,float3s& val)
        {
            for (;;)
            {
                float3  p;
                if (!value(text,p))
                    break;
                val.push_back(p);
            }
            return  true;
        }
        /// <summary>
        /// 文本解析为截面数组(';' 分隔)
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="val">输出值</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    value(const char* text,std::vector<float3s>& val)
        {
            std::string     section(text != nullptr ? text : "");
            size_t          start   =   0;
            while (start <= section.size())
            {
                size_t  end =   section.find(';',start);
                if (end == std::string::npos)
                    end =   section.size();
                std::string     item    =   section.substr(start,end - start);
                float3s         points;
                const   char*   pos     =   item.c_str();
                value(pos,points);
                val.push_back(points);
                if (end == section.size())
                    break;
                start   =   end + 1;
            }
            return  true;
        }
    public:
        /// <summary>
        /// 顶点格式对应的文本布局
        /// </summary>
        /// <param name="fmt">顶点格式</param>
        /// <returns>布局描述(未知格式使用 Hex)</returns>
        static  BufferLayout    bufferLayout(FEFormat fmt)
        {
            switch(fmt)
            {
            case FMT_R32_FLOAT              :   return  {BufferEnc::F32,1,4};
            case FMT_R32G32_FLOAT           :   return  {BufferEnc::F32,2,8};
            case FMT_R32G32B32_FLOAT        :   return  {BufferEnc::F32,3,12};
            case FMT_R32G32B32A32_FLOAT     :   return  {BufferEnc::F32,4,16};
            case FMT_R16_FLOAT              :   return  {BufferEnc::F16,1,2};
            case FMT_R16G16_FLOAT           :   return  {BufferEnc::F16,2,4};
            case FMT_R16G16B16_FLOAT        :   return  {BufferEnc::F16,3,6};
            case FMT_R16G16B16A16_FLOAT     :   return  {BufferEnc::F16,4,8};
            case FMT_R8_UNORM               :   return  {BufferEnc::U8, 1,1};
            case FMT_R8G8_UNORM             :   return  {BufferEnc::U8, 2,2};
            case FMT_R8G8B8_UNORM           :   return  {BufferEnc::U8, 3,3};
            case FMT_R8G8B8A8_UNORM         :   return  {BufferEnc::U8, 4,4};
            case FMT_R8G8B8A8_SNORM         :   return  {BufferEnc::U8, 4,4};
            case FMT_R16G16B16_UNORM        :   return  {BufferEnc::U16,3,6};
            case FMT_R16G16B16A16_UNORM     :   return  {BufferEnc::U16,4,8};
            case FMT_R16G16B16_UINT         :   return  {BufferEnc::U16,3,6};
            case FMT_R16G16B16A16_UINT      :   return  {BufferEnc::U16,4,8};
            default                         :   break;
            }
            return  {BufferEnc::Hex,1,0};
        }
        /// <summary>
        /// 编码方式转名称
        /// </summary>
        /// <param name="enc">编码方式</param>
        /// <returns>名称字符串</returns>
        static  const   char*   encName(BufferEnc enc)
        {
            switch(enc)
            {
            case BufferEnc::F32 :   return  "f32";
            case BufferEnc::F16 :   return  "f16";
            case BufferEnc::U8  :   return  "u8";
            case BufferEnc::U16 :   return  "u16";
            case BufferEnc::U32 :   return  "u32";
            case BufferEnc::Hex :   return  "hex";
            }
            return  "hex";
        }
        /// <summary>
        /// 名称转编码方式
        /// </summary>
        /// <param name="name">名称字符串</param>
        /// <returns>编码方式,未知名称返回 Hex</returns>
        static  BufferEnc       encFromName(const char* name)
        {
            if (name == nullptr)
                return  BufferEnc::Hex;
            if (_stricmp(name,"f32") == 0)  return  BufferEnc::F32;
            if (_stricmp(name,"f16") == 0)  return  BufferEnc::F16;
            if (_stricmp(name,"u8" ) == 0)  return  BufferEnc::U8;
            if (_stricmp(name,"u16") == 0)  return  BufferEnc::U16;
            if (_stricmp(name,"u32") == 0)  return  BufferEnc::U32;
            return  BufferEnc::Hex;
        }
    public:
        /// <summary>
        /// 半精度浮点转单精度
        /// </summary>
        /// <param name="h">半精度位模式</param>
        /// <returns>单精度浮点值</returns>
        static  float   halfToFloat(uint16 h)
        {
            const   uint32  sign    =   uint32(h & 0x8000u) << 16;
            const   uint32  expo    =   (h >> 10) & 0x1Fu;
            const   uint32  mant    =   h & 0x3FFu;
            uint32          bits    =   0;
            if (expo == 0)
            {
                if (mant == 0)
                {
                    bits    =   sign;
                }
                else
                {
                    /// 非规格化数:归一化尾数
                    uint32  e   =   127 - 15 + 1;
                    uint32  m   =   mant;
                    while ((m & 0x400u) == 0)
                    {
                        m   <<= 1;
                        --  e;
                    }
                    m       &=  0x3FFu;
                    bits    =   sign | (e << 23) | (m << 13);
                }
            }
            else if (expo == 0x1Fu)
            {
                bits    =   sign | 0x7F800000u | (mant << 13);
            }
            else
            {
                bits    =   sign | ((expo + 112) << 23) | (mant << 13);
            }
            float   result  =   0.0f;
            memcpy(&result,&bits,sizeof(result));
            return  result;
        }
        /// <summary>
        /// 单精度浮点转半精度
        /// </summary>
        /// <param name="f">单精度浮点值</param>
        /// <returns>半精度位模式</returns>
        static  uint16  floatToHalf(float f)
        {
            uint32  bits    =   0;
            memcpy(&bits,&f,sizeof(bits));
            const   uint32  sign    =   (bits >> 16) & 0x8000u;
            int32           expo    =   int32((bits >> 23) & 0xFFu) - 127 + 15;
            uint32          mant    =   bits & 0x7FFFFFu;
            if (expo <= 0)
                return  uint16(sign);
            if (expo >= 0x1F)
                return  uint16(sign | 0x7C00u | (mant ? 0x200u : 0u));
            return  uint16(sign | (uint32(expo) << 10) | (mant >> 13));
        }
    public:
        /// <summary>
        /// 把顶点缓冲写成文本
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="fmt">顶点格式</param>
        /// <param name="data">数据指针</param>
        /// <param name="length">字节数</param>
        /// <returns>true 表示写出成功</returns>
        static  bool    writeBufferText(std::string& out,FEFormat fmt,const uint8* data,uint64 length)
        {
            if (data == nullptr || length == 0)
                return  true;
            if (length > kMaxTextBuffer)
                return  false;
            const   BufferLayout    layout  =   bufferLayout(fmt);
            if (layout._enc == BufferEnc::Hex || layout._stride == 0)
            {
                static  const   char*   hexDigits   =   "0123456789abcdef";
                for (uint64 i = 0; i < length; ++i)
                {
                    if (i && (i % 32) == 0)
                        out += '\n';
                    out += hexDigits[(data[i] >> 4) & 0xF];
                    out += hexDigits[data[i] & 0xF];
                }
                return  true;
            }

            const   uint64  count   =   length / layout._stride;
            for (uint64 i = 0; i < count; ++i)
            {
                const   uint8*  elem    =   data + i * layout._stride;
                if (i)
                    out += ' ';
                for (uint c = 0; c < layout._comps; ++c)
                {
                    if (c)
                        out += ' ';
                    switch(layout._enc)
                    {
                    case BufferEnc::F32 :
                        {
                            float   v   =   0.0f;
                            memcpy(&v,elem + size_t(c) * 4,4);
                            number(out,v);
                        }
                        break;
                    case BufferEnc::F16 :
                        {
                            uint16  h   =   0;
                            memcpy(&h,elem + size_t(c) * 2,2);
                            number(out,halfToFloat(h));
                        }
                        break;
                    case BufferEnc::U8 :
                        number(out,uint32(elem[c]));
                        break;
                    case BufferEnc::U16 :
                        {
                            uint16  v   =   0;
                            memcpy(&v,elem + size_t(c) * 2,2);
                            number(out,uint32(v));
                        }
                        break;
                    case BufferEnc::U32 :
                        {
                            uint32  v   =   0;
                            memcpy(&v,elem + size_t(c) * 4,4);
                            number(out,v);
                        }
                        break;
                    default:
                        break;
                    }
                }
            }
            return  true;
        }
        /// <summary>
        /// 文本解析为顶点缓冲字节
        /// </summary>
        /// <param name="text">文本</param>
        /// <param name="fmt">顶点格式</param>
        /// <param name="out">输出字节数组</param>
        /// <returns>true 表示解析成功</returns>
        static  bool    readBufferText(const char* text,FEFormat fmt,uint8s& out)
        {
            out.clear();
            if (text == nullptr)
                return  true;
            const   BufferLayout    layout  =   bufferLayout(fmt);
            if (layout._enc == BufferEnc::Hex || layout._stride == 0)
            {
                uint8   hi      =   0;
                bool    hasHi   =   false;
                for (const char* pos = text; *pos != '\0'; ++pos)
                {
                    const   int     v   =   hexDigit(*pos);
                    if (v < 0)
                        continue;
                    if (!hasHi)
                    {
                        hi      =   uint8(v);
                        hasHi   =   true;
                    }
                    else
                    {
                        out.push_back(uint8((hi << 4) | uint8(v)));
                        hasHi   =   false;
                    }
                }
                return  true;
            }

            for (;;)
            {
                uint8   elem[16]    =   {0};
                for (uint c = 0; c < layout._comps; ++c)
                {
                    switch(layout._enc)
                    {
                    case BufferEnc::F32 :
                        {
                            double  v   =   0.0;
                            if (!readDouble(text,v))
                                return  true;
                            float   f   =   float(v);
                            memcpy(elem + size_t(c) * 4,&f,4);
                        }
                        break;
                    case BufferEnc::F16 :
                        {
                            double  v   =   0.0;
                            if (!readDouble(text,v))
                                return  true;
                            const   uint16  h   =   floatToHalf(float(v));
                            memcpy(elem + size_t(c) * 2,&h,2);
                        }
                        break;
                    case BufferEnc::U8 :
                        {
                            uint64  v   =   0;
                            if (!readUint64(text,v))
                                return  true;
                            elem[c] =   uint8(v);
                        }
                        break;
                    case BufferEnc::U16 :
                        {
                            uint64  v   =   0;
                            if (!readUint64(text,v))
                                return  true;
                            const   uint16  h   =   uint16(v);
                            memcpy(elem + size_t(c) * 2,&h,2);
                        }
                        break;
                    case BufferEnc::U32 :
                        {
                            uint64  v   =   0;
                            if (!readUint64(text,v))
                                return  true;
                            const   uint32  h   =   uint32(v);
                            memcpy(elem + size_t(c) * 4,&h,4);
                        }
                        break;
                    default:
                        break;
                    }
                }
                out.insert(out.end(),elem,elem + layout._stride);
            }
        }
        /// <summary>
        /// 十六进制字符转数值
        /// </summary>
        /// <param name="c">字符</param>
        /// <returns>0~15,非十六进制字符返回 -1</returns>
        static  int     hexDigit(char c)
        {
            if (c >= '0' && c <= '9')   return  c - '0';
            if (c >= 'a' && c <= 'f')   return  c - 'a' + 10;
            if (c >= 'A' && c <= 'F')   return  c - 'A' + 10;
            return  -1;
        }
    public:
        /// <summary>
        /// 转义 XML 属性值中的特殊字符
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="text">原始文本</param>
        static  void    escape(std::string& out,const char* text)
        {
            if (text == nullptr)
                return;
            for (const char* pos = text; *pos != '\0'; ++pos)
            {
                switch(*pos)
                {
                case '&'    :   out +=  "&amp;" ;   break;
                case '<'    :   out +=  "&lt;"  ;   break;
                case '>'    :   out +=  "&gt;"  ;   break;
                case '"'    :   out +=  "&quot;";   break;
                case '\n'   :   out +=  "&#10;" ;   break;
                case '\r'   :   out +=  "&#13;" ;   break;
                case '\t'   :   out +=  "&#9;"  ;   break;
                default     :   out +=  *pos    ;   break;
                }
            }
        }
        /// <summary>
        /// 写入一个属性(name="value",值自动转义)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="name">属性名</param>
        /// <param name="val">属性值</param>
        static  void    attr(std::string& out,const char* name,const std::string& val)
        {
            out +=  ' ';
            out +=  name;
            out +=  "=\"";
            escape(out,val.c_str());
            out +=  '"';
        }
        /// <summary>
        /// 写入一个数值属性
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="name">属性名</param>
        /// <param name="val">属性值</param>
        template<class T>
        static  void    attrValue(std::string& out,const char* name,const T& val)
        {
            std::string     text;
            value(text,val);
            attr(out,name,text);
        }
        /// <summary>
        /// 缩进写入
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="depth">缩进层级</param>
        static  void    indent(std::string& out,int depth)
        {
            for (int i = 0; i < depth; ++i)
                out += "  ";
        }
    public:
        /// <summary>
        /// 读取元素属性文本
        /// </summary>
        /// <param name="node">元素</param>
        /// <param name="name">属性名</param>
        /// <returns>属性值指针,不存在返回 nullptr</returns>
        static  const   char*   attrOf(XMLNode* node,const char* name)
        {
            if (node == nullptr)
                return  nullptr;
            XMLAttr*    a   =   node->first_attribute(name);
            return  (a != nullptr) ? a->value() : nullptr;
        }
        /// <summary>
        /// 读取元素属性文本,不存在时返回默认值
        /// </summary>
        /// <param name="node">元素</param>
        /// <param name="name">属性名</param>
        /// <param name="def">默认值</param>
        /// <returns>属性值指针</returns>
        static  const   char*   attrOf(XMLNode* node,const char* name,const char* def)
        {
            const   char*   val =   attrOf(node,name);
            return  (val != nullptr) ? val : def;
        }
        /// <summary>
        /// 读取元素属性为无符号整数
        /// </summary>
        /// <param name="node">元素</param>
        /// <param name="name">属性名</param>
        /// <param name="def">默认值</param>
        /// <returns>属性值</returns>
        static  uint64  attrUint(XMLNode* node,const char* name,uint64 def = 0)
        {
            const   char*   val =   attrOf(node,name);
            if (val == nullptr)
                return  def;
            const   char*   pos =   val;
            uint64          out =   def;
            if (!readUint64(pos,out))
                return  def;
            return  out;
        }
        /// <summary>
        /// 读取元素属性为有符号整数
        /// </summary>
        /// <param name="node">元素</param>
        /// <param name="name">属性名</param>
        /// <param name="def">默认值</param>
        /// <returns>属性值</returns>
        static  int64   attrInt(XMLNode* node,const char* name,int64 def = 0)
        {
            const   char*   val =   attrOf(node,name);
            if (val == nullptr)
                return  def;
            const   char*   pos =   val;
            int64           out =   def;
            if (!readInt64(pos,out))
                return  def;
            return  out;
        }
        /// <summary>
        /// 读取元素属性为浮点数
        /// </summary>
        /// <param name="node">元素</param>
        /// <param name="name">属性名</param>
        /// <param name="def">默认值</param>
        /// <returns>属性值</returns>
        static  double  attrFloat(XMLNode* node,const char* name,double def = 0.0)
        {
            const   char*   val =   attrOf(node,name);
            if (val == nullptr)
                return  def;
            const   char*   pos =   val;
            double          out =   def;
            if (!readDouble(pos,out))
                return  def;
            return  out;
        }
        /// <summary>
        /// 读取元素属性为布尔值
        /// </summary>
        /// <param name="node">元素</param>
        /// <param name="name">属性名</param>
        /// <param name="def">默认值</param>
        /// <returns>属性值</returns>
        static  bool    attrBool(XMLNode* node,const char* name,bool def = false)
        {
            const   char*   val =   attrOf(node,name);
            if (val == nullptr)
                return  def;
            const   char*   pos =   val;
            int64           out =   def ? 1 : 0;
            if (!readInt64(pos,out))
                return  def;
            return  out != 0;
        }
        /// <summary>
        /// 读取元素属性为对象 id
        /// </summary>
        /// <param name="node">元素</param>
        /// <param name="name">属性名</param>
        /// <returns>解析出的 id,缺失或非法时为零值</returns>
        static  FEUuid  attrUuid(XMLNode* node,const char* name)
        {
            const   char*   val =   attrOf(node,name);
            if (val == nullptr || *val == '\0')
                return  FEUuid();
            bool    ok  =   false;
            FEUuid  id  =   FEUuid::from(val,&ok);
            return  ok ? id : FEUuid();
        }
        /// <summary>
        /// 取第一个指定名字的子元素
        /// </summary>
        /// <param name="parent">父元素</param>
        /// <param name="name">子元素名</param>
        /// <returns>子元素,不存在返回 nullptr</returns>
        static  XMLNode*    child(XMLNode* parent,const char* name)
        {
            if (parent == nullptr)
                return  nullptr;
            return  parent->first_node(name);
        }
        /// <summary>
        /// 拼接元素下所有数据/文本节点(用于 CDATA 承载的 SVG 原文)
        /// </summary>
        /// <param name="node">元素</param>
        /// <returns>拼接后的文本</returns>
        static  std::string nodeText(XMLNode* node)
        {
            std::string     out;
            if (node == nullptr)
                return  out;
            for (XMLNode* n = node->first_node(); n != nullptr; n = n->next_sibling())
            {
                if (n->type() == rapidxml::node_data || n->type() == rapidxml::node_cdata)
                    out += n->value();
            }
            if (out.empty())
                out = node->value();
            return  out;
        }
    };
}
