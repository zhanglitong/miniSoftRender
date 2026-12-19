#pragma     once
#include    <type_traits>
#include    <vector>
#include    "../FEChunkInf.hpp"
#include    "../FEObject.h"
#include    "../FEDefine.h"
#include    "../FEString.hpp"
#include    "FEWriter.hpp"   ///< 复用 FEWriter::Tag 定义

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
        /// beginTag/endTag 的节点句柄, 与写入器共用同一类型
        /// </summary>
        using   HTag    =   FEWriter::HTag;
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
        /// <param name="tag">字段标签(XML Reader 用来定位; 二进制 Reader 忽略)</param>
        /// <returns>实际读取的字节数</returns>
        template<class T>
        inline  uint64  read(T& val,const FEWriter::Tag& tag = {})
        {
            auto    result  =   readBuffer(&val,sizeof(val),tag);
            if (tag.tag.empty())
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
        /// 读取一个值并返回(带 Tag): 文本格式按字段名定位, 字段缺失时返回零值
        /// </summary>
        /// <typeparam name="T">读取的数据类型</typeparam>
        /// <param name="tag">字段标签(文本格式用于定位字段)</param>
        /// <returns>读出的值</returns>
        template<class T>
        inline  T       readValue(const FEWriter::Tag& tag)
        {
            T       value   =   {};
            auto    result  =   read(value,tag);
            UNUSED(result);
            return  value;
        }
        /// <summary>
        /// 读取"数量 + 连续元素"数组(与 FEWriter::writeArray 对称)。
        /// 数量字段单独带 Tag, 文本格式从属性读取数量; 负载按元素 Tag 的类型解码
        /// (定长数值/向量用可读文本, 其余用 base64)。
        /// 二进制格式的字节布局与"长度前缀 + 逐元素写入"完全一致。
        /// </summary>
        /// <typeparam name="T">元素类型, 必须是平凡可复制类型</typeparam>
        /// <param name="vals">输出数组</param>
        /// <param name="countTag">数量字段标签</param>
        /// <param name="elemTag">元素负载标签</param>
        /// <returns>实际读取的字节数(数量字段 + 所有元素)</returns>
        template<typename T>
        inline  uint64  readArray(std::vector<T>& vals,const FEWriter::Tag& countTag,const FEWriter::Tag& elemTag)
        {
            static_assert(std::is_trivially_copy_constructible<T>::value && std::is_trivially_destructible<T>::value,
                          "readArray/writeArray 只支持可逐字节搬运的元素");
            uint32  len     =   0;
            auto    result  =   readBuffer(&len,sizeof(len),countTag);
            if (result != sizeof(len))
                return  result;
            vals.resize(size_t(len));
            if (len > 0)
                result  +=  readBuffer(vals.data(),uint64(len) * sizeof(T),elemTag);
            return  result;
        }
        /// <summary>
        /// 文本格式读取字符串字段: 默认实现清空并返回 0, 由文本读取器覆写
        /// </summary>
        /// <param name="val">输出字符串</param>
        /// <param name="tag">字段标签</param>
        /// <returns>写入内容的字节数</returns>
        virtual uint64  readText(String& val,const FEWriter::Tag& tag)
        {
            UNUSED(tag);
            val.clear();
            return  0;
        }
        /// <summary>
        /// 文本格式读取 FEString 字段: 默认实现清空并返回 0, 由文本读取器覆写
        /// </summary>
        /// <param name="val">输出字符串</param>
        /// <param name="tag">字段标签</param>
        /// <returns>写入内容的字节数</returns>
        virtual uint64  readText(FEString& val,const FEWriter::Tag& tag)
        {
            UNUSED(tag);
            val =   "";
            return  0;
        }
        /// <summary>
        /// 读取字符串, 支持 Tag 透传到内容部分(长度前缀无 Tag,XML Reader 跳过)
        /// </summary>
        template<typename TSize = uint>
        inline  uint64  read(FEString& val,const FEWriter::Tag& tag)
        {
            /// 文本格式没有长度前缀: 字段文本就是内容
            if (!isBinary() && !tag.tag.empty())
                return  readText(val,tag);
            TSize   len     =   0;
            auto    result  =   readBuffer(&len,sizeof(len));
            if (result != sizeof(len))
                return  result;
            val.resize(len + 1);
            if (len > 0)
            {
                result  +=   readBuffer(val.data(),len,tag);
            }
            return  result;
        }
        /// <summary>
        /// 读取字符串(无 Tag: 原始二进制读取,保持向后兼容)
        /// </summary>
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
        /// 读取长度前缀 + 字符串内容(std::string), 支持 Tag 透传
        /// </summary>
        template<typename TSize = uint>
        inline  uint64  read(String& val,const FEWriter::Tag& tag)
        {
            /// 文本格式没有长度前缀: 字段文本就是内容
            if (!isBinary() && !tag.tag.empty())
                return  readText(val,tag);
            TSize   len     =   0;
            auto    result  =   readBuffer(&len,sizeof(len));
            if (result != sizeof(len))
                return  result;
            val.resize(len);
            if (len > 0)
            {
                result  +=   readBuffer(val.data(),len,tag);
            }
            return  result;
        }
        /// <summary>
        /// 读取长度前缀 + 字符串内容(std::string)(无 Tag: 原始二进制读取,保持向后兼容)
        /// </summary>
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
        /// 进入一个对象节点(与 FEWriter::beginTag 对称): 文本格式读取器按 Tag 定位对象节点,
        /// 二进制读取器没有节点概念, 默认忽略
        /// </summary>
        /// <param name="tag">对象节点标签: tag 为节点名; handle 为父对象节点句柄,
        /// 来源为外层 beginTag 的返回值, 为空时使用当前节点</param>
        /// <returns>节点句柄, 需原样传给配对的 endTag; 默认实现返回空</returns>
        virtual HTag    beginTag(const FEWriter::Tag& tag =   {})
        {
            UNUSED(tag);
            return  nullptr;
        }
        /// <summary>
        /// 退出一个对象节点(与 FEWriter::endTag 对称): 回到进入前的外层节点,
        /// 二进制读取器没有节点概念, 默认忽略
        /// </summary>
        /// <param name="handle">beginTag 返回的节点句柄, 为空时退出最近进入的节点</param>
        virtual void    endTag(HTag handle = nullptr)
        {
            UNUSED(handle);
        }
        /// <summary>
        /// 当前对象节点句柄: 文本格式读取器返回当前绑定节点, 二进制读取器没有节点概念, 默认返回空
        /// </summary>
        /// <returns>当前节点句柄, 语义等价于最近一次 beginTag 的返回值</returns>
        virtual HTag    handle() const
        {
            return  nullptr;
        }
        /// <summary>
        /// 读取指定大小的数据(无 Tag: 原始二进制读取)
        /// </summary>
        /// <param name="data">输出缓冲区, 接收从流中读出的数据</param>
        /// <param name="len">要读取的字节数</param>
        /// <returns>实际读取的字节数</returns>
        virtual uint64  readBuffer(void* data,uint64 len)   =   0;
        /// <summary>
        /// 带 Tag 的读取: 默认转发到无 Tag 版本(二进制 reader 行为不变)。
        /// XML Reader 重写此方法: 按 Tag.tag 在 DOM 子节点中定位对应元素,
        /// 读取文本值并按 Tag.type 解析成原始字节写入 dst。
        /// Tag 为空时(长度前缀等二进制专有数据)返回 len 但不写 dst(跳过)。
        /// </summary>
        virtual uint64  readBuffer(void* data,uint64 len,const FEWriter::Tag& tag)
        {
            UNUSED(tag);
            return  readBuffer(data,len);
        }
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
        /// <summary>
        /// 是否为二进制格式读取器(有 chunk header/classId 等协议层)。
        /// XML Reader 返回 false: 没有二进制块格式, FEObjectHelper::readObject 等协议层函数应跳过。
        /// </summary>
        virtual bool    isBinary()  const { return  true; }
    };

    using   FEReaderPtr     =   SharedPtr<FEReader>;
}

