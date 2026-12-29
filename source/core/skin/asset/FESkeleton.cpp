#include    "../../../inc/skin/asset/FESkeleton.hpp"
#include    "../../../inc/stream/FEReader.hpp"
#include    "../../../inc/stream/FEWriter.hpp"

namespace   FE
{
    /// ==================== FESkeleton:骨骼数据序列化 ====================
    /// 关节是场景节点,由节点树自己保存;这里只记录关节对象 id + inverseBind。
    /// 反序列化时节点树尚未读取,查不到的 id 登记到 FESerializeCtx,
    /// 由读取器在对象表完整后统一回填。
    void    FESkeleton::serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const
    {
        UNUSED(version);

        const   size_t  count       =   _bones.size();
        assert(count <= 0xFFFF);
        const   uint16  jointCount  =   uint16(count);
        FEChunkBits     bits(chunk._flags);
        bits._bit0      =   jointCount > 0 ? 1 : 0;
        chunk._flags    =   bits._value;

        if (bits._bit0)
        {
            writer.write(jointCount, FEWriter::Tag{ctx._hTag,"jointCount","uint16",FEWriter::Tag::DD_ATTR});
            for (auto& bone : _bones)
            {
                /// 每根骨骼单独一个子节点: 关节 id 与绑定矩阵不会互相覆盖
                const   auto    hTag    =   writer.beginTag(FEWriter::Tag{ctx._hTag,"bone","bone",FEWriter::Tag::DD_ATTR});
                const   FEUuid  jointId =   bone.node ? bone.node->objectId() : FEUuid::zero();
                writer.write(jointId,           FEWriter::Tag{hTag,"joint",      "ref",   FEWriter::Tag::DD_ATTR});
                /// 磁盘格式保持 double(单精度只作用于运行期内存),避免破坏既有 .fepj
                const   mat4r   inverseBind =   mat4r(bone.inverseBind);
                writer.write(inverseBind,       FEWriter::Tag{hTag,"inverseBind","reals", FEWriter::Tag::DD_ATTR});
                writer.endTag(hTag);
            }
        }
        writer.write(_worldRot,FEWriter::Tag{ctx._hTag,"worldRotation","reals",FEWriter::Tag::DD_ATTR});
    }
    void    FESkeleton::deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx)
    {
        UNUSED(version);
        FEChunkBits     bits(chunk._flags);

        _bones.clear();
        ++_revision;
        markDirty();
        if (bits._bit0)
        {
            const   uint16  jointCount  =   reader.readValue<uint16>(FEWriter::Tag{ctx._hTag,"jointCount","uint16",FEWriter::Tag::DD_ATTR});
            _bones.resize(jointCount);
            for (uint16 i = 0;i < jointCount;++i)
            {
                /// 与写入端对称: 每根骨骼一个独立子节点
                const   auto    hTag    =   reader.beginTag(FEWriter::Tag{ctx._hTag,"bone","bone",FEWriter::Tag::DD_ATTR});
                FEUuid          jointId;
                reader.read(jointId,            FEWriter::Tag{hTag,"joint",      "ref",  FEWriter::Tag::DD_ATTR});
                /// 与写入端对称:磁盘为 double,读入后转单精度
                mat4r   inverseBind =   mat4r(1.0);
                reader.read(inverseBind,        FEWriter::Tag{hTag,"inverseBind","reals",FEWriter::Tag::DD_ATTR});
                _bones[i].inverseBind   =   mat4(inverseBind);
                reader.endTag(hTag);

                if (jointId == FEUuid::zero())
                    continue;
                Object  object  =   ctx.query(jointId,nullptr,FESerializeCtx::O_Query).first;
                FENode* joint   =   (object == nullptr) ? nullptr : object->cast<FENode>();
                if (joint != nullptr)
                {
                    _bones[i].node  =   Node(joint);
                    continue;
                }
                /// 关节节点作为节点树的一部分写在依赖之后,当前一定查不到:
                /// 登记回填函数,由读取器读完所有对象后统一解析
                FESkeleton* self    =   this;
                ctx.bindLater(jointId,[self,i](Object target)->bool
                {
                    FENode* node    =   (target == nullptr) ? nullptr : target->cast<FENode>();
                    if (node == nullptr || i >= self->_bones.size())
                        return  false;
                    self->_bones[i].node    =   Node(node);
                    return  true;
                });
            }
        }
        reader.read(_worldRot,FEWriter::Tag{ctx._hTag,"worldRotation","reals",FEWriter::Tag::DD_ATTR});
    }
}
