#pragma     once
#include    "../FEChunkInf.hpp"
#include    "../FEObject.h"
#include    "../FEDefine.h"
#include    "../FEString.hpp"

namespace   FE
{
    /// <summary>
    /// 二进制读取器抽象基类: 提供模板化的定长数值/字符串/容器读取接口,
    /// 具体数据来源(文件/内存)由子类实现 readBuffer
    /// </summary>
    class   FEReader :public FEObject
    {
    public:
        /// <summary>
        /// 构造读取器, 绑定所属上下文
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEReader(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 禁止拷贝构造: 读取器持有流式游标, 不可复制
        /// </summary>
        /// <param name="other">被拷贝的读取器</param>
        FEReader(const FEReader& other) =   delete;
    public:
        /// <summary>
        /// 读取一个平凡类型对象的原始字节
        /// </summary>
        /// <typeparam name="T">读取的数据类型</typeparam>
        /// <param name="val">输出目标, 接收从流中读出的字节</param>
        /// <returns>实际读取的字节数</returns>
        template<class T>
        inline  uint64  read(T& val)
        {
            auto    result  =   readBuffer(&val,sizeof(val));
            assert(result == sizeof(val));
            return  result;
        }
        /// <summary>
        /// 读取一个值并返回(内部构造临时对象再读出)
        /// </summary>
        /// <typeparam name="T">读取的数据类型</typeparam>
        /// <returns>读出的值</returns>
        template<class T>
        inline  T       readValue()
        {
            T       value   =   {};
            auto    result  =   read(value);
            UNUSED(result);
            assert(result == sizeof(value));
            return  value;
        }
        /// <summary>
        /// 读取字符串
        /// </summary>
        /// <typeparam name="TSize">长度字段的整数类型</typeparam>
        /// <param name="val">输出字符串, 按 len+1 预留并写入读出的内容</param>
        /// <returns>实际读取的字节数(长度字段 + 内容)</returns>
        template<typename TSize = uint>
        inline  uint64  read(FEString& val)
        {
            TSize   len     =   0;
            auto    result  =   readBuffer(&len,sizeof(len));
            if (result != sizeof(len))
                return  result;
            val.resize(len + 1);
            if (len > 0)
            {
                result  +=   readBuffer(val.data(),len);
            }
            assert(result == len + sizeof(len));
            return  result;
        }
        /// <summary>
        /// 读取长度前缀 + 字符串内容(std::string)
        /// </summary>
        /// <typeparam name="TSize">长度字段的整数类型</typeparam>
        /// <param name="val">输出字符串, 写入读出的内容</param>
        /// <returns>实际读取的字节数(长度字段 + 内容)</returns>
        template<typename TSize = uint>
        inline  uint64  read(String& val)
        {
            TSize   len     =   0;
            auto    result  =   readBuffer(&len,sizeof(len));
            if (result != sizeof(len))
                return  result;
            val.resize(len);
            if (len > 0)
            {
                result  +=   readBuffer(val.data(),len);
            }
            assert(result == len + sizeof(len));
            return  result;
        }
        /// <summary>
        /// 读字符串数组
        /// </summary>
        /// <param name="vals">输出字符串数组, 按流中记录的元素个数扩容</param>
        /// <returns>实际读取的字节数(长度字段 + 所有元素)</returns>
        inline  uint64  read(Strings& vals)
        {
            uint    len     =   0;
            auto    result  =   readBuffer(&len,sizeof(len));
            if (result != sizeof(len))
                return  result;
            vals.resize(len);
            for (auto& var : vals)
            {
                result  +=   read(var);
            }
            return  result;
        }
        /// <summary>
        /// 读取长度前缀 + 元素序列(std::vector)
        /// </summary>
        /// <typeparam name="T">元素类型</typeparam>
        /// <param name="vals">输出容器, 按流中记录的元素个数扩容</param>
        /// <returns>实际读取的字节数(长度字段 + 所有元素)</returns>
        template<typename T>
        inline  uint64  read(std::vector<T>& vals)
        {
            uint    len     =   0;
            auto    result  =   readBuffer(&len,sizeof(len));
            if (result != sizeof(len))
                return  result;
            vals.resize(len);
            for (auto& var : vals)
            {
                result  +=   read(var);
            }
            return  result;
        }
        /// <summary>
        /// 读取长度前缀 + 元素序列(TVector)
        /// </summary>
        /// <typeparam name="T">元素类型</typeparam>
        /// <param name="vals">输出容器, 按流中记录的元素个数扩容</param>
        /// <returns>实际读取的字节数(长度字段 + 所有元素)</returns>
        template<typename T>
        inline  uint64  read(TVector<T>& vals)
        {
            uint    len     =   0;
            auto    result  =   readBuffer(&len,sizeof(len));
            if (result != sizeof(len))
                return  result;
            vals.resize(len);
            for (auto& var : vals)
            {
                result  +=   read(var);
            }
            return  result;
        }
        /// <summary>
        /// 读取指定大小的数据
        /// </summary>
        /// <param name="data">输出缓冲区, 接收从流中读出的数据</param>
        /// <param name="len">要读取的字节数</param>
        /// <returns>实际读取的字节数</returns>
        virtual uint64  readBuffer(void* data,uint64 len)   =   0;
        /// <summary>
        /// 获取位置
        /// </summary>
        /// <returns>当前读游标位置(字节)</returns>
        virtual uint64  tell() const    =   0;
        /// <summary>
        /// 设置位置
        /// </summary>
        /// <param name="pos">目标位置(字节)</param>
        /// <returns>上一次的位置</returns>
        virtual uint64  seek(uint64 pos)    =   0;;
        /// <summary>
        /// 跳过
        /// </summary>
        /// <param name="pos">相对当前游标的偏移字节数(可为负)</param>
        /// <returns>上一次的位置</returns>
        virtual uint64  skip(int64 pos) =   0;
        /// <summary>
        /// 长度
        /// </summary>
        /// <returns>数据总长度(字节)</returns>
        virtual uint64  length() const  =   0;
        /// <summary>
        /// 关闭
        /// </summary>
        virtual void    close() =   0;
        /// <summary>
        /// 是否有效
        /// </summary>
        /// <returns>true 表示读取器可用</returns>
        virtual bool    isValid() const =   0;
    };

    using   FEReaderPtr     =   SharedPtr<FEReader>;
}

