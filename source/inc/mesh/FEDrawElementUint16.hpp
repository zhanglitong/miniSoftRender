#pragma     once

#include    "FEPrimitive.hpp"
namespace   FE
{
    DEFINE_CLASS_UUID(FEDrawElementUint16,"{39E484BE-48EA-4F08-96F2-588B7020B09B}");

    /// <summary>
    /// 16 位索引绘制图元:使用 uint16 索引缓冲进行索引绘制
    /// </summary>
    class   FEDrawElementUint16 :public FEPrimitive
    {
        IMPLEMENT_CLASS_REFLECT(FEDrawElementUint16)
    public:
        /// <summary>
        /// 构造 16 位索引绘制图元
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        FEDrawElementUint16(FEContext& ctx)
            :FEPrimitive(ctx,DRAW_ELEMENT_UINT16)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源图元</param>
        FEDrawElementUint16(const FEDrawElementUint16& other)
            :FEPrimitive(other)
        {
            _index  =   other._index;
        }
        /// <summary>
        /// 获取索引数组(只读)
        /// </summary>
        /// <returns>索引数组引用</returns>
        const   auto&   index() const
        {
            return  _index;
        }
        /// <summary>
        /// 获取索引数组(可写)
        /// </summary>
        /// <returns>索引数组引用</returns>
        inline  auto&   index()
        {
            return  _index;
        }
        /// <summary>
        /// 获取索引数量
        /// </summary>
        /// <returns>索引个数</returns>
        inline  uint    count() const
        {
            return  uint(_index.size());
        }
        /// <summary>
        /// 获取索引偏移
        /// </summary>
        /// <returns>索引偏移值</returns>
        inline  uint    indexOffset() const
        {
            return  _indexOffset;
        }
        /// <summary>
        /// 设置索引偏移
        /// </summary>
        /// <param name="offset">索引偏移值</param>
        inline  void    setIndexOffset(uint offset)
        {
            _indexOffset    =   offset;
        }
        /// <summary>
        /// 把索引转换并拷贝到目标缓冲区
        /// </summary>
        /// <typeparam name="T">目标元素类型</typeparam>
        /// <param name="pbuf">目标缓冲区</param>
        /// <param name="nSize">目标缓冲区元素容量</param>
        /// <returns>实际拷贝的元素个数</returns>
        template<typename T>
        inline uint     copyIndexTo(T* pbuf,uint32 nSize) const
        {
            uint32  count   =   (std::min<uint32>)(nSize,uint(_index.size()));
            for (uint32 i = 0; i < count; i++)
            {
                pbuf[i] =   T(_index[i]);
            }
            return  count;
        }
    protected:
        /// <summary>
        /// 子类实现
        /// </summary>
        /// <param name="writer">序列化写入器</param>
        /// <param name="chk">数据头,子类可根据情况修改(flags字段)，实现一些优化处理</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">上下文对象</param>
        virtual void        serializeTraits(FEWriter& writer,FEChunkInf& chk ,uint version,FESerializeCtx& ctx) const override
        {
            FEPrimitive::serializeTraits(writer,chk,version,ctx);
            writer.writeArray(_index,
                              FEWriter::Tag{ctx._hTag,"index.count","uint32",FEWriter::Tag::DD_ATTR},
                              FEWriter::Tag{ctx._hTag,"index","uint16s",FEWriter::Tag::DD_ELEMENT});
        }
        /// <summary>
        /// 子类实现,只关注自己需要读取的数据
        /// </summary>
        /// <param name="reader">反序列化读取器</param>
        /// <param name="chk">数据头,子类可根据chk._flags字段读取控制</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">上下文对象</param>
        virtual void        deserializeTraits(FEReader& reader,const FEChunkInf& chk,uint version,FESerializeCtx& ctx) override
        {
            FEPrimitive::deserializeTraits(reader,chk,version,ctx);
            reader.readArray(_index,
                             FEWriter::Tag{ctx._hTag,"index.count","uint32",FEWriter::Tag::DD_ATTR},
                             FEWriter::Tag{ctx._hTag,"index","uint16s",FEWriter::Tag::DD_ELEMENT});
        }
    protected:
        /// <summary>
        /// 索引数据
        /// </summary>
        uint16s     _index;
        /// <summary>
        /// 索引偏移
        /// </summary>
        uint        _indexOffset    =   0;
    };
}

