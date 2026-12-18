#pragma     once
#include    "../FEChunkInf.hpp"
#include    "../FEObject.h"
#include    "../FEString.hpp"
namespace   FE
{
    /// <summary>
    /// 二进制写入器抽象基类: 提供模板化的数值/字符串/容器写入接口,
    /// 具体数据去向(文件/内存/文本)由子类实现 writeBuffer
    /// </summary>
    class   FEWriter :public FEObject
    {
    public:
        /// <summary>
        /// 被写入器解释，协助框架实现，无业务价值
        /// </summary>
        struct  Tag
        {
            /// <summary>
            /// 标签名, 文本格式中作为数据键
            /// </summary>
            std::string_view    tag;
            /// <summary>
            /// 标签类型描述, 文本格式中作为类型标记
            /// </summary>
            std::string_view    type;
            /// <summary>
            /// 写入器私有上下文, 由具体实现解释
            /// </summary>
            mutable void*       ctx =   nullptr;
        };
        /// <summary>
        /// 构造写入器, 绑定所属上下文
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEWriter(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 禁止拷贝构造: 写入器持有流式游标, 不可复制
        /// </summary>
        /// <param name="other">被拷贝的写入器</param>
        FEWriter(const FEWriter& other) =   delete;
    public:
        /// <summary>
        /// 写入数据模版方法
        /// </summary>
        /// <typeparam name="T">写入的数据类型</typeparam>
        /// <param name="val">待写入的值, 按原始字节写出</param>
        /// <param name="tag">标签,在xml,json 等文本格式有意义,用来描述数据</param>
        /// <returns>实际写入的字节数</returns>
        template<class T>
        inline  uint64  write(const T& val,const Tag& tag = {})
        {
            return  writeBuffer(&val,sizeof(val),tag);
        }
        /// <summary>
        /// 写入长度前缀 + 元素序列(std::vector)
        /// </summary>
        /// <typeparam name="T">元素类型</typeparam>
        /// <param name="vals">待写入的容器, 先写元素个数再逐个写出</param>
        /// <returns>实际写入的字节数(长度字段 + 所有元素)</returns>
        template<typename T>
        inline  uint64  write(const std::vector<T>& vals)
        {
            uint    len     =   (uint)vals.size();
            auto    result  =   writeBuffer(&len,sizeof(len));
            if (result != sizeof(len))
                return  result;
            for (auto& var : vals)
            {
                result  +=   write(var);
            }
            return  result;
        }
        /// <summary>
        /// 写入长度前缀 + 元素序列(TVector)
        /// </summary>
        /// <typeparam name="T">元素类型</typeparam>
        /// <param name="vals">待写入的容器, 先写元素个数再逐个写出</param>
        /// <returns>实际写入的字节数(长度字段 + 所有元素)</returns>
        template<typename T>
        inline  uint64  write(const TVector<T>& vals)
        {
            uint    len     =   (uint)vals.size();
            auto    result  =   writeBuffer(&len,sizeof(len));
            if (result != sizeof(len))
                return  result;
            for (auto& var : vals)
            {
                result  +=   write(var);
            }
            return  result;
        }
        /// <summary>
        /// 写入长度前缀 + 字符串内容(FEString), 支持 Tag 透传到内容部分
        /// </summary>
        template<typename TSize = uint>
        inline  uint64  write(const FEString& val,const Tag& tag = {})
        {
            TSize   len =   (TSize)val.size();
            auto    res =   writeBuffer(&len,       sizeof(len));    ///< 长度前缀无Tag,XML跳过
                    res +=  writeBuffer(val.c_str(),len,tag);        ///< 内容带Tag,XML输出
            assert(res == len + sizeof(len));
            return  res;
        }
        /// <summary>
        /// 写入长度前缀 + 字符串内容(std::string/String), 支持 Tag 透传到内容部分
        /// </summary>
        template<typename TSize = uint>
        inline  uint64  write(const String& val,const Tag& tag = {})
        {
            TSize   len =   (TSize)val.size();
            auto    res =   writeBuffer(&len,       sizeof(len));
            res +=  writeBuffer(val.c_str(),len,tag);
            assert(res == len + sizeof(len));
            return  res;
        }
        /// <summary>
        /// 写缓冲区(无Tag纯虚: 二进制 writer 必须实现)
        /// </summary>
        /// <param name="data">数据地址 </param>
        /// <param name="len">数据长度</param>
        /// <param name="tag">数据标签(Tag为空时调用方假设这是二进制专有数据如长度前缀)</param>
        /// <returns>写入大小,0失败</returns>
        virtual uint64  writeBuffer(const void*data,uint64 len,const Tag& tag = {})   =   0;
        /// <summary>
        /// 获取位置
        /// </summary>
        /// <returns>当前写游标位置(字节)</returns>
        virtual uint64  tell() const    =   0;
        /// <summary>
        /// 设置位置
        /// </summary>
        /// <param name="pos">目标位置(字节)</param>
        /// <returns>上一次的位置</returns>
        virtual uint64  seek(uint64_t pos)  =   0;
        /// <summary>
        /// 是否为二进制协议层写入器。FEXMLWriter 覆写返回 false,
        /// serializeTraits 里依赖嵌套 serialize 的二进制专有结构可据此跳过。
        /// </summary>
        virtual bool    isBinary() const    { return  true; }
    };

    using   FEWriterPtr     =   SharedPtr<FEWriter>;
}

