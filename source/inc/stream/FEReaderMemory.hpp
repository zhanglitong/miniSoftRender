#pragma     once

#include    "../FEBuffer.hpp"
#include    "FEReader.hpp"

namespace   FE
{
    /// <summary>
    /// 内存读取器: 直接在 Buffer 上按字节偏移读取, 不涉及磁盘 IO
    /// </summary>
    class   FEReaderMemory :public FEReader
    {
    protected:
        /// <summary>
        /// 缓冲区内的当前读游标(字节偏移)
        /// </summary>
        uint64_t    _cur    =   0;
        /// <summary>
        /// 数据来源缓冲区
        /// </summary>
        Buffer      _buffer;
    public:
        /// <summary>
        /// 构造内存读取器, 接管给定缓冲区
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="buffer">数据来源缓冲区</param>
        FEReaderMemory(FEContext& ctx,Buffer buffer)
            :FEReader(ctx)
        {
            _buffer =   buffer;
        }
        /// <summary>
        /// 是否已到达缓冲区末尾
        /// </summary>
        /// <returns>true 表示无缓冲区或游标已到末尾</returns>
        inline  bool    end() const
        {
            if (_buffer == nullptr)
                return  true;
            else
                return  (_cur >= _buffer->length());
        }
        /// <summary>
        /// 从内存缓冲区读取指定字节数, 游标随之前进
        /// </summary>
        /// <param name="data">输出缓冲区, 接收读出的数据</param>
        /// <param name="len">要读取的字节数</param>
        /// <returns>实际读取的字节数, 参数非法或越界时返回 0</returns>
        virtual uint64  readBuffer(void* data,uint64 len) override
        {
            assert(_buffer!=nullptr && _buffer->length() != 0 && data != nullptr && len != 0);
            if (data == 0 || len == 0 || _buffer == nullptr || _buffer->length() == 0)
                return  0;
            assert(_cur + len <= _buffer->length());
            if (_cur + len > _buffer->length())
                return  0;
            memcpy(data,_buffer->data() + _cur,len);
            _cur    +=  len;
            return  len;
        }
        /// <summary>
        /// 获取位置
        /// </summary>
        /// <returns>当前读游标位置(字节)</returns>
        virtual uint64  tell() const override
        {
            return  _cur;
        }
        /// <summary>
        /// 设置位置
        /// </summary>
        /// <param name="pos">目标位置(字节)</param>
        /// <returns>上一次的位置</returns>
        virtual uint64   seek(uint64 pos) override
        {
            auto    old =   tell();
            _cur    =   pos;
            return  old;
        }
        /// <summary>
        /// 跳过
        /// </summary>
        /// <param name="pos">相对当前游标的偏移字节数(可为负)</param>
        /// <returns>上一次的位置</returns>
        virtual uint64  skip(int64_t pos) override
        {
           return   seek(_cur + pos);
        }
        /// <summary>
        /// 获取长度
        /// </summary>
        /// <returns>缓冲区总长度(字节)</returns>
        virtual uint64  length() const override
        {
            if (_buffer == nullptr)
                return  0;
            else
                return  _buffer->length();
        }
        /// <summary>
        /// 是否有效
        /// </summary>
        /// <returns>true 表示缓冲区非空可用</returns>
        virtual bool    isValid() const override
        {
            return  _buffer != nullptr;
        }
        /// <summary>
        /// 关闭
        /// </summary>
        virtual void    close() override
        {
            _buffer   =   nullptr;
        }
    };

    using   MemoryReader    =   SharedPtr<FEReaderMemory>;
}

