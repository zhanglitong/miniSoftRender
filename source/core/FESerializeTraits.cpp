#include    "../inc/FEReaderHelper.hpp"
#include    "../inc/FEWriterHelper.hpp"
#include    "../inc/FEObjectHelper.hpp"
#include    "../inc/FENodeHelper.hpp"
#include    "../inc/FEMeshLibrary.hpp"
#include    "../inc/FEBuffer.hpp"
#include    "../inc/FEFileBuffer.hpp"
#include    "../inc/FEGeometryLibrary.hpp"
#include    "../inc/FENotify.hpp"
#include    "../inc/material/FEMaterialLibrary.hpp"
#include    "../inc/graphic/FETexture.h"
#include    "../inc/image/FEImage.h"
#include    "graphic/FETextureHelper.hpp"
#include    "../inc/stream/FEXMLWriter.hpp"
#include    "../inc/stream/FEXMLReader.hpp"
#include    <cstring>
#include    <mutex>
#include    <algorithm>

namespace   FE
{
    /// <summary>
    /// 覆写基类:写入数据块长度、偏移与范围后写原始字节
    /// </summary>
    /// <param name="writer">输出写入器</param>
    /// <param name="chunk">数据块信息(本实现不使用)</param>
    /// <param name="version">文件版本</param>
    /// <param name="ctx">反序列化上下文</param>
    void    FEBuffer::serializeTraits(FEWriter& writer,FEChunkInf& ,uint version,FESerializeCtx& ctx) const
    {
        UNUSED(version);
        uint64  length  =   _cInfo._buffer.size();
        writer.write(length,                                FEWriter::Tag{ctx._hTag,    "length", "uint64",FEWriter::Tag::DD_ATTR});
        writer.write(_cInfo._offset,                        FEWriter::Tag{ctx._hTag,    "offset", "uint64",FEWriter::Tag::DD_ATTR});
        writer.write(_cInfo._range,                         FEWriter::Tag{ctx._hTag,    "range",  "uint64",FEWriter::Tag::DD_ATTR});
        writer.writeBuffer(_cInfo._buffer.data(),length,    FEWriter::Tag{ctx._hTag,    "data",   "buffer",FEWriter::Tag::DD_ELEMENT});
    }
    /// <summary>
    /// 覆写基类:读取长度、偏移与范围,并按长度读回原始字节
    /// </summary>
    /// <param name="reader">输入读取器</param>
    /// <param name="chunk">数据块信息(本实现不使用)</param>
    /// <param name="version">文件版本</param>
    /// <param name="ctx">反序列化上下文</param>
    void    FEBuffer::deserializeTraits(FEReader& reader,const FEChunkInf&,uint version,FESerializeCtx& ctx)
    {
        UNUSED(version);
        uint64  length      =   _cInfo._buffer.size();
        reader.read(length,                             FEWriter::Tag{ctx._hTag,    "length", "uint64",FEWriter::Tag::DD_ATTR});
        reader.read(_cInfo._offset,                     FEWriter::Tag{ctx._hTag,    "offset", "uint64",FEWriter::Tag::DD_ATTR});
        reader.read(_cInfo._range,                      FEWriter::Tag{ctx._hTag,    "range",  "uint64",FEWriter::Tag::DD_ATTR});
        _cInfo._buffer.resize(length);
        reader.readBuffer(_cInfo._buffer.data(),length, FEWriter::Tag{ctx._hTag,    "data",   "buffer",FEWriter::Tag::DD_ELEMENT});
    }

    /// <summary>
    /// 节点块标志位:控制哪些字段写入流,以及各长度字段的存储宽度
    /// </summary>
    struct  NodeChunkBit
    {
        union
        {
            struct
            {
                /// 是否写颜色 数据 = [0,0,0,255] 不写入
                uint16  _hasColor   :1;
                /// 是否有名字,0 没有 1,uint8,2:uint16,3:uint32,减少长度字段的内存占用
                uint16  _hasName    :2;
                /// 是否有子节点,0 没有 1,uint8,2:uint16,3:uint32,减少长度字段的内存占用
                uint16  _hasCom     :2;
                /// 是否写材质
                uint16  _hasMaterial:1;
                /// 是否写几何体
                uint16  _hasGeometry:1;
                /// 是否写位置 数据 = [0,0,0] 不写入
                uint16  _hasTrans   :1;
                /// 是否写缩放 数据 = [1,1,1] 不写入
                uint16  _hasScale   :1;
                /// 是否写旋转 数据 = [1,0,0,0] 不写入
                uint16  _hasRotate  :1;
                /// 如果0,说明classId == UUIDOF(FENode);
                /// 在读取node的时候用作判断是否需要 通过creator 创建,否则直接new FENode,提升性能
                uint16  _nodeBase   :1;
                /// 是否写累计欧拉角账本(可超过 ±180°);旧文件没有该位,读取时按四元数换算
                uint16  _hasEuler   :1;
                /// 是否写旋转轴心(父空间);旧文件没有该位,按未设置处理
                uint16  _hasCenter  :1;
            };
            uint16  _value;
        };
        /// <summary>
        /// 由块标志位还原各字段
        /// </summary>
        /// <param name="flag">数据块写入的标志位</param>
        NodeChunkBit(uint16 flag = 0)
        {
            _hasColor       =   flag>>0;
            _hasName        =   flag>>1;
            _hasCom         =   flag>>3;
            _hasMaterial    =   flag>>5;
            _hasGeometry    =   flag>>6;
            _hasTrans       =   flag>>7;
            _hasScale       =   flag>>8;
            _hasRotate      =   flag>>9;
            _nodeBase       =   flag>>10;
            _hasEuler       =   flag>>11;
            _hasCenter      =   flag>>12;
        }
    };

    /// <summary>
    /// 覆写基类:按块标志位写入节点变换、颜色、网格/材质/组件引用与子节点
    /// </summary>
    /// <param name="writer">输出写入器</param>
    /// <param name="chunk">数据块信息(写入标志位)</param>
    /// <param name="version">文件版本</param>
    /// <param name="ctx">反序列化上下文</param>
    void    FENode::serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const
    {
        NodeChunkBit    bits(chunk._flags);
        size_t  nName   =   _name.size();
        size_t  nCom    =   _coms.size();

        bits._nodeBase  =   classId() == UUIDOF(FENode) ? 1:0;

        if (nName == 0)             bits._hasName   =   0;
        else if (nName < MaxUint8)  bits._hasName   =   1;
        else if (nName < MaxUint16) bits._hasName   =   2;
        else if (nName < MaxUint32) bits._hasName   =   3;

        if (nCom == 0)              bits._hasCom    =   0;
        else if (nCom < MaxUint8)   bits._hasCom    =   1;
        else if (nCom < MaxUint16)  bits._hasCom    =   2;
        else if (nCom < MaxUint32)  bits._hasCom    =   3;

        bits._hasColor      =   (_color == Rgba8(0,0,0,255)) ? 0:1;
        /// 值为默认时不写入,减少体积
        bits._hasScale      =   _local._scale     ==  float3(1,1,1)  ? 0 : 1;
        bits._hasTrans      =   _local._position  ==  real3(0,0,0)   ? 0 : 1;
        bits._hasRotate     =   _local.rotation() ==  quatf(1,0,0,0) ? 0 : 1;
        /// 账本有效时一并保存,重开工程后累计圈数不丢(与四元数等价,渲染不受影响)
        bits._hasEuler      =   _local.eulerValid()                    ? 1 : 0;
        bits._hasCenter     =   hasRotationCenter()                    ? 1 : 0;
        bits._hasGeometry   =   _mesh       ? 1 : 0;
        bits._hasMaterial   =   _material   ? 1 : 0;

        /// !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
        /// 必须修改
        /// !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
        chunk._flags        =   bits._value;

        auto    nChild      =   _childs.size();
        if (nChild == 0)                chunk._hasChild =   0;
        else if (nChild < MaxUint8)     chunk._hasChild =   1;
        else if (nChild < MaxUint16)    chunk._hasChild =   2;
        else if (nChild < MaxUint32)    chunk._hasChild =   3;

        if (bits._hasScale )    writer.write(_local._scale,     FEWriter::Tag{ctx._hTag,"scaling",        "real3",FEWriter::Tag::DD_ATTR});
        if (bits._hasTrans )    writer.write(_local._position,  FEWriter::Tag{ctx._hTag,"translation",    "real3",FEWriter::Tag::DD_ATTR});
        if (bits._hasRotate )   writer.write(_local._rotation,  FEWriter::Tag{ctx._hTag,"rotation",       "quatf",FEWriter::Tag::DD_ATTR});
        if (bits._hasEuler  )   writer.write(_local._eulerDeg,  FEWriter::Tag{ctx._hTag,"euler",          "real3",FEWriter::Tag::DD_ATTR});
        if (bits._hasCenter )   writer.write(_rotationCenter,   FEWriter::Tag{ctx._hTag,"center",         "real3",FEWriter::Tag::DD_ATTR});
        if (bits._hasColor )    writer.write(_color,            FEWriter::Tag{ctx._hTag,"color",          "rgba8",FEWriter::Tag::DD_ATTR});
        /// 对象引用优先写成映射表索引:任一目标未登记时整块回落 16 字节 UUID
        bool    refOk   =   true;
        uint8   refCode =   0;
        uint32  meshIdx =   FESerializeCtx::InvalidIndex;
        uint32  matIdx  =   FESerializeCtx::InvalidIndex;
        auto    queryRef    =   [&](const FEUuid& id,uint32& index)
        {
            if (id == FEUuid::zero())
                return;
            index   =   ctx.objectIndex(id);
            if (index == FESerializeCtx::InvalidIndex)
            {
                refOk   =   false;
                return;
            }
            refCode =   std::max(refCode,FESerializeCtx::codeOfIndex(index));
        };
        queryRef(_mesh ? _mesh->objectId() : FEUuid::zero(),meshIdx);
        queryRef(_material ? _material->objectId() : FEUuid::zero(),matIdx);
        for (auto& var : _coms)
        {
            uint32  comIdx  =   FESerializeCtx::InvalidIndex;
            queryRef(var->objectId(),comIdx);
        }
        if (!refOk)
        {
            refCode =   0;
            meshIdx =   FESerializeCtx::InvalidIndex;
            matIdx  =   FESerializeCtx::InvalidIndex;
        }
        chunk._isObjectIndex    =   refCode;

        if (_mesh)
        {
            if (refCode == 0)   writer.write(_mesh->objectId(),        FEWriter::Tag{ctx._hTag,"mesh",      "ref",FEWriter::Tag::DD_ATTR});
            else                FESerializeCtx::writeIndex(writer,refCode,meshIdx);   ///< 二进制索引,XML跳过
        }
        if (_material)
        {
            if (refCode == 0)   writer.write(_material->objectId(),    FEWriter::Tag{ctx._hTag,"material",  "ref",FEWriter::Tag::DD_ATTR});
            else                FESerializeCtx::writeIndex(writer,refCode,matIdx);   ///< 二进制索引,XML跳过
        }

        /// 写入名称: 二进制按标志位宽度写"长度前缀 + 内容"(只写一次),
        /// 文本格式写带 Tag 的 name 字段, 两种格式的读取端都能对上
        if (writer.isBinary())
        {
            switch(bits._hasName)
            {
            case 1: writer.write<uint8>(_name); break;
            case 2: writer.write<uint16>(_name);break;
            case 3: writer.write<uint32>(_name);break;
            }
        }
        else
        {
            writer.write(_name, FEWriter::Tag{ctx._hTag,"name", "string",FEWriter::Tag::DD_ATTR});
        }
        /// 写入组件数量
        switch(bits._hasCom)
        {
        case 1: writer.write<uint8>(uint8(nCom),   FEWriter::Tag{ctx._hTag,"components.count","uint8", FEWriter::Tag::DD_ATTR}); break;
        case 2: writer.write<uint16>(uint16(nCom), FEWriter::Tag{ctx._hTag,"components.count","uint16",FEWriter::Tag::DD_ATTR}); break;
        case 3: writer.write<uint32>(uint32(nCom), FEWriter::Tag{ctx._hTag,"components.count","uint32",FEWriter::Tag::DD_ATTR}); break;
        }
        for (auto& var : _coms)
        {
            const   FEUuid  objectId    =   var->objectId();
            if (refCode == 0)   writer.write(objectId,                 FEWriter::Tag{ctx._hTag,"component", "ref",FEWriter::Tag::DD_ATTR});
            else                FESerializeCtx::writeIndex(writer,refCode,ctx.objectIndex(objectId));
        }
        /// 写入子节点数量: 文本格式据此知道要读几个嵌套对象
        switch(chunk._hasChild)
        {
        case 1: writer.write<uint8>(uint8(nChild),   FEWriter::Tag{ctx._hTag,"children.count","uint8", FEWriter::Tag::DD_ATTR}); break;
        case 2: writer.write<uint16>(uint16(nChild), FEWriter::Tag{ctx._hTag,"children.count","uint16",FEWriter::Tag::DD_ATTR}); break;
        case 3: writer.write<uint32>(uint32(nChild), FEWriter::Tag{ctx._hTag,"children.count","uint32",FEWriter::Tag::DD_ATTR}); break;
        }
        /// 子节点递归序列化: 二进制写成连续块, 文本格式写成当前对象节点下的嵌套对象节点
        for (size_t i = 0; i < nChild; i++)
        {
            _childs[i]->serialize(writer,version,ctx);
        }
    }
    /// <summary>
    /// 覆写基类:按块标志位还原节点变换、颜色、引用与子节点
    /// </summary>
    /// <param name="reader">输入读取器</param>
    /// <param name="chunk">数据块信息(读取标志位)</param>
    /// <param name="version">文件版本</param>
    /// <param name="ctx">反序列化上下文</param>
    void    FENode::deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx)
    {
        NodeChunkBit    bits(chunk._flags);
        OBJId           matId;
        OBJId           geoId;
        if (bits._hasScale )    reader.read(_local._scale,        FEWriter::Tag{ctx._hTag,"scaling",     "real3",FEWriter::Tag::DD_ATTR});
        if (bits._hasTrans )    reader.read(_local._position,     FEWriter::Tag{ctx._hTag,"translation", "real3",FEWriter::Tag::DD_ATTR});
        if (bits._hasRotate )   reader.read(_local._rotation,     FEWriter::Tag{ctx._hTag,"rotation", "quatf",FEWriter::Tag::DD_ATTR});
        if (bits._hasEuler  )
        {
            reader.read(_local._eulerDeg,                        FEWriter::Tag{ctx._hTag,"euler",    "real3",FEWriter::Tag::DD_ATTR});
            _local._eulerValid  =   true;
        }
        if (bits._hasCenter )
        {
            reader.read(_rotationCenter,                          FEWriter::Tag{ctx._hTag,"center",   "real3",FEWriter::Tag::DD_ATTR});
            flags().addFlag(FLAG_ROTATION_CENTER);
        }
        if (bits._hasColor)     reader.read(_color,              FEWriter::Tag{ctx._hTag,"color",    "rgba8",FEWriter::Tag::DD_ATTR});
        /// 统一处理前向引用:对象表里已存在就立即绑定,否则等所有对象读完再回填
        auto    resolveRef  =   [&ctx](const OBJId& id,auto binder)
        {
            Object  object  =   ctx.query(id,nullptr,FESerializeCtx::O_Query).first;
            if (object != nullptr)
            {
                binder(std::move(object));
                return;
            }
            ctx.bindLater(id,std::move(binder));
        };
        /// 按块头标识读取对象引用:0(以及文本格式)为完整 UUID,其余为映射表索引。
        /// 文本格式不使用映射表, 引用统一按字段属性写成 UUID
        auto    readRef =   [&](OBJId& objectId,const char* name)->bool
        {
            if (chunk._isObjectIndex == 0 || !reader.isBinary())
                return  reader.read(objectId,FEWriter::Tag{ctx._hTag,name,"ref",FEWriter::Tag::DD_ATTR}) == sizeof(objectId);
            objectId    =   ctx.objectIdOf(FESerializeCtx::readIndex(reader,chunk._isObjectIndex));
            return  objectId != FEUuid::zero();
        };
        /// 读几何体
        if (bits._hasGeometry)
        {
            OBJId   objectId;
            if (!readRef(objectId,"mesh"))
                LOG_ERR("FENode::deserialize/invalid mesh reference");
            resolveRef(objectId,[this](Object object)->bool
            {
                auto    mesh    =   object->cast<FEMesh>();
                if (mesh == nullptr)
                    return  false;
                _mesh           =   mesh;
                return  true;
            });
        }
        /// 读材质
        if (bits._hasMaterial)
        {
            OBJId   objectId;
            if (!readRef(objectId,"material"))
                LOG_ERR("FENode::deserialize/invalid material reference");
            resolveRef(objectId,[this](Object object)->bool
            {
                auto    material    =   object->cast<FEMaterial>();
                if (material == nullptr)
                    return  false;
                _material           =   material;
                return  true;
            });
        }
        /// 名称: 二进制按标志位宽度读长度前缀 + 内容, 文本格式直接取 name 字段
        const   FEWriter::Tag   nameTag{ctx._hTag,"name","string",FEWriter::Tag::DD_ATTR};
        switch(bits._hasName)
        {
        case 1: reader.read<uint8>(_name,   nameTag); break;
        case 2: reader.read<uint16>(_name,  nameTag); break;
        case 3: reader.read<uint32>(_name,  nameTag); break;
        }
        /// 读取组件
        uint    cnt =   0;
        switch(bits._hasCom)
        {
        case 1: cnt =   reader.readValue<uint8>( FEWriter::Tag{ctx._hTag,"components.count","uint8", FEWriter::Tag::DD_ATTR}); break;
        case 2: cnt =   reader.readValue<uint16>(FEWriter::Tag{ctx._hTag,"components.count","uint16",FEWriter::Tag::DD_ATTR}); break;
        case 3: cnt =   reader.readValue<uint32>(FEWriter::Tag{ctx._hTag,"components.count","uint32",FEWriter::Tag::DD_ATTR}); break;
        }
        for (uint i = 0; i < cnt; ++i)
        {
            OBJId   objectId;
            if (!readRef(objectId,"component"))
                LOG_ERR("FENode::deserialize/invalid component reference %u",i);
            resolveRef(objectId,[this](Object object)->bool
            {
                auto    com     =   object->cast<FEComponent>();
                if (com == nullptr)
                    return  false;
                addComponent(com);
                return  true;
            });
        }

        uint    childs  =   0;
        switch(chunk._hasChild)
        {
        case 1: childs  =   reader.readValue<uint8>( FEWriter::Tag{ctx._hTag,"children.count","uint8", FEWriter::Tag::DD_ATTR});  break;
        case 2: childs  =   reader.readValue<uint16>(FEWriter::Tag{ctx._hTag,"children.count","uint16",FEWriter::Tag::DD_ATTR});  break;
        case 3: childs  =   reader.readValue<uint32>(FEWriter::Tag{ctx._hTag,"children.count","uint32",FEWriter::Tag::DD_ATTR});  break;
        }
        _childs.reserve(childs);
        /// 文本格式: 子节点是当前对象节点下的嵌套对象元素, 统一走 readObject;
        /// 二进制: 需要先窥视块头判断是否为基类 FENode, 命中时直接 new 省掉创建器查询
        if (!reader.isBinary())
        {
            for (uint i = 0; i < childs; ++i)
            {
                Object  result  =   FEObjectHelper::readObject(_ctx,reader,version,ctx);
                if (result == nullptr)
                {
                    LOG_ERR("FENode::deserialize/child %u read failed,child dropped",i);
                    continue;
                }
                Node    child   =   result->as<FENode>();
                if (child == nullptr)
                {
                    LOG_ERR("FENode::deserialize/child %u is not a node,child dropped",i);
                    continue;
                }
                child->setParent(this);
                _childs.emplace_back(child);
            }
            return;
        }
        for (uint i = 0; i < childs; ++i)
        {
            FEChunkInf      chk         =   {};
            size_t          offStart    =   reader.tell();
            reader.read(chk);
            reader.seek(offStart);
            NodeChunkBit    chkBits(chk._flags);
            if (chkBits._nodeBase)
            {
                Node    node    =   new FENode(_ctx);
                node->setParent(this);
                node->deserialize(reader,version,ctx);
                _childs.emplace_back(node);
            }
            else
            {
                Object  result  =   FEObjectHelper::readObject(_ctx,reader,version,ctx);
                if (result == nullptr)
                {
                    LOG_ERR("FENode::deserialize/child %u read failed,child dropped",i);
                    continue;
                }
                Node    child   =   result->as<FENode>();
                if (child == nullptr)
                {
                    LOG_ERR("FENode::deserialize/child %u is not a node,child dropped",i);
                    continue;
                }
                _childs.emplace_back(child);
            }
        }
    }

    /// <summary>
    /// 网格块标志位:图元与缓冲数量的存储宽度、是否为参数化几何体、是否附带内容指纹
    /// </summary>
    struct  MeshChunkBit
    {
        union
        {
            struct
            {
                /// 是否有Primitive, 0 没有 1,uint8,2:uint16,3:uint32,减少长度字段的内存占用
                uint16  _hasPrimitive   :2;
                /// 是否有meshBuffer,0 没有 1,uint8,2:uint16,3:uint32,减少长度字段的内存占用
                uint16  _hasBuffer      :2;
                /// 是否绑定参数化几何体,1时只写几何体id与属性组合,顶点数据由加载时重建
                uint16  _hasGeometry    :1;
                /// 块尾是否附带 16 字节内容指纹,1 时读取端按该位读回指纹
                uint16  _hasFingerprint :1;
            };
            uint16  _value;
        };
        /// <summary>
        /// 由块标志位还原各字段
        /// </summary>
        /// <param name="flags">数据块写入的标志位</param>
        MeshChunkBit(uint16 flags = 0)
        {
            /// 只取已知标志位:旧文件高位是写端未初始化的残留,必须清零后再回写
            _value          =   0;
            _hasPrimitive   =   (flags>>0) & 0x3;
            _hasBuffer      =   (flags>>2) & 0x3;
            _hasGeometry    =   (flags>>4) & 0x1;
            _hasFingerprint =   (flags>>5) & 0x1;
        }
    };
    /// <summary>
    /// 覆写基类:写入图元、顶点缓冲或参数化几何体,块尾附带内容指纹
    /// </summary>
    /// <param name="writer">输出写入器</param>
    /// <param name="chk">数据块信息(写入标志位)</param>
    /// <param name="version">文件版本</param>
    /// <param name="ctx">反序列化上下文</param>
    void    FEMesh::serializeTraits(FEWriter& writer,FEChunkInf& chk,uint version,FESerializeCtx& ctx) const
    {
        MeshChunkBit    bits(chk._flags);

        size_t  nPri    =   _primitives.size();

        if (nPri == 0)              bits._hasPrimitive  =   0;
        else if (nPri < MaxUint8)   bits._hasPrimitive  =   1;
        else if (nPri < MaxUint16)  bits._hasPrimitive  =   1;
        else if (nPri < MaxUint32)  bits._hasPrimitive  =   2;

        size_t  nBuf    =   _buffers.size();
        if (nBuf == 0)              bits._hasBuffer     =   0;
        else if (nBuf < MaxUint8)   bits._hasBuffer     =   1;
        else if (nBuf < MaxUint16)  bits._hasBuffer     =   1;
        else if (nBuf < MaxUint32)  bits._hasBuffer     =   2;

        /// 参数化mesh只记录几何体与属性组合,顶点数据加载时重建
        bits._hasGeometry   =   _geometry != nullptr ? 1 : 0;
        if (bits._hasGeometry)
        {
            bits._hasPrimitive  =   0;
            bits._hasBuffer     =   0;
        }
        /// 内容指纹:参数化网格由几何体参数在加载时重建,不落盘指纹,
        /// 避免重建结果与写端不一致时被误判为同一网格
        const   FEMd5Key    key =   bits._hasGeometry ? FEMd5Key() : fingerprint();
        bits._hasFingerprint    =   key.isNull() ? 0 : 1;

        /// !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
        /// 必须修改
        /// !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
        chk._flags          =   bits._value;

        if (bits._hasPrimitive)
        {
            switch(bits._hasPrimitive)
            {
            case 1: writer.write<uint8>(uint8(nPri),    FEWriter::Tag{ctx._hTag,"pri.count",  "uint8",FEWriter::Tag::DD_ATTR});  break;
            case 2: writer.write<uint16>(uint16(nPri),  FEWriter::Tag{ctx._hTag,"pri.count",  "uint16",FEWriter::Tag::DD_ATTR}); break;
            case 3: writer.write<uint32>(uint32(nPri),  FEWriter::Tag{ctx._hTag,"pri.count",  "uint32",FEWriter::Tag::DD_ATTR}); break;
            }

            for (const auto& var : _primitives)
            {
                var->serialize(writer,version,ctx);
            }
        }
        if (bits._hasBuffer)
        {
            switch(bits._hasBuffer)
            {
            case 1: writer.write<uint8>(uint8(nBuf),    FEWriter::Tag{ctx._hTag,"buffer.count",  "uint8",FEWriter::Tag::DD_ATTR});   break;
            case 2: writer.write<uint16>(uint16(nBuf),  FEWriter::Tag{ctx._hTag,"buffer.count",  "uint16",FEWriter::Tag::DD_ATTR});  break;
            case 3: writer.write<uint32>(uint32(nBuf),  FEWriter::Tag{ctx._hTag,"buffer.count",  "uint32",FEWriter::Tag::DD_ATTR});  break;
            }
            for (size_t i = 0; i < nBuf; i++)
            {
                const   auto&   var =   _buffers[i].attr();
                writer.write(var.slot(),    FEWriter::Tag{ctx._hTag,"attr.slot",  "FEInputSlot",FEWriter::Tag::DD_ATTR});
                writer.write(var.format(),  FEWriter::Tag{ctx._hTag,"attr.fmt",   "FEFormat",FEWriter::Tag::DD_ATTR});
                _buffers[i].buffer()->serialize(writer,version,ctx);
            }
        }
        if (bits._hasGeometry)
        {
            writer.write(_geometry->objectId(),         FEWriter::Tag{ctx._hTag,"geometry",   "ref",FEWriter::Tag::DD_ATTR});
            const   Attrs   attrs   =   inputs();
            writer.write<uint8>(uint8(attrs.size()),    FEWriter::Tag{ctx._hTag,"attr.count", "uint8",FEWriter::Tag::DD_ATTR});
            for (auto& var : attrs)
            {
                writer.write(var.slot(),    FEWriter::Tag{ctx._hTag,"attr.slot",  "FEInputSlot",FEWriter::Tag::DD_ATTR});
                writer.write(var.format(),  FEWriter::Tag{ctx._hTag,"attr.fmt",   "FEFormat",FEWriter::Tag::DD_ATTR});
            }
        }
        /// 内容指纹写在块的末尾,是否写入由块标志位标记:
        /// 参数化网格由几何体参数在加载时重建,不落盘指纹
        if (bits._hasFingerprint)
            writer.write(key,   FEWriter::Tag{ctx._hTag,"fingerprint",  "uuid",FEWriter::Tag::DD_ATTR});
    }
    /// <summary>
    /// 覆写基类:读取图元、顶点缓冲或参数化几何体,并按块标志位读回内容指纹
    /// </summary>
    /// <param name="reader">输入读取器</param>
    /// <param name="chk">数据块信息(读取标志位)</param>
    /// <param name="version">文件版本</param>
    /// <param name="ctx">反序列化上下文</param>
    void    FEMesh::deserializeTraits(FEReader& reader,const FEChunkInf& chk,uint version,FESerializeCtx& ctx)
    {
        MeshChunkBit    bits(chk._flags);

        _buffers.clear();
        _primitives.clear();
        _geometry       =   nullptr;
        _fingerprint    =   FEMd5Key();

        if (bits._hasPrimitive)
        {
            uint    cnt     =   0;
            switch(bits._hasPrimitive)
            {
            case 1: cnt     =   reader.readValue<uint8>( FEWriter::Tag{ctx._hTag,"pri.count","uint8", FEWriter::Tag::DD_ATTR}); break;
            case 2: cnt     =   reader.readValue<uint16>(FEWriter::Tag{ctx._hTag,"pri.count","uint16",FEWriter::Tag::DD_ATTR}); break;
            case 3: cnt     =   reader.readValue<uint32>(FEWriter::Tag{ctx._hTag,"pri.count","uint32",FEWriter::Tag::DD_ATTR}); break;
            }
            _primitives.reserve(cnt);
            for (uint i = 0; i < cnt; i++)
            {
                auto    ptr =   FEObjectHelper::readObject(_ctx,reader,version,ctx);
                if (ptr == nullptr)
                {
                    LOG_ERR("FEMesh::deserialize/primitive %u read failed,dropped",i);
                    continue;
                }
                auto    pri =   ptr->cast<FEPrimitive>();
                if (pri == nullptr)
                {
                    LOG_ERR("FEMesh::deserialize/primitive %u is not a primitive,dropped",i);
                    continue;
                }
                _primitives.push_back(pri);
            }
        }
        if (bits._hasBuffer)
        {
            uint    cnt     =   0;
            switch(bits._hasBuffer)
            {
            case 1: cnt     =   reader.readValue<uint8>( FEWriter::Tag{ctx._hTag,"buffer.count","uint8", FEWriter::Tag::DD_ATTR}); break;
            case 2: cnt     =   reader.readValue<uint16>(FEWriter::Tag{ctx._hTag,"buffer.count","uint16",FEWriter::Tag::DD_ATTR}); break;
            case 3: cnt     =   reader.readValue<uint32>(FEWriter::Tag{ctx._hTag,"buffer.count","uint32",FEWriter::Tag::DD_ATTR}); break;
            }
            _buffers.reserve(cnt);
            for (uint i = 0; i < cnt; i++)
            {
                /// 属性描述由 slot + format 两个字段组成, 文本格式按字段名分别读取。
                /// 两次读取必须分步执行: 同一表达式内的求值顺序未定义, 会导致字节序错位
                const   FEInputSlot slot =   reader.readValue<FEInputSlot>(FEWriter::Tag{ctx._hTag,"attr.slot","FEInputSlot",FEWriter::Tag::DD_ATTR});
                const   FEFormat    fmt  =   reader.readValue<FEFormat>(   FEWriter::Tag{ctx._hTag,"attr.fmt", "FEFormat",   FEWriter::Tag::DD_ATTR});
                const   FEAttribute attr(slot,fmt);
                auto        ptr     =   FEObjectHelper::readObject(_ctx,reader,version,ctx);
                if (ptr == nullptr)
                {
                    LOG_ERR("FEMesh::deserialize/buffer %u read failed,dropped",i);
                    continue;
                }
                auto        obj     =   ptr->cast<FEBuffer>();
                if (obj == nullptr)
                {
                    LOG_ERR("FEMesh::deserialize/buffer %u is not a buffer,dropped",i);
                    continue;
                }
                FEAttribyteBuffer   data(_ctx,obj,attr);
                _buffers.push_back(data);
            }
        }
        if (bits._hasGeometry)
        {
            FEUuid  uuid;
            reader.read(uuid, FEWriter::Tag{ctx._hTag,"geometry", "ref",FEWriter::Tag::DD_ATTR});
            uint8   attrCnt =   reader.readValue<uint8>(FEWriter::Tag{ctx._hTag,"attr.count","uint8",FEWriter::Tag::DD_ATTR});
            Attrs   inputs;
            inputs.reserve(attrCnt);
            for (uint8 i = 0; i < attrCnt; ++ i)
            {
                /// 分步读取, 避免同一表达式内的求值顺序不确定
                const   FEInputSlot slot =   reader.readValue<FEInputSlot>(FEWriter::Tag{ctx._hTag,"attr.slot","FEInputSlot",FEWriter::Tag::DD_ATTR});
                const   FEFormat    fmt  =   reader.readValue<FEFormat>(   FEWriter::Tag{ctx._hTag,"attr.fmt", "FEFormat",   FEWriter::Tag::DD_ATTR});
                inputs.push_back(FEAttribute(slot,fmt));
            }
            auto    buildFromGeometry   =   [this](FEGeometryParam* param,const Attrs& attrs)
            {
                Mesh    built   =   param->triangular(attrs);
                if (built == nullptr)
                    return  false;
                _primitives =   built->primitives();
                _buffers    =   built->buffers();
                _geometry   =   param;
                updateAabb();
                return  true;
            };
            auto            result  =   ctx.query(uuid,nullptr,FESerializeCtx::O_Query);
            FEGeometryParam* geo    =   result.first ? result.first->as<FEGeometryParam>() : nullptr;
            if (geo != nullptr)
            {
                buildFromGeometry(geo,inputs);
            }
            else
            {
                /// 几何体参数可能写在 mesh 之后(跨文件或旧格式):当前查不到时登记回填,
                /// 由读取器在所有对象读完、对象表完整后重建顶点数据
                ctx.bindLater(uuid,[buildFromGeometry,inputs](Object object)->bool
                {
                    auto*   param   =   object->as<FEGeometryParam>();
                    if (param == nullptr)
                        return  false;
                    /// 目标已找到,即使重建失败也不再重试
                    buildFromGeometry(param,inputs);
                    return  true;
                });
            }
        }
        if (!_buffers.empty())
        {
            updateAabb();
        }
        /// 块尾附带的 16 字节内容指纹:由块标志位决定是否存在
        if (bits._hasFingerprint)
            reader.read(_fingerprint,FEWriter::Tag{ctx._hTag,"fingerprint","uuid",FEWriter::Tag::DD_ATTR});
    }

    namespace
    {
        /// 材质贴图扩展魔数:标记后续为"来源对象引用"格式;
        /// v1 工程文件此处是 PBRTexParams._flags(uint),不会与这些值相同
        /// <summary>
        /// 魔数 "PBR2":只写来源对象 id(采样参数使用默认值)
        /// </summary>
        constexpr   uint32  kTexSlotMagicV2 =   0x32524250u;
        /// <summary>
        /// 魔数 "PBR3":来源对象 id + 采样参数(mag/min/address) + mip 策略
        /// </summary>
        constexpr   uint32  kTexSlotMagicV3 =   0x33524250u;
        /// <summary>
        /// 魔数 "PBR4":在 v3 之后追加管线变体前缀(如蒙皮网格的 "pbrSkin")
        /// </summary>
        constexpr   uint32  kTexSlotMagicV4 =   0x34524250u;
        /// <summary>
        /// 魔数 "PBR5":在 v4 基础上追加整块材质渲染状态(深度/模板/混合/填充等)
        /// </summary>
        constexpr   uint32  kTexSlotMagicV5 =   0x35524250u;
        /// <summary>
        /// 贴图槽位复用键:来源内容指纹 + 采样参数 + mip 策略。
        /// 内容指纹可用时按内容匹配(不同来源对象、相同字节也能复用);
        /// 无法判定内容时回退到来源对象 id
        /// </summary>
        struct  TexSlotKey
        {
            FEMd5Key    _content;
            FEUuid      _source;
            bool        _byContent     =   false;
            uint8       _magFilter     =   uint8(FILTER_LINEAR);
            uint8       _minFilter     =   uint8(FILTER_LINEAR);
            uint8       _addressMode   =   uint8(ADDRESS_REPEAT);
            uint16      _mips          =   0;
            /// <summary>
            /// 来源判定与采样参数全部一致才算同一槽位
            /// </summary>
            /// <param name="right">对比键</param>
            /// <returns>是否完全一致</returns>
            bool    operator == (const TexSlotKey& right) const
            {
                const   bool    sameSource  =   _byContent
                    ?   (right._byContent && _content == right._content)
                    :   (!right._byContent && _source == right._source);
                return  sameSource
                    &&  _magFilter    ==  right._magFilter
                    &&  _minFilter    ==  right._minFilter
                    &&  _addressMode  ==  right._addressMode
                    &&  _mips         ==  right._mips;
            }
        };
        /// <summary>
        /// TexSlotKey 的哈希:来源指纹/id 与采样参数位混合
        /// </summary>
        struct  TexSlotKeyHash
        {
            /// <summary>
            /// 计算槽位键哈希
            /// </summary>
            /// <param name="key">槽位键</param>
            /// <returns>哈希值</returns>
            size_t  operator()(const TexSlotKey& key) const noexcept
            {
                size_t  h   =   key._byContent
                    ?   std::hash<FEMd5Key>()(key._content)
                    :   std::hash<FEUuid>()(key._source);
                h   ^=  (size_t(key._magFilter)   << 1)
                     ^  (size_t(key._minFilter)   << 9)
                     ^  (size_t(key._addressMode) << 17)
                     ^  (size_t(key._mips)        << 25);
                return  h;
            }
        };
        /// <summary>
        /// 槽位键到纹理实例的映射表
        /// </summary>
        using   TexSlotMap      =   std::unordered_map<TexSlotKey,TexPtr,TexSlotKeyHash>;
        /// <summary>
        /// 来源对象 id 到内容指纹的映射表
        /// </summary>
        using   TexSourceMap    =   std::unordered_map<FEUuid,FEMd5Key>;
        /// <summary>
        /// 纹理创建回调:按来源对象创建纹理
        /// </summary>
        using   TextureCreator  =   std::function<TexPtr(const Object&)>;
        /// <summary>
        /// 纹理槽位应用回调:把纹理绑定到材质槽位,nullptr 表示默认纹理
        /// </summary>
        using   TextureApply    =   std::function<void(TexPtr)>;
        /// <summary>
        /// 一次读取内的纹理实例表,挂在 FESerializeCtx 上随读取过程共享
        /// </summary>
        struct  TexSlotCache : public DeserializeTextureCache
        {
            /// <summary>
            /// 槽位键 → 已创建纹理
            /// </summary>
            TexSlotMap      _textures;
            /// <summary>
            /// 来源对象 id → 内容指纹缓存,同一来源只计算一次
            /// </summary>
            TexSourceMap    _sources;
            /// <summary>
            /// 保护槽位表与来源指纹表的互斥量,允许多个线程共享同一次读取的缓存
            /// </summary>
            std::mutex      _mutex;
            /// <summary>
            /// 取来源内容指纹:同一来源对象在本次读取中只做一次 MD5。
            /// 指纹计算在锁外进行,登记时若其他线程已写入则复用已有结果
            /// </summary>
            /// <param name="source">纹理来源对象</param>
            /// <returns>内容指纹,无法判定时为空键</returns>
            FEMd5Key    contentKey(const Object& source)
            {
                if (source == nullptr)
                    return  FEMd5Key();
                const   FEUuid  id  =   source->objectId();
                {
                    std::lock_guard<std::mutex> lock(_mutex);
                    auto    itr =   _sources.find(id);
                    if (itr != _sources.end())
                        return  itr->second;
                }
                const   FEMd5Key    key =   FETexture::sourceFingerprint(source);
                std::lock_guard<std::mutex> lock(_mutex);
                auto    res =   _sources.emplace(id,key);
                return  res.first->second;
            }
        };
        /// <summary>
        /// 取得当前读取上下文的纹理实例表,首次使用时创建。
        /// 惰性创建用函数级互斥量保护,避免共享上下文时重复分配
        /// </summary>
        /// <param name="ctx">反序列化上下文</param>
        /// <returns>纹理实例表引用</returns>
        TexSlotCache&   texSlotCache(FESerializeCtx& ctx)
        {
            static  std::mutex  mutex;
            std::lock_guard<std::mutex> lock(mutex);
            if (!ctx._textureCache)
                ctx._textureCache   =   new TexSlotCache();
            return  static_cast<TexSlotCache&>(*ctx._textureCache.get());
        }
        /// <summary>
        /// 组装贴图槽位复用键
        /// </summary>
        /// <param name="content">来源内容指纹,空表示不可判定</param>
        /// <param name="sourceId">来源对象 id(内容不可判定时的兜底键)</param>
        /// <param name="magFilter">放大过滤</param>
        /// <param name="minFilter">缩小过滤</param>
        /// <param name="addressMode">寻址模式</param>
        /// <param name="mips">mip 策略</param>
        /// <returns>贴图槽位复用键</returns>
        TexSlotKey  makeTexSlotKey(   const FEMd5Key& content
                                  ,   const FEUuid& sourceId
                                  ,   FEFilter magFilter
                                  ,   FEFilter minFilter
                                  ,   FEAddressMode addressMode
                                  ,   uint mips)
        {
            TexSlotKey  key;
            key._content       =   content;
            key._byContent     =   !content.isNull();
            key._source        =   sourceId;
            key._magFilter     =   uint8(magFilter);
            key._minFilter     =   uint8(minFilter);
            key._addressMode   =   uint8(addressMode);
            key._mips          =   uint16(mips);
            return  key;
        }
        /// <summary>
        /// 在缓存中查找已存在的纹理
        /// </summary>
        /// <param name="cache">纹理实例表</param>
        /// <param name="key">槽位复用键</param>
        /// <returns>命中的纹理,未命中返回 nullptr</returns>
        TexPtr  findTexture(TexSlotCache& cache,const TexSlotKey& key)
        {
            std::lock_guard<std::mutex> lock(cache._mutex);
            auto            itr     =   cache._textures.find(key);
            return  itr != cache._textures.end() ? itr->second : nullptr;
        }
        /// <summary>
        /// 登记新纹理:并发下若已有同键纹理,返回先登记者并丢弃本次实例
        /// </summary>
        /// <param name="cache">纹理实例表</param>
        /// <param name="key">槽位复用键</param>
        /// <param name="texture">本次创建的纹理</param>
        /// <returns>缓存中的最终纹理</returns>
        TexPtr  storeTexture(TexSlotCache& cache,const TexSlotKey& key,const TexPtr& texture)
        {
            if (texture == nullptr)
                return  nullptr;
            std::lock_guard<std::mutex> lock(cache._mutex);
            auto            res     =   cache._textures.emplace(key,texture);
            return  res.first->second;
        }
        /// <summary>
        /// 按槽位键取纹理:命中直接复用,未命中才调用 create 创建并登记。
        /// 创建失败不写缓存,避免把失败结果固定下来
        /// </summary>
        /// <param name="ctx">反序列化上下文</param>
        /// <param name="sourceId">来源对象 id(内容不可判定时的兜底键)</param>
        /// <param name="magFilter">放大过滤</param>
        /// <param name="minFilter">缩小过滤</param>
        /// <param name="addressMode">寻址模式</param>
        /// <param name="mips">mip 策略</param>
        /// <param name="create">按来源对象创建纹理的函数</param>
        /// <param name="source">纹理来源对象</param>
        /// <returns>复用或新建的纹理,失败返回 nullptr</returns>
        TexPtr  acquireTexture(   FESerializeCtx& ctx
                              ,   const FEUuid& sourceId
                              ,   FEFilter magFilter
                              ,   FEFilter minFilter
                              ,   FEAddressMode addressMode
                              ,   uint mips
                              ,   const TextureCreator& create
                              ,   const Object& source)
        {
            TexSlotCache&   cache   =   texSlotCache(ctx);
            const   FEMd5Key    content =   cache.contentKey(source);
            const   TexSlotKey  key     =   makeTexSlotKey(content,sourceId,magFilter,minFilter,addressMode,mips);
            if (TexPtr texture = findTexture(cache,key))
                return  texture;
            return  storeTexture(cache,key,create(source));
        }
        /// <summary>
        /// V1 内嵌像素内容指纹:布局参数与像素字节一起哈希,
        /// 保证同内容的不同材质槽位复用同一纹理
        /// </summary>
        /// <param name="width">像素宽</param>
        /// <param name="height">像素高</param>
        /// <param name="format">像素格式</param>
        /// <param name="mips">mip 级数</param>
        /// <param name="cube">是否 cubemap(1 表示 6 层)</param>
        /// <param name="pixels">紧密排布的像素字节</param>
        /// <returns>内容指纹</returns>
        FEMd5Key    v1ContentKey(   uint32 width
                                ,   uint32 height
                                ,   FEFormat format
                                ,   uint32 mips
                                ,   uint8 cube
                                ,   const uint8s& pixels)
        {
            FEMD5   md5;
            md5.init();
            md5.update(&width,  unsigned(sizeof(width)));
            md5.update(&height, unsigned(sizeof(height)));
            md5.update(&format, unsigned(sizeof(format)));
            md5.update(&mips,   unsigned(sizeof(mips)));
            md5.update(&cube,   unsigned(sizeof(cube)));
            md5.update64(pixels.data(),pixels.size());
            md5.finalize();
            return  md5.getKey();
        }
        /// <summary>
        /// 写一个贴图槽位:1 表示后面跟随来源对象 id(FEFileBuffer 压缩字节 / FEImage)
        /// 与采样参数;0 表示该槽位使用默认纹理,无需写入任何数据。
        /// mips:0/1..255,1 表示不使用 mipmap,其余为实际级数
        /// </summary>
        /// <param name="writer">对象数据写入器</param>
        /// <param name="tex">贴图实例,为空表示该槽位使用默认纹理</param>
        /// <param name="handle">所属材质对象节点句柄</param>
        /// <param name="name">槽位名,文本格式下作为子节点名</param>
        void    writeTextureSlot(FEWriter& writer,const TexPtr& tex,FEWriter::HTag handle,const char* name)
        {
            const   Object  source  =   (tex != nullptr) ? tex->source() : Object();
            /// 每个槽位单独一个子节点: 文本格式下六组同名字段不会互相覆盖
            const   auto    hTag    =   writer.beginTag(FEWriter::Tag{handle,name,"texture",FEWriter::Tag::DD_ATTR});
            writer.write(uint8(source != nullptr ? 1 : 0), FEWriter::Tag{hTag,"present","uint8",FEWriter::Tag::DD_ATTR});
            if (source == nullptr)
            {
                writer.endTag(hTag);
                return;
            }
            writer.write(source->objectId(),                FEWriter::Tag{hTag,"source","ref",   FEWriter::Tag::DD_ATTR});
            const auto& ci  =   tex->cInfo();
            writer.write(uint8(ci._magFilter),               FEWriter::Tag{hTag,"mag",   "uint8",FEWriter::Tag::DD_ATTR});
            writer.write(uint8(ci._minFilter),               FEWriter::Tag{hTag,"min",   "uint8",FEWriter::Tag::DD_ATTR});
            writer.write(uint8(ci._addressMode),             FEWriter::Tag{hTag,"address","uint8",FEWriter::Tag::DD_ATTR});
            writer.write(uint8(ci._mips > 0 && ci._mips < 256 ? ci._mips : 1),
                                                             FEWriter::Tag{hTag,"mips",  "uint8",FEWriter::Tag::DD_ATTR});
            writer.endTag(hTag);
        }
        /// <summary>
        /// 读取一个贴图槽位:按来源对象 id/内容指纹查询并重建纹理,再通过 apply 应用到槽位;
        /// 来源对象可能写在材质之后(跨文件或旧格式),当前查不到时登记回填,
        /// 由读取器读完所有对象后重建并应用到同一槽位。
        /// apply 收到 nullptr 表示该槽位使用默认纹理。
        /// hasParams 为 false 时是 PBR2 旧格式(无采样参数),按默认值重建
        /// </summary>
        /// <param name="reader">对象数据读取器</param>
        /// <param name="feCtx">引擎上下文</param>
        /// <param name="ctx">反序列化上下文</param>
        /// <param name="hasParams">是否带采样参数(PBR2 旧格式为 false)</param>
        /// <param name="apply">纹理应用回调,nullptr 表示应用默认纹理</param>
        /// <param name="handle">所属材质对象节点句柄</param>
        /// <param name="name">槽位名,与写入端一致</param>
        void    readTextureSlot(   FEReader& reader
                               ,   FEContext& feCtx
                               ,   FESerializeCtx& ctx
                               ,   bool hasParams
                               ,   const TextureApply& apply
                               ,   FEWriter::HTag handle
                               ,   const char* name)
        {
            /// 文本格式: 每个槽位是一个独立子节点, 缺失即视为使用默认纹理
            FEWriter::HTag  hTag    =   handle;
            if (!reader.isBinary())
            {
                hTag    =   reader.beginTag(FEWriter::Tag{handle,name,"texture",FEWriter::Tag::DD_ATTR});
                if (hTag == nullptr)
                {
                    apply(nullptr);
                    return;
                }
            }
            uint8   present =   0;
            reader.read(present, FEWriter::Tag{hTag,"present","uint8",FEWriter::Tag::DD_ATTR});
            if (present == 0)
            {
                if (!reader.isBinary())
                    reader.endTag(hTag);
                apply(nullptr);
                return;
            }
            FEUuid  id;
            reader.read(id, FEWriter::Tag{hTag,"source","ref",FEWriter::Tag::DD_ATTR});

            FEFilter        magFilter   =   FILTER_LINEAR;
            FEFilter        minFilter   =   FILTER_LINEAR;
            FEAddressMode   addressMode =   ADDRESS_REPEAT;
            uint            mips        =   0;
            if (hasParams)
            {
                const   uint8   mag     =   reader.readValue<uint8>(FEWriter::Tag{hTag,"mag",    "uint8",FEWriter::Tag::DD_ATTR});
                const   uint8   min     =   reader.readValue<uint8>(FEWriter::Tag{hTag,"min",    "uint8",FEWriter::Tag::DD_ATTR});
                const   uint8   addr    =   reader.readValue<uint8>(FEWriter::Tag{hTag,"address","uint8",FEWriter::Tag::DD_ATTR});
                const   uint8   mip     =   reader.readValue<uint8>(FEWriter::Tag{hTag,"mips",   "uint8",FEWriter::Tag::DD_ATTR});
                magFilter   =   (mag == uint8(FILTER_NEAREST)) ? FILTER_NEAREST : FILTER_LINEAR;
                minFilter   =   (min == uint8(FILTER_NEAREST)) ? FILTER_NEAREST : FILTER_LINEAR;
                addressMode =   (addr <= uint8(ADDRESS_CLAMP_TO_BORDER)) ? FEAddressMode(addr) : ADDRESS_REPEAT;
                mips        =   mip;
            }
            /// 字段已读完, 先退出槽位节点再做纹理解析(回填阶段不再持有 DOM 上下文)
            if (!reader.isBinary())
                reader.endTag(hTag);

            FEContext*  pCtx    =   &feCtx;
            auto        create  =   [pCtx,magFilter,minFilter,addressMode,mips](const Object& source)
            {
                return  FETextureHelper::createFromSource(*pCtx,source,magFilter,minFilter,addressMode,mips);
            };
            /// 同一来源内容 + 相同采样参数在本次读取中只解码/上传一次
            Object  source  =   ctx.query(id,nullptr,FESerializeCtx::O_Query).first;
            if (source != nullptr)
            {
                apply(acquireTexture(ctx,id,magFilter,minFilter,addressMode,mips,create,source));
                return;
            }
            /// 来源对象可能写在材质之后(跨文件或旧格式):登记回填,读完所有对象后重建
            ctx.bindLater(id,[create,apply,&ctx,id,magFilter,minFilter,addressMode,mips](Object object)->bool
            {
                if (object->cast<FEFileBuffer>() == nullptr && object->cast<FEImage>() == nullptr)
                    return  false;
                /// 目标已找到,即使重建失败也不再重试
                apply(acquireTexture(ctx,id,magFilter,minFilter,addressMode,mips,create,object));
                return  true;
            });
        }
        /// <summary>
        /// v1 兼容:紧随存在标记的是创建信息 + 完整 mip 链原始像素(无来源对象)。
        /// 按同一布局重建 CPU 图像作为新来源,保证再次保存时不丢贴图
        /// </summary>
        TexPtr  readTextureSlotV1(FEReader& reader,FEContext& feCtx,FESerializeCtx& ctx)
        {
            uint8   present =   0;
            reader.read(present);
            if (present == 0)
                return  nullptr;

            uint32          width   =   0;
            uint32          height  =   0;
            FEFormat        format  =   FMT_NONE;
            uint32          mips    =   1;
            uint8           cube    =   0;
            FEFilter        magFilter   =   FILTER_LINEAR;
            FEFilter        minFilter   =   FILTER_LINEAR;
            FEAddressMode   addressMode =   ADDRESS_REPEAT;
            uint64          nByte   =   0;
            reader.read(width);
            reader.read(height);
            reader.read(format);
            reader.read(mips);
            reader.read(cube);
            reader.read(magFilter);
            reader.read(minFilter);
            reader.read(addressMode);
            reader.read(nByte);
            uint8s  pixels;
            pixels.resize(size_t(nByte));
            if (nByte > 0)
                reader.readBuffer(pixels.data(),nByte);

            const   uint32  pixelByte   =   FEFormatHelper::sizeOf(format);
            if (pixelByte == 0 || width == 0 || height == 0)
                return  nullptr;

            /// 先按像素内容指纹查缓存,命中时跳过图像分配与上传
            const   FEMd5Key    content =   v1ContentKey(width,height,format,mips,cube,pixels);
            const   TexSlotKey  key     =   makeTexSlotKey(content,FEUuid(),magFilter,minFilter,addressMode,mips);
            TexSlotCache&       cache   =   texSlotCache(ctx);
            if (TexPtr cached = findTexture(cache,key))
                return  cached;

            ImagePtr    image   =   new FEImage(feCtx);
            FEImage::CreateInfo     ci;
            ci._extent  =   uint3(width,height,1);
            ci._format  =   format;
            ci._layers  =   uint16(cube ? 6 : 1);
            ci._levels  =   uint16(mips ? mips : 1);
            ci._align   =   4;
            if (!image->create(ci))
                return  nullptr;

            /// 层主序、层内 mip 顺序,逐 mip 逐行拷贝到按 _align 对齐的图像行
            size_t  offset  =   0;
            for (uint16 l = 0; l < ci._layers; ++l)
            {
                for (uint16 m = 0; m < ci._levels; ++m)
                {
                    const   uint32  lw      =   (width >> m) ? (width >> m) : 1;
                    const   uint32  lh      =   (height >> m) ? (height >> m) : 1;
                    const   size_t  rowByte =   size_t(lw) * pixelByte;
                    auto            plane   =   image->plane(m,l);
                    for (uint32 y = 0; y < lh && offset + rowByte <= pixels.size(); ++y)
                    {
                        memcpy(plane.dataOffset<uint8>(y,0),pixels.data() + offset,rowByte);
                        offset  +=  rowByte;
                    }
                }
            }

            TexPtr  tex =   FETextureHelper::create(feCtx,*image,magFilter,minFilter,addressMode);
            if (tex != nullptr)
                tex->setSource(Object(image.get()));
            return  storeTexture(cache,key,tex);
        }
    }

    /// <summary>
    /// 覆写基类:写入 PBR 标量、贴图参数、管线变体、渲染状态与各贴图槽位
    /// </summary>
    /// <param name="writer">输出写入器</param>
    /// <param name="chunk">数据块信息(写入标志位)</param>
    /// <param name="version">文件版本</param>
    /// <param name="ctx">反序列化上下文</param>
    void    FEMaterialPBR::serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const
    {
        UNUSED(version);
        writer.write(_pbr._value._emissive,        FEWriter::Tag{ctx._hTag,"emissive",      "real3",FEWriter::Tag::DD_ATTR});
        writer.write(_pbr._value._diffuse,         FEWriter::Tag{ctx._hTag,"diffuse",       "real3",FEWriter::Tag::DD_ATTR});
        writer.write(_pbr._value._spacular,        FEWriter::Tag{ctx._hTag,"specular",      "real3",FEWriter::Tag::DD_ATTR});
        writer.write(_pbr._value._roughness,       FEWriter::Tag{ctx._hTag,"roughness",     "float",FEWriter::Tag::DD_ATTR});
        writer.write(_pbr._value._metallic,        FEWriter::Tag{ctx._hTag,"metallic",      "float",FEWriter::Tag::DD_ATTR});
        writer.write(_pbr._value._transmission,    FEWriter::Tag{ctx._hTag,"transmission",  "float",FEWriter::Tag::DD_ATTR});
        writer.write(_pbr._value._iri,             FEWriter::Tag{ctx._hTag,"iri",           "float",FEWriter::Tag::DD_ATTR});
        writer.write(_pbr._value._clearcoat,       FEWriter::Tag{ctx._hTag,"clearcoat",     "float",FEWriter::Tag::DD_ATTR});
        writer.write(_pbr._value._volume,          FEWriter::Tag{ctx._hTag,"volume",        "float",FEWriter::Tag::DD_ATTR});

        /// 贴图扩展标记:bit12 清 0 表示后续写入了贴图参数与各槽位像素。
        /// 旧文件该位保持默认 1,读取时直接跳过,保证向后兼容
        FEChunkBits bits(chunk._flags);
        bits._bit12     =   0;
        chunk._flags    =   bits._value;

        /// 贴图参数(normalScale/AO 强度/自发光强度/KHR 扩展/UV 变换)与管线变体,
        /// 前面写魔数标记"来源对象引用"格式(来源对象由 queryDepends 提供,已先写入文件)
        /// 魔数带 Tag: 文本格式据此判定贴图块的布局版本, 二进制字节不变
        writer.write(kTexSlotMagicV5,  FEWriter::Tag{ctx._hTag,"texFormat", "uint32",FEWriter::Tag::DD_ATTR});
        /// 贴图参数是紧凑结构体, 文本格式整块按 base64 保存(字段多, 逐字段展开收益低)
        writer.write(_texParams._value,FEWriter::Tag{ctx._hTag,"texParams", "base64",FEWriter::Tag::DD_ATTR});
        writer.write(uint8(_doubleSided ? 1 : 0),  FEWriter::Tag{ctx._hTag,"doubleSided",  "uint8",FEWriter::Tag::DD_ATTR});
        writer.write(uint8(_alphaBlend ? 1 : 0),   FEWriter::Tag{ctx._hTag,"alphaBlend",   "uint8",FEWriter::Tag::DD_ATTR});
        /// 管线变体前缀(基础部分,不含 2s/Blend 后缀)。
        /// 蒙皮网格由 glTF 加载器分配 "pbrSkin",该状态必须随材质往返,
        /// 否则重新打开工程后蒙皮网格会退回普通管线,顶点不再被 GPU 蒙皮
        writer.write(_pipelinePrefix, FEWriter::Tag{ctx._hTag,"pipelinePrefix", "string",FEWriter::Tag::DD_ATTR});
        /// 材质级渲染状态整块写入:v4 及更早文件没有该块,读取时保持全继承
        writer.write(_renderState, FEWriter::Tag{ctx._hTag,"renderState","base64",FEWriter::Tag::DD_ATTR});

        /// 六个可编辑贴图槽位:baseColor / metallicRoughness / normal / AO / emissive / 虹彩厚度
        writeTextureSlot(writer,_baseColorMap,     ctx._hTag,"baseColor");
        writeTextureSlot(writer,_mrMap,            ctx._hTag,"metallicRoughness");
        writeTextureSlot(writer,_normalMap,        ctx._hTag,"normal");
        writeTextureSlot(writer,_occlusionMap,     ctx._hTag,"occlusion");
        writeTextureSlot(writer,_emissiveMap,      ctx._hTag,"emissive");
        writeTextureSlot(writer,_iriThicknessMap,  ctx._hTag,"iriThickness");
    }
    /// <summary>
    /// 覆写基类:还原 PBR 标量、贴图参数、管线变体、渲染状态与各贴图槽位,
    /// 同时兼容 v1 内嵌像素格式
    /// </summary>
    /// <param name="reader">输入读取器</param>
    /// <param name="chunk">数据块信息(读取标志位)</param>
    /// <param name="version">文件版本</param>
    /// <param name="ctx">反序列化上下文</param>
    void    FEMaterialPBR::deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx)
    {
        UNUSED(version);
        reader.read(_pbr._value._emissive,        FEWriter::Tag{ctx._hTag,"emissive",      "real3",FEWriter::Tag::DD_ATTR});
        reader.read(_pbr._value._diffuse,         FEWriter::Tag{ctx._hTag,"diffuse",       "real3",FEWriter::Tag::DD_ATTR});
        reader.read(_pbr._value._spacular,        FEWriter::Tag{ctx._hTag,"specular",      "real3",FEWriter::Tag::DD_ATTR});
        reader.read(_pbr._value._roughness,       FEWriter::Tag{ctx._hTag,"roughness",     "float",FEWriter::Tag::DD_ATTR});
        reader.read(_pbr._value._metallic,        FEWriter::Tag{ctx._hTag,"metallic",      "float",FEWriter::Tag::DD_ATTR});
        reader.read(_pbr._value._transmission,    FEWriter::Tag{ctx._hTag,"transmission",  "float",FEWriter::Tag::DD_ATTR});
        reader.read(_pbr._value._iri,             FEWriter::Tag{ctx._hTag,"iri",           "float",FEWriter::Tag::DD_ATTR});
        reader.read(_pbr._value._clearcoat,       FEWriter::Tag{ctx._hTag,"clearcoat",     "float",FEWriter::Tag::DD_ATTR});
        reader.read(_pbr._value._volume,          FEWriter::Tag{ctx._hTag,"volume",        "float",FEWriter::Tag::DD_ATTR});

        _pbr.update();

        /// 旧工程文件没有贴图扩展:bit12 为 1 时直接返回,只恢复标量参数
        const   FEChunkBits bits(chunk._flags);
        if (bits._bit12 != 0)
            return;

        /// v2 以魔数开头(其后为参数与来源对象 id);
        /// v1 此处是 PBRTexParams._flags,把已读出的 4 字节当作首字段并补齐其余字节
        uint32  magic   =   0;
        reader.read(magic, FEWriter::Tag{ctx._hTag,"texFormat","uint32",FEWriter::Tag::DD_ATTR});
        /// v4=来源引用+采样参数+管线变体;v3=来源引用+采样参数;
        /// v2=来源引用(默认采样);否则为 v1 内嵌像素
        const   bool    v5      =   (magic == kTexSlotMagicV5);
        const   bool    v4      =   (magic == kTexSlotMagicV4) || v5;
        const   bool    v3      =   (magic == kTexSlotMagicV3) || v4;
        const   bool    v2      =   (magic == kTexSlotMagicV2);
        const   bool    refFmt  =   (v3 || v2);
        if (refFmt)
        {
            reader.read(_texParams._value, FEWriter::Tag{ctx._hTag,"texParams","base64",FEWriter::Tag::DD_ATTR});
        }
        else
        {
            _texParams._value._flags    =   magic;
            reader.readBuffer(reinterpret_cast<uint8*>(&_texParams._value) + sizeof(uint),
                              sizeof(PBRTexParams) - sizeof(uint));
        }

        uint8   sided   =   0;
        uint8   blend   =   0;
        reader.read(sided,       FEWriter::Tag{ctx._hTag,"doubleSided",  "uint8",FEWriter::Tag::DD_ATTR});
        reader.read(blend,       FEWriter::Tag{ctx._hTag,"alphaBlend",   "uint8",FEWriter::Tag::DD_ATTR});

        /// v4 起保存管线变体前缀(蒙皮网格为 "pbrSkin"),旧文件保持默认 pbr
        String  pipelinePrefix;
        if (v4)
            reader.read(pipelinePrefix, FEWriter::Tag{ctx._hTag,"pipelinePrefix", "string",FEWriter::Tag::DD_ATTR});
        /// v5 追加材质渲染状态整块(深度/模板/混合/填充等)
        if (v5)
            reader.read(_renderState, FEWriter::Tag{ctx._hTag,"renderState","base64",FEWriter::Tag::DD_ATTR});

        if (refFmt)
        {
            readTextureSlot(reader,_ctx,ctx,v3,[this](TexPtr tex) { setBaseColorMap(tex); },          ctx._hTag,"baseColor");
            readTextureSlot(reader,_ctx,ctx,v3,[this](TexPtr tex) { setMetallicRoughnessMap(tex); },  ctx._hTag,"metallicRoughness");
            readTextureSlot(reader,_ctx,ctx,v3,[this](TexPtr tex) { setNormalMap(tex); },             ctx._hTag,"normal");
            readTextureSlot(reader,_ctx,ctx,v3,[this](TexPtr tex) { setOcclusionMap(tex); },          ctx._hTag,"occlusion");
            readTextureSlot(reader,_ctx,ctx,v3,[this](TexPtr tex) { setEmissiveMap(tex); },           ctx._hTag,"emissive");
            readTextureSlot(reader,_ctx,ctx,v3,[this](TexPtr tex) { setIriThicknessMap(tex); },       ctx._hTag,"iriThickness");
        }
        else
        {
            setBaseColorMap(readTextureSlotV1(reader,_ctx,ctx));
            setMetallicRoughnessMap(readTextureSlotV1(reader,_ctx,ctx));
            setNormalMap(readTextureSlotV1(reader,_ctx,ctx));
            setOcclusionMap(readTextureSlotV1(reader,_ctx,ctx));
            setEmissiveMap(readTextureSlotV1(reader,_ctx,ctx));
            setIriThicknessMap(readTextureSlotV1(reader,_ctx,ctx));
        }

        _texParams.update();
        /// 先恢复管线变体(会按新前缀重建管线),再叠加双面/混合后缀
        if (v4 && !pipelinePrefix.empty())
            setPipelinePrefix(pipelinePrefix);
        if (blend != 0)
            setAlphaBlend(true);
        if (sided != 0)
            setDoubleSided(true);
    }
}
