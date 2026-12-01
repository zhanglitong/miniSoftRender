#pragma     once

#include    "../FEBuffer.hpp"
#include    "FEWriter.hpp"

namespace   FE
{
    /// <summary>
    /// 内存写入器: 将序列化数据写入给定 Buffer, 不涉及磁盘 IO
    /// </summary>
    class   FEWriterMemory :public FEWriter
    {
    protected:
        /// <summary>
        /// 缓冲区内的当前写游标(字节偏移)
        /// </summary>
        uint64      _cur    =   0;
        /// <summary>
        /// 目标缓冲区
        /// </summary>
        Buffer      _buffer =   nullptr;
    public:
        /// <summary>
        /// 构造内存写入器, 绑定目标缓冲区
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="ptr">目标缓冲区</param>
        FEWriterMemory(FEContext& ctx,Buffer ptr)
            :FEWriter(ctx)
        {
            _buffer =   ptr;
        }
        /// <summary>
        /// 写缓冲区
        /// </summary>
        /// <param name="data">数据地址 </param>
        /// <param name="len">数据长度</param>
        /// <param name="tag">数据标签</param>
        /// <returns>写入大小,0失败</returns>
        virtual uint64  writeBuffer(const void* data,uint64 len,const Tag& tag = {}) override
        {
            UNUSED(tag);
            if (data == nullptr || len == 0)
                return  0;
            if (_cur + len <= _buffer->length())
            {
                memcpy(_buffer->data() + _cur,data,len);
                _cur    +=  len;
                return  len;
            }
            return  0;
        }
        /// <summary>
        /// 获取位置
        /// </summary>
        /// <returns>当前写游标位置(字节)</returns>
        virtual uint64  tell() const override
        {
            return  _cur;
        }
        /// <summary>
        /// 设置位置
        /// </summary>
        /// <param name="pos">目标位置(字节)</param>
        /// <returns>上一次的位置</returns>
        virtual uint64  seek(uint64_t pos) override
        {
            auto    old =   _cur;
            _cur    =   pos;
            return  old;
        }
    };
}

