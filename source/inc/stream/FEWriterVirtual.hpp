#pragma     once
#include    "FEWriter.hpp"

namespace   FE
{
    /// <summary>
    /// 虚拟写入器: 不实际存储数据, 仅累加游标, 用于预先计算序列化后的字节数
    /// </summary>
    class   FEWriterVirtual :public FEWriter
    {
    protected:
        /// <summary>
        /// 累计写入的字节数(仅统计, 不落盘)
        /// </summary>
        uint64    _cur    =   0;
    public:
        /// <summary>
        /// 构造虚拟写入器, 绑定所属上下文
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEWriterVirtual(FEContext& ctx)
            :FEWriter(ctx)
        {
        }
        /// <summary>
        /// 写缓冲区
        /// </summary>
        /// <param name="">数据指针(虚拟写入器不读取内容)</param>
        /// <param name="len">数据长度, 直接累加到游标</param>
        /// <param name="tag">数据标签</param>
        /// <returns>写入大小,0失败</returns>
        virtual uint64  writeBuffer(const void*,uint64 len,const Tag& tag = {}) override
        {
            UNUSED(tag);
            _cur    +=  len;
            return  len;
        }
        /// <summary>
        /// 获取位置
        /// </summary>
        /// <returns>当前累计写入的字节数</returns>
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

