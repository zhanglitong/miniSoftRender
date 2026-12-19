#pragma     once
#include    "FEObject.h"
#include    "FEReaderHelper.hpp"
#include    "FEWriterHelper.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEEntryList,"{D8FCAE35-0D25-4782-A6F3-998FA64E1CC4}");

    /// <summary>
    /// 在存储文件的时候，定义要返回哪些对象多为输出
    /// 例如:如果用户存储的node，则返回node
    /// 如果用户存储的是材质，返回的是材质
    /// </summary>
    class   FEEntryList:public FEObject
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEEntryList)
    protected:
        /// <summary>
        /// 存储文件时需要作为输出返回的对象列表
        /// </summary>
        Objects     _entryList;
    public:
        /// <summary>
        /// 构造:绑定引擎上下文
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEEntryList(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造:复制源对象的输出对象列表
        /// </summary>
        /// <param name="other">源对象列表</param>
        FEEntryList(const FEEntryList& other)
            :FEObject(other)
        {
            _entryList  =   other._entryList;
        }
        /// <summary>
        /// 获取输出对象列表
        /// </summary>
        /// <returns>对象列表引用</returns>
        Objects&    entryList()
        {
            return  _entryList;
        }
    public:
        /// <summary>
        /// 序列化:写入输出对象数量以及每个对象的 Id(覆写 FEObject)
        /// </summary>
        /// <param name="writer">写入器</param>
        /// <param name="chunk">当前数据块信息</param>
        /// <param name="version">版本号</param>
        /// <param name="">序列化上下文,本函数未使用</param>
        virtual void        serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const override
        {
            UNUSED(version);
            UNUSED(chunk);
            /// 入口 id 序列: 二进制为"数量 + 连续 16 字节 id", 文本格式数量走属性、id 走 base64 子元素
            Uuids   ids;
            ids.reserve(_entryList.size());
            for (auto& var: _entryList)
                ids.push_back(var->objectId());
            writer.writeArray(ids,
                              FEWriter::Tag{ctx._hTag,"entry.count","uint32",FEWriter::Tag::DD_ATTR},
                              FEWriter::Tag{ctx._hTag,"entry","base64",FEWriter::Tag::DD_ELEMENT});
        }
        /// <summary>
        /// 反序列化:读取对象 Id,通过上下文查询解析后填入输出列表(覆写 FEObject)
        /// </summary>
        /// <param name="reader">读取器</param>
        /// <param name="chunk">当前数据块信息</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">序列化上下文,用于按 Id 查询对象</param>
        virtual void        deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx) override
        {
            UNUSED(chunk);
            UNUSED(version);
            Uuids   ids;
            reader.readArray(ids,
                             FEWriter::Tag{ctx._hTag,"entry.count","uint32",FEWriter::Tag::DD_ATTR},
                             FEWriter::Tag{ctx._hTag,"entry","base64",FEWriter::Tag::DD_ELEMENT});
            _entryList.reserve(_entryList.size() + ids.size());
            for (auto& id : ids)
            {
                auto    result  =   ctx.query(id,nullptr,FESerializeCtx::O_Query);
                if (result.first == nullptr)
                    continue;
                _entryList.push_back(result.first);
            }
        }
    };
}
