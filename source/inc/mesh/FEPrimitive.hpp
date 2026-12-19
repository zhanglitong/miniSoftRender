#pragma     once

#include    <type_traits>
#include    <functional>
#include    "../FEObject.h"
#include    "../FEWriterHelper.hpp"
#include    "../FEMath.hpp"
#include    "../FEFactory.hpp"

#include    "FELod.hpp"
namespace   FE
{
    /// <summary>
    /// 图元拓扑类型
    /// </summary>
    enum    EPrimitive:uint8_t
    {
        /// <summary>
        /// 点
        /// </summary>
        PRI_POINTS          ,
        /// <summary>
        /// 线段
        /// </summary>
        PRI_LINES           ,
        /// <summary>
        /// 连续折线
        /// </summary>
        PRI_LINE_STRIP      ,
        /// <summary>
        /// 三角形
        /// </summary>
        PRI_TRIANGLES       ,
        /// <summary>
        /// 三角形带
        /// </summary>
        PRI_TRIANGLE_STRIP  ,
        /// <summary>
        /// 三角形扇
        /// </summary>
        PRI_TRIANGLE_FAN    ,
        /// <summary>
        /// 图元类型数量上限
        /// </summary>
        PRI_MAX             ,
    };

    /// <summary>
    /// 获取图元类型名称
    /// </summary>
    /// <param name="pri">图元类型</param>
    /// <returns>类型名称字符串</returns>
    inline  static  auto    nameOfEnum(EPrimitive pri)
    {
        switch(pri)
        {
        case PRI_POINTS        :    return  "POINTS";
        case PRI_LINES         :    return  "LINES";
        case PRI_LINE_STRIP    :    return  "LINE_STRIP";
        case PRI_TRIANGLES     :    return  "TRIANGLES";
        case PRI_TRIANGLE_STRIP:    return  "TRIANGLE_STRIP";
        case PRI_TRIANGLE_FAN  :    return  "TRIANGLE_FAN";
        }
        return  "POINTS";
    }
    /// <summary>
    /// 由图元类型名称反查类型(不区分大小写,未匹配返回 PRI_POINTS)
    /// </summary>
    /// <param name="name">类型名称</param>
    /// <returns>对应的图元类型</returns>
    inline  static  auto    primitiveFromName(const char* name)
    {
        if(     _stricmp(name,  nameOfEnum(PRI_POINTS        )) == 0)   return  PRI_POINTS          ;
        else if(_stricmp(name,  nameOfEnum(PRI_LINES         )) == 0)   return  PRI_LINES           ;
        else if(_stricmp(name,  nameOfEnum(PRI_LINE_STRIP    )) == 0)   return  PRI_LINE_STRIP      ;
        else if(_stricmp(name,  nameOfEnum(PRI_TRIANGLES     )) == 0)   return  PRI_TRIANGLES       ;
        else if(_stricmp(name,  nameOfEnum(PRI_TRIANGLE_STRIP)) == 0)   return  PRI_TRIANGLE_STRIP  ;
        else if(_stricmp(name,  nameOfEnum(PRI_TRIANGLE_FAN  )) == 0)   return  PRI_TRIANGLE_FAN    ;
        else                                                            return  PRI_POINTS          ;
    }

    /// <summary>
    /// 绘制方式(非索引 / 各种位宽的索引)
    /// </summary>
    enum    EDrawType:uint8_t
    {
        /// <summary>
        /// 非索引绘制
        /// </summary>
        DRAW_ARRAY          ,
        /// <summary>
        /// 8 位索引绘制
        /// </summary>
        DRAW_ELEMENT_UINT8  ,
        /// <summary>
        /// 16 位索引绘制
        /// </summary>
        DRAW_ELEMENT_UINT16 ,
        /// <summary>
        /// 32 位索引绘制
        /// </summary>
        DRAW_ELEMENT_UINT32 ,
        /// <summary>
        /// 绘制方式数量上限
        /// </summary>
        DRAW_MAX            ,
    };

    class   FEFactory;
    using   Factory         =   SharedPtr<FEFactory>;

    DEFINE_CLASS_UUID(FEPrimitive,"{7ACF8398-2D48-490C-8F82-F21CDAB62E75}");

    /// <summary>
    /// 图元基类:描述一次绘制的拓扑类型、绘制方式、LOD 及其所属渲染工厂
    /// </summary>
    class   FEPrimitive :public FEObject
    {
        IMPLEMENT_CLASS_REFLECT(FEPrimitive)
    public:
        /// <summary>
        /// 构造图元
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="type">绘制方式</param>
        /// <param name="pri">图元拓扑类型</param>
        FEPrimitive(FEContext& ctx,EDrawType type = DRAW_ARRAY,EPrimitive pri = PRI_TRIANGLES)
            :FEObject(ctx)
        {
            _primitive  =   pri;
            _type       =   type;
        }
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源图元</param>
        FEPrimitive(const FEPrimitive& other)
            :FEObject(other)
        {
            _primitive  =   other._primitive;
            _type       =   other._type;
            if (other._lod)
                _lod    =   new FELod(*other._lod);
        }
        /// <summary>
        /// 获取图元拓扑类型
        /// </summary>
        /// <returns>图元拓扑类型</returns>
        inline  auto    primitive() const
        {
            return  _primitive;
        }
        /// <summary>
        /// 设置图元拓扑类型
        /// </summary>
        /// <param name="pri">图元拓扑类型</param>
        /// <returns>自身引用</returns>
        inline  auto&   setPrimitive(EPrimitive pri)
        {
            _primitive  =   pri;
            return  *this;
        }
        /// <summary>
        /// 获取绘制方式
        /// </summary>
        /// <returns>绘制方式</returns>
        inline  auto    type() const
        {
            return  _type;
        }
        /// <summary>
        /// 设置所属渲染工厂
        /// </summary>
        /// <param name="factory">渲染工厂</param>
        /// <returns>自身引用</returns>
        inline  auto&   setFactory(Factory factory)
        {
            _factory    =   factory;
            return  *this;
        }
        /// <summary>
        /// 获取所属渲染工厂
        /// </summary>
        /// <returns>渲染工厂</returns>
        inline  auto    factory() const
        {
            return  _factory;
        }
        /// <summary>
        /// 设置顶点偏移
        /// </summary>
        /// <param name="offset">顶点偏移</param>
        inline  void    setVertexOffset(int offset)
        {
            _vertexOffset   =   offset;
        }
        /// <summary>
        /// 获取顶点偏移
        /// </summary>
        /// <returns>顶点偏移</returns>
        inline  int     vertexOffset() const
        {
            return  _vertexOffset;
        }
        /// <summary>
        /// 该图元的 LOD 在工厂 LOD 大缓冲中的起始下标(第 n 个带 LOD 的图元 = n*4),
        /// -1 表示该图元没有 LOD
        /// </summary>
        inline  int     lodOffset() const
        {
            return  _lodOffset;
        }
        /// <summary>
        /// 设置 LOD 在工厂 LOD 大缓冲中的起始下标
        /// </summary>
        /// <param name="offset">LOD 起始下标</param>
        inline  void    setLodOffset(int offset)
        {
            _lodOffset  =   offset;
        }
        /// <summary>
        /// LOD 数据,大多数图元为 nullptr
        /// </summary>
        /// <returns>LOD 对象</returns>
        inline  auto    lod() const
        {
            return  _lod;
        }
        /// <summary>
        /// 设置 LOD 数据
        /// </summary>
        /// <param name="lod">LOD 对象</param>
        /// <returns>自身引用</returns>
        inline  auto&   setLod(Lod lod)
        {
            _lod    =   lod;
            /// 通知所属工厂重建 LOD 数据(挂载前设置时还未绑定工厂,构建时会直接读取最新数据)
            if (_factory != nullptr)
                _factory->lodChanged();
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
            UNUSED(version);
            /// bit0 标记是否写入了 LOD 数据,老文件该位为 0,读取时自动跳过
            FEChunkBits bits(chk._flags);
            bits._bit0  =   _lod ? 1 : 0;
            chk._flags  =   bits._value;

            writer.write(_primitive,FEWriter::Tag{ctx._hTag,"topology", "uint8",FEWriter::Tag::DD_ATTR});
            writer.write(_type,     FEWriter::Tag{ctx._hTag,"drawType", "uint8",FEWriter::Tag::DD_ATTR});
            if (_lod)
                writer.write(_lod->_lod,FEWriter::Tag{ctx._hTag,"lod","base64",FEWriter::Tag::DD_ATTR});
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
            UNUSED(version);

            reader.read(_primitive,FEWriter::Tag{ctx._hTag,"topology", "uint8",FEWriter::Tag::DD_ATTR});
            reader.read(_type,     FEWriter::Tag{ctx._hTag,"drawType", "uint8",FEWriter::Tag::DD_ATTR});
            FEChunkBits bits(chk._flags);
            if (bits._bit0)
            {
                _lod    =   new FELod(_ctx);
                reader.read(_lod->_lod,FEWriter::Tag{ctx._hTag,"lod","base64",FEWriter::Tag::DD_ATTR});
            }
            else
            {
                _lod    =   nullptr;
            }
        }
    protected:
        /// <summary>
        /// 图元拓扑类型
        /// </summary>
        EPrimitive  _primitive      =   PRI_TRIANGLES;
        /// <summary>
        /// 绘制方式
        /// </summary>
        EDrawType   _type           =   DRAW_ARRAY;
        /// <summary>
        /// 顶点偏移
        /// </summary>
        int         _vertexOffset   =   0;
        /// <summary>
        /// LOD 在工厂 LOD 大缓冲中的起始下标,-1 表示无 LOD
        /// </summary>
        int         _lodOffset      =   -1;
        /// <summary>
        /// FEFactoryRender; 用来访问对应GPU数据
        /// </summary>
        Factory     _factory        =   nullptr;
        /// <summary>
        /// 大多数情况下没有lod
        /// </summary>
        Lod         _lod            =   nullptr;

    };
    using   Primitive   =   SharedPtr<FEPrimitive>;
    using   Primitives  =   std::vector<Primitive>;
}

