#pragma     once
#include    <type_traits>
#include    <vector>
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
        /// beginTag/endTag 返回的句柄, 由写入器实现解释, 用于标记当前写入位置
        /// </summary>
        using   HTag    =   void*;
    public:
        /// <summary>
        /// 被写入器解释，协助框架实现，无业务价值
        /// </summary>
        struct  Tag
        {
            enum  DataDomain :uint8_t
            {
                DD_ATTR,        ///< 属性域, 适合 XML/JSON 等文本格式
                DD_ELEMENT,     ///< 元素域, 适合 XML/JSON 等文本格式
                DD_CDATA,       ///< 数据域, 适合 XML/JSON 等文本格式
            };
            /// <summary>
            /// 对象节点句柄, 来源为 beginTag 的返回值, 必须显式传入:
            /// 非空时字段/子对象归属该句柄指定的节点, 为空时由实现使用当前打开的节点
            /// </summary>
            HTag                handle;
            /// <summary>
            /// 标签名, 文本格式中作为数据键
            /// </summary>
            std::string_view    tag;
            /// <summary>
            /// 标签类型描述, 文本格式中作为类型标记
            /// </summary>
            std::string_view    type;
            /// <summary>
            /// 数据域, 决定文本格式里的写入/读取位置, 必须显式传入
            /// </summary>
            DataDomain          attr;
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
        /// 写入"数量 + 连续元素"数组(与 FEReader::readArray 对称)。
        /// 数量字段单独带 Tag, 文本格式写成属性; 负载按元素 Tag 的类型编码
        /// (定长数值/向量用可读文本, 其余用 base64)。
        /// 二进制格式的字节布局与"长度前缀 + 逐元素写入"完全一致。
        /// </summary>
        /// <typeparam name="T">元素类型, 必须是平凡可复制类型</typeparam>
        /// <param name="vals">待写入的数组</param>
        /// <param name="countTag">数量字段标签</param>
        /// <param name="elemTag">元素负载标签</param>
        /// <returns>实际写入的字节数(数量字段 + 所有元素)</returns>
        template<typename T>
        inline  uint64  writeArray(const std::vector<T>& vals,const Tag& countTag,const Tag& elemTag)
        {
            static_assert(std::is_trivially_copy_constructible<T>::value && std::is_trivially_destructible<T>::value,
                          "readArray/writeArray 只支持可逐字节搬运的元素");
            uint32  len     =   (uint32)vals.size();
            auto    result  =   writeBuffer(&len,sizeof(len),countTag);
            if (result != sizeof(len))
                return  result;
            if (len > 0)
                result  +=  writeBuffer(vals.data(),uint64(len) * sizeof(T),elemTag);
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
        /// 开始一个对象节点: 文本格式的写入器在序列化对象前调用, 二进制写入器默认忽略
        /// </summary>
        /// <param name="tag">对象节点标签: tag 作为元素/对象名; handle 可指定父对象节点,
        /// 来源为外层 beginTag 的返回值, 为空时挂到当前打开的节点</param>
        /// <returns>节点句柄, 需原样传给配对的 endTag; 默认实现返回空</returns>
        virtual HTag    beginTag(const Tag& tag =   {})
        {  
            UNUSED(tag);
            return  nullptr;
        }
        /// <summary>
        /// 结束一个对象节点: 与 beginTag 配对, 二进制写入器默认忽略
        /// </summary>
        /// <param name="handle">beginTag 返回的节点句柄, 为空时结束最近打开的对象节点</param>
        virtual void    endTag(HTag handle = nullptr)
        {
            UNUSED(handle);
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

