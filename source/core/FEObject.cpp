#include    <new> 
#include    <memory> 
#include    <chrono>
#include    <string>
#include    <map>
#include    <vector>

#include    "../inc/FEObject.h"
#include    "../inc/FEReaderHelper.hpp"
#include    "../inc/FEWriterHelper.hpp"
#include    "../inc/FEObjectHelper.hpp"
#include    "../inc/FEProgress.hpp"
#include    "../inc/FENotify.hpp"

namespace   FE
{
    FEObject::FEObject(FEContext& ctx,bool genId)
        :_ctx(ctx)
    {
        _flags          =   FLAG_VISIBLE | FLAG_NEEDS_UPDATE | FLAG_SERIALIZABLE | FLAG_ENABLED;
        if (genId)  _id =   FEUuid::create();
    }
    FEObject::FEObject(const FEObject& other)
        :_ctx(other._ctx)
    {
        _flags  =   other._flags;
    }

    const char*     FEObject::className() const          
    {                                                  
        return  "FEObject";                           
    }                                                  
    const FEUuid&   FEObject::classId() const
    {                                                  
        return  UUIDOF(FEObject);                    
    }
    const CLSProp&  FEObject::property() const
    {                                                           
        return  CLS_PROPERTY(FEObject);                       
    }                                                           
    CLSProp&        FEObject::property()             
    {                                                           
        return  CLS_PROPERTY(FEObject);                       
    }

    uint64  FEObject::serialize(FEWriter&writer ,uint& vVersion,FESerializeCtx& sCtx) const
    {
        FEChunkInf      infor   =   {};
        uint64          nStart  =   writer.tell();
        FEWriter::HTag  hTag    =   nullptr;
        FEWriterHelper  helper(writer,[&](FEWriterHelper& frame)
        {
            uint64  nCur    =   writer.tell();
            /// 回填块总长度(含块头),读取端跳过未知类型时依赖该字段。
            /// 这里带 Tag 再写一次块头: 二进制原地覆盖预留的 8 字节;
            /// 文本格式把 traits 计算出的标志位写进对象节点属性
            /// (appendAttribute 同名原地改值,不会产生重复属性)
            infor._length   =   frame.size();
            writer.seek(nStart);
            writer.write(infor,FEWriter::Tag{hTag,"chunk","chunk",FEWriter::Tag::DD_ATTR});
            writer.seek(nCur);
        });
        auto    hPrev   =   sCtx._hTag;
        hTag            =   writer.beginTag(FEWriter::Tag{nullptr,"object",    "object",FEWriter::Tag::DD_ATTR});
        {
            sCtx._hTag  =   hTag;
            /// 文本格式补一个类名属性, 让 object 节点自解释;
            /// 二进制不写, 保持块布局与已有文件完全一致
            if (!writer.isBinary())
                writer.write(String(className()), FEWriter::Tag{hTag,"class","string",FEWriter::Tag::DD_ATTR});
            /// 输出版本号，调用者会用到
            vVersion    =   version();
            /// 检测是否需要写入版本号，如果是默认值，不写入
            infor._hasVersion   =   (vVersion == FEObject::version()) ? 0 : 1;
            /// classId 命中映射表时只写索引,未登记(或调用方未建表)时回落完整 UUID。
            /// 文本格式不使用类映射表: 直接写完整 classId, 文件自描述且可读
            const   uint32  nClassIndex =   sCtx.classIndex(classId());
            infor._isClassIndex         =   writer.isBinary() ? FESerializeCtx::codeOfIndex(nClassIndex) : 0;

            writer.write(infor);
            if (infor._isClassIndex == 0)
                writer.write(classId(), FEWriter::Tag{hTag,"clsid",    "uuid",FEWriter::Tag::DD_ATTR});
            else
                FESerializeCtx::writeIndex(writer,infor._isClassIndex,nClassIndex,"classIndex");
            writer.write(objectId(),    FEWriter::Tag{hTag,"id",       "uuid",FEWriter::Tag::DD_ATTR});
            writer.write(flags(),       FEWriter::Tag{hTag,"flags",    "uint32",FEWriter::Tag::DD_ATTR});
            /// 版本号与基类不一致时紧跟标志位写入,读取端按 _hasVersion 读取
            if (infor._hasVersion)
                writer.write(vVersion,  FEWriter::Tag{hTag,"version",  "uint32",FEWriter::Tag::DD_ATTR});
            serializeTraits(writer,infor,vVersion,sCtx);

            /// 更新进度
            if (sCtx.query)
                sCtx.query(FEUuid::zero(),&writer,FESerializeCtx::O_UpdateProgress);
        }
        writer.endTag(hTag);
        /// 恢复外层对象的节点上下文, 保证嵌套序列化返回后归属正确
        sCtx._hTag  =   hPrev;

        return  helper.size();
    }
    uint64  FEObject::deserialize(FEReader& reader ,uint& version,FESerializeCtx& sCtx) 
    {
        FEReaderHelper  helper(reader);
        FEChunkInf      infor   =   {};
        const   uint64  nStart  =   reader.tell();
        /// 文本格式的对象节点由调用方(readObject)或构造函数绑定, 这里只记录当前节点上下文
        auto    hPrev   =   sCtx._hTag;
        sCtx._hTag      =   reader.handle();
        {
            reader.read(infor,  FEWriter::Tag{sCtx._hTag,"chunk",   "chunk",FEWriter::Tag::DD_ATTR});
            /// 按标识跳过 classId:完整 UUID 或映射表索引
            const   uint64  nClassBytes =   (infor._isClassIndex == 0) ? sizeof(FEUuid)
                :   ((infor._isClassIndex == 1) ? 1 : ((infor._isClassIndex == 2) ? 2 : 4));
            reader.skip(int64(nClassBytes));

            reader.read(_id,    FEWriter::Tag{sCtx._hTag,   "id",     "uuid",       FEWriter::Tag::DD_ATTR});
            reader.read(flags(),FEWriter::Tag{sCtx._hTag,   "flags",  "uint32",     FEWriter::Tag::DD_ATTR});
            /// 每个反序列化的对象都登记进上下文对象表。节点子级是内联递归读取的,
            /// 不经过读取器的顶层缓存;不在这里登记,延迟引用(如蒙皮关节)就找不到它们
            if (sCtx.query)
                sCtx.query(_id,this,FESerializeCtx::O_Cache);
            /// 赋值默认版本
            version =   FEObject::version();
            /// 有版本号时读取: 二进制按块头标志位, 文本格式按字段名(缺字段保持默认)
            if (infor._hasVersion || !reader.isBinary())
                reader.read(version,FEWriter::Tag{sCtx._hTag,"version","uint32",    FEWriter::Tag::DD_ATTR});
            /// 子类内容读取
            deserializeTraits(reader,infor,version,sCtx);
            /// 更新进度
            if (sCtx.query)
                sCtx.query(FEUuid::zero(),&reader,FESerializeCtx::O_UpdateProgress);
        }
        /// 恢复外层对象的节点上下文, 保证嵌套反序列化返回后归属正确
        sCtx._hTag  =   hPrev;

        return  helper.size();
    }

    void    FEObject::serializeTraits(FEWriter& ,FEChunkInf& ,uint ,FESerializeCtx& ) const
    {
        
    }
    void    FEObject::deserializeTraits(FEReader& ,const FEChunkInf& ,uint ,FESerializeCtx& )
    {}

    void*   FEObject::queryInterface(const char*)
    {
        return  nullptr;
    }
    uint    FEObject::version() const
    {
        return  V1_0_0_0;
    }
    size_t  FEObject::queryDepends(ObjectUSet& uset) const
    {
        UNUSED(uset);
        return  0;
    }

    Object  FEObject::clone() const
    {
        return  new FEObject(*this);
    }
}
