#pragma     once

#include    "FEPrimitive.hpp"
namespace   FE
{
    DEFINE_CLASS_UUID(FEDrawArray,"{F609F55D-D34A-4C42-BAEF-46CE1701714C}");

    /// <summary>
    /// 非索引绘制图元:按顶点起始位置与数量直接绘制(drawArrays)
    /// </summary>
    class   FEDrawArray :public FEPrimitive
    {
        IMPLEMENT_CLASS_REFLECT(FEDrawArray)
    public:
        /// <summary>
        /// 构造非索引绘制图元
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        FEDrawArray(FEContext& ctx)
            :FEPrimitive(ctx,DRAW_ARRAY)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源图元</param>
        FEDrawArray(const FEDrawArray& other)
            :FEPrimitive(other)
        {
           _start   =   other._start;
           _count   =   other._count;
        }
        /// <summary>
        /// 获取起始顶点下标
        /// </summary>
        /// <returns>起始顶点下标</returns>
        inline  uint32  start() const
        {
            return  _start;
        }
        /// <summary>
        /// 获取顶点数量
        /// </summary>
        /// <returns>顶点数量</returns>
        inline  uint32  count() const
        {
            return  _count;
        }
        /// <summary>
        /// 设置起始顶点下标
        /// </summary>
        /// <param name="start">起始顶点下标</param>
        /// <returns>自身引用</returns>
        inline  auto&   setStart(uint32 start)
        {
            _start  =   start;
            return  *this;
        }
        /// <summary>
        /// 设置顶点数量
        /// </summary>
        /// <param name="count">顶点数量</param>
        /// <returns>自身引用</returns>
        inline  auto&   setCount(uint32 count)
        {
            _count  =   count;
            return  *this;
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
            writer.write(_start,FEWriter::Tag{ctx._hTag,"start","uint32",FEWriter::Tag::DD_ATTR});
            writer.write(_count,FEWriter::Tag{ctx._hTag,"count","uint32",FEWriter::Tag::DD_ATTR});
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
            reader.read(_start,FEWriter::Tag{ctx._hTag,"start","uint32",FEWriter::Tag::DD_ATTR});
            reader.read(_count,FEWriter::Tag{ctx._hTag,"count","uint32",FEWriter::Tag::DD_ATTR});
        }
    protected:
        /// <summary>
        /// 起始顶点下标
        /// </summary>
        uint32  _start  =   0;
        /// <summary>
        /// 顶点数量
        /// </summary>
        uint32  _count  =   0;
    };


    using   DrawArray   =   SharedPtr<FEDrawArray>;
}

