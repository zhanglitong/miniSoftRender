#pragma     once
#include    "FEWriter.hpp"
#include    "../FEXML.hpp"

namespace   FE
{
    /// <summary>
    /// XML 写入器: 面向 XML 文本输出的写入器基类, 当前仅推进游标占位
    /// </summary>
    class   FEWriterXML :public FEWriter
    {
    protected:
        /// <summary>
        /// 当前写游标位置(字节)
        /// </summary>
        uint64    _cur    =   0;
    public:
        /// <summary>
        /// 构造 XML 写入器, 绑定所属上下文
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEWriterXML(FEContext& ctx)
            :FEWriter(ctx)
        {
        }
        /// <summary>
        /// 写缓冲区
        /// </summary>
        /// <param name="">数据指针(当前实现不读取内容)</param>
        /// <param name="len">数据长度, 直接累加到游标</param>
        /// <param name="tag">数据标签</param>
        /// <returns>写入大小,0失败</returns>
        virtual uint64  writeBuffer(const void*,uint64 len,const Tag& tag = {}) override
        {
            _cur    +=  len;
            return  len;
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
        virtual uint64  seek(uint64 pos) override
        {
            auto    old =   _cur;
            _cur    =   pos;
            return  old;
        }
    };
}

