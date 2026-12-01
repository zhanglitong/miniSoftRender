#pragma     once

#include    "FEBuffer.hpp"
#include    "stream/FEReader.hpp"
#include    "stream/FEReaderFile.hpp"
#include    "stream/FEReaderMemory.hpp"

namespace   FE
{
    /// <summary>
    /// 读取器辅助类:记录进入时的读取位置,并按读取器剩余长度整体读出一块缓冲区
    /// </summary>
    class   FEReaderHelper
    {
    protected:
        /// <summary>
        /// 被包装的读取器(外部引用,生命周期由调用方保证)
        /// </summary>
        FEReader&   _reader;
        /// <summary>
        /// 构造时记录的读取起点,用于 size() 统计已读字节数
        /// </summary>
        uint64_t    _start;
    public:
        /// <summary>
        /// 绑定读取器,并把当前读取位置记为起点
        /// </summary>
        /// <param name="reader">被包装的读取器</param>
        FEReaderHelper(FEReader& reader)
            :_reader(reader)
        {
            _start  =   _reader.tell();
        }
        /// <summary>
        /// 析构:不拥有读取器,不做资源释放
        /// </summary>
        ~FEReaderHelper()
        {}
        /// <summary>
        /// 读取读取器中剩余的全部数据,写入新建的 Buffer
        /// </summary>
        /// <param name="ctx">上下文,用于创建 FEBuffer</param>
        /// <returns>承载剩余数据的新缓冲区</returns>
        inline  Buffer  read(FEContext& ctx)
        {
            Buffer  buffer  =   new FEBuffer(ctx);
            auto    length  =   _reader.length();
            buffer->cInfo()._buffer.resize(length);
            _reader.readBuffer(buffer->data(),length);
            return  buffer;
        }
        /// <summary>
        /// 获取已读字节数
        /// </summary>
        /// <returns>从起点到当前读取位置的字节数</returns>
        uint64_t    size() const
        {
            return  _reader.tell() - _start;
        }
    };
}
