#include    "../../../../inc/fileFormat/model/fbx/FEFormatFBXWriter.hpp"
#include    "../../../../inc/animation/FEAnimation.hpp"
#include    "../../../../inc/animation/FEValueArrayObjects.hpp"
#include    "../../../../inc/mesh/FEDrawElementUint8.hpp"
#include    "../../../../inc/mesh/FEDrawElementUint16.hpp"
#include    "../../../../inc/mesh/FEDrawElementUint32.hpp"
#include    "../../../../inc/mesh/FEDrawArray.hpp"

#include    <cstring>
#include    <fstream>

namespace   FE
{
    namespace
    {
        /// <summary>
        /// FBX tick 每秒数
        /// </summary>
        constexpr double FbxTicksPerSecond  =   46186158000.0;

        /// <summary>
        /// 添加一个属性节点
        /// </summary>
        /// <param name="parent">父节点</param>
        /// <param name="name">节点名</param>
        /// <returns>新节点</returns>
        FEFbxNode&  child(FEFbxNode& parent,const char* name)
        {
            FEFbxNode   node;
            node._name  =   name;
            parent._children.push_back(std::move(node));
            return  parent._children.back();
        }

        /// <summary>
        /// 添加字符串属性节点
        /// </summary>
        /// <param name="parent">父节点</param>
        /// <param name="name">节点名</param>
        /// <param name="value">字符串值</param>
        void    stringNode(FEFbxNode& parent,const char* name,const String& value)
        {
            auto&   node    =   child(parent,name);
            node._properties.push_back(FEFbxProperty::fromString(value));
        }

        /// <summary>
        /// 添加 int64 标量节点
        /// </summary>
        /// <param name="parent">父节点</param>
        /// <param name="name">节点名</param>
        /// <param name="value">值</param>
        void    int64Node(FEFbxNode& parent,const char* name,int64 value)
        {
            auto&   node    =   child(parent,name);
            node._properties.push_back(FEFbxProperty::fromInt64(value));
        }

        /// <summary>
        /// 添加 int32 标量节点
        /// </summary>
        /// <param name="parent">父节点</param>
        /// <param name="name">节点名</param>
        /// <param name="value">值</param>
        void    int32Node(FEFbxNode& parent,const char* name,int32 value)
        {
            auto&   node    =   child(parent,name);
            node._properties.push_back(FEFbxProperty::fromInt32(value));
        }

        /// <summary>
        /// 添加 double 标量节点
        /// </summary>
        /// <param name="parent">父节点</param>
        /// <param name="name">节点名</param>
        /// <param name="value">值</param>
        void    doubleNode(FEFbxNode& parent,const char* name,double value)
        {
            auto&   node    =   child(parent,name);
            node._properties.push_back(FEFbxProperty::number(value));
        }

        /// <summary>
        /// 从 CPU 属性缓冲区读取 float 数据
        /// </summary>
        /// <param name="mesh">网格</param>
        /// <param name="slot">属性槽</param>
        /// <param name="components">分量数</param>
        /// <returns>double 值数组</returns>
        FEFbxDoubles    readFloatAttribute(const FEMesh& mesh,FEInputSlot slot,size_t components)
        {
            FEFbxDoubles    result;
            for (const auto& buffer : mesh.buffers())
            {
                if (buffer.attr().slot() != slot || buffer.length() == 0)
                    continue;
                const   size_t  count   =   buffer.length() / sizeof(float);
                const   auto*   values  =   reinterpret_cast<const float*>(buffer.data());
                result.reserve(count);
                for (size_t i = 0; i < count; ++i)
                    result.push_back(values[i]);
                if (components > 0 && count % components == 0)
                    return  result;
            }
            return  result;
        }

        /// <summary>
        /// 从 CPU 属性缓冲区读取 uint16 骨骼索引
        /// </summary>
        /// <param name="mesh">网格</param>
        /// <returns>索引数组,每顶点 4 个</returns>
        uint16s readJointIndices(const FEMesh& mesh)
        {
            for (const auto& buffer : mesh.buffers())
            {
                if (buffer.attr().slot() == IS_VERTEX_BONE_INDEX && buffer.length() > 0)
                {
                    const   auto*   values  =   reinterpret_cast<const uint16*>(buffer.data());
                    return  uint16s(values,values + buffer.length() / sizeof(uint16));
                }
            }
            return  {};
        }

        /// <summary>
        /// 读取第一个三角图元的索引
        /// </summary>
        /// <param name="mesh">网格</param>
        /// <returns>索引数组</returns>
        uints   readIndices(const FEMesh& mesh)
        {
            uints  result;
            for (auto& primitive : mesh.primitives())
            {
                if (primitive == nullptr)
                    continue;
                if (const auto* draw8 = dynamic_cast<const FEDrawElementUint8*>(primitive.get()))
                {
                    const   auto& indices =   draw8->index();
                    result.insert(result.end(),indices.begin(),indices.end());
                }
                else if (auto* draw = dynamic_cast<FEDrawElementUint32*>(const_cast<FEPrimitive*>(primitive.get())))
                {
                    const   auto& indices =   draw->index();
                    result.insert(result.end(),indices.begin(),indices.end());
                }
                else if (auto* draw16 = dynamic_cast<FEDrawElementUint16*>(const_cast<FEPrimitive*>(primitive.get())))
                {
                    const   auto& indices =   draw16->index();
                    result.insert(result.end(),indices.begin(),indices.end());
                }
            }
            return  result;
        }
    }

    /// <summary>
    /// 构建完整 FBX 文档并导出全部对象
    /// </summary>
    /// <param name="objects">待导出的场景对象</param>
    /// <param name="context">输出上下文</param>
    /// <returns>true 表示构建成功</returns>
    bool    FEFormatFBXWriter::buildDocument(const Objects& objects,ExportContext& context)
    {
        context._document._version  =   _version;
        context._document._roots.clear();
        context._document._roots.reserve(32 + objects.size() * 2);
        context._document._roots.push_back(FEFbxNode());
        auto&   header  =   context._document._roots.back();
        header._name    =   "FBXHeaderExtension";
        header._hasChildTerminator  =   true;
        auto&   headerVersion   =   child(header,"FBXHeaderVersion");
        headerVersion._properties.push_back(FEFbxProperty::fromInt32(1003));
        auto&   version =   child(header,"FBXVersion");
        version._properties.push_back(FEFbxProperty::fromInt32(int32(_version)));
        auto&   creator =   child(header,"Creator");
        creator._properties.push_back(FEFbxProperty::fromString("miniSoftRender self-developed FBX writer"));

        static constexpr uint8 kGenericFileId[16] =
        {
            0x28,0xb3,0x2a,0xeb,0xb6,0x24,0xcc,0xc2,
            0xbf,0xc8,0xb0,0x2a,0xa9,0x2b,0xfc,0xf1
        };
        auto&   fileId  =   context._document._roots.emplace_back();
        fileId._name    =   "FileId";
        fileId._properties.push_back(FEFbxProperty::fromRaw(uint8s(
            kGenericFileId,kGenericFileId + sizeof(kGenericFileId))));
        auto&   creation=   context._document._roots.emplace_back();
        creation._name  =   "CreationTime";
        creation._properties.push_back(FEFbxProperty::fromString("1970-01-01 10:00:00:000"));
        auto&   creatorRoot =   context._document._roots.emplace_back();
        creatorRoot._name   =   "Creator";
        creatorRoot._properties.push_back(FEFbxProperty::fromString("miniSoftRender self-developed FBX writer"));

        auto&   globals =   context._document._roots.emplace_back();
        globals._name   =   "GlobalSettings";
        globals._hasChildTerminator =   true;
        auto&   globalProps =   child(globals,"Properties70");
        auto    globalNumber    =   [&](const char* name,double value)
        {
            auto&   p   =   child(globalProps,"P");
            p._properties.push_back(FEFbxProperty::fromString(name));
            p._properties.push_back(FEFbxProperty::fromString("int"));
            p._properties.push_back(FEFbxProperty::fromString("Integer"));
            p._properties.push_back(FEFbxProperty::fromString(""));
            p._properties.push_back(FEFbxProperty::fromInt32(int32(value)));
        };
        auto    globalReal  =   [&](const char* name,double value)
        {
            auto&   p   =   child(globalProps,"P");
            p._properties.push_back(FEFbxProperty::fromString(name));
            p._properties.push_back(FEFbxProperty::fromString("double"));
            p._properties.push_back(FEFbxProperty::fromString("Number"));
            p._properties.push_back(FEFbxProperty::fromString(""));
            p._properties.push_back(FEFbxProperty::number(value));
        };
        globalNumber("UpAxis",2);
        globalNumber("UpAxisSign",1);
        globalNumber("FrontAxis",2);
        globalNumber("FrontAxisSign",1);
        globalNumber("CoordAxis",0);
        globalNumber("CoordAxisSign",1);
        globalReal("UnitScaleFactor",100.0);

        auto&   documents   =   context._document._roots.emplace_back();
        documents._name     =   "Documents";
        auto&   documentCount   =   child(documents,"Count");
        documentCount._properties.push_back(FEFbxProperty::fromInt32(1));
        auto&   document    =   child(documents,"Document");
        document._properties.push_back(FEFbxProperty::fromInt64(700000000));
        document._properties.push_back(FEFbxProperty::fromString("Scene"));
        document._properties.push_back(FEFbxProperty::fromString("Scene"));
        auto&   rootNode    =   child(document,"RootNode");
        rootNode._properties.push_back(FEFbxProperty::fromInt64(0));
        auto&   references  =   context._document._roots.emplace_back();
        references._name    =   "References";
        references._hasChildTerminator   =   true;
        auto&   definitions =   context._document._roots.emplace_back();
        definitions._name   =   "Definitions";

        context._objects    =   &context._document._roots.emplace_back();
        context._objects->_name =   "Objects";
        context._objects->_hasChildTerminator   =   true;
        context._connections=   &context._document._roots.emplace_back();
        context._connections->_name =   "Connections";
        context._connections->_hasChildTerminator   =   true;
        auto&   takes       =   context._document._roots.emplace_back();
        takes._name         =   "Takes";
        takes._hasChildTerminator   =   true;

        for (const auto& object : objects)
        {
            if (object == nullptr)
                continue;
            auto*   node    =   object->as<FENode>();
            if (node != nullptr)
                exportNode(context,const_cast<FENode*>(node->as<FENode>()));
        }

        auto&   definitionVersion   =   child(definitions,"Version");
        definitionVersion._properties.push_back(FEFbxProperty::fromInt32(100));
        auto&   definitionCount =   child(definitions,"Count");
        definitionCount._properties.push_back(FEFbxProperty::fromInt32(int32(context._objectCounts.size())));
        for (const auto& [type,count] : context._objectCounts)
        {
            auto&   objectType =   child(definitions,"ObjectType");
            objectType._properties.push_back(FEFbxProperty::fromString(type));
            auto&   propertyCount   =   child(objectType,"Count");
            propertyCount._properties.push_back(FEFbxProperty::fromInt32(count));
        }
        return  true;
    }

    /// <summary>
    /// 导出场景并写入 FBX 文件
    /// </summary>
    /// <param name="objects">待写入对象</param>
    /// <param name="file">目标文件路径</param>
    /// <returns>true 表示写入成功</returns>
    bool    FEFormatFBXWriter::writeFile(const Objects& objects,const String& file)
    {
        uint8s  bytes;
        ExportContext   context;
        if (!buildDocument(objects,context))
            return  false;

        FEFbxBinary binary;
        if (!binary.write(context._document,bytes))
            return  false;
        std::ofstream   stream(file,std::ios::binary | std::ios::trunc);
        if (!stream.is_open())
            return  false;
        stream.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
        stream.close();
        return  stream.good();
    }

    /// <summary>
    /// 导出场景并写入目标字节流
    /// </summary>
    /// <param name="objects">待写入对象</param>
    /// <param name="writer">目标流</param>
    /// <returns>true 表示全部字节写入成功</returns>
    bool    FEFormatFBXWriter::writeBuffer(const Objects& objects,FEWriter& writer)
    {
        ExportContext   context;
        if (!buildDocument(objects,context))
            return  false;
        FEFbxBinary binary;
        uint8s  bytes;
        if (!binary.write(context._document,bytes))
            return  false;
        return  writer.writeBuffer(bytes.data(),bytes.size()) == bytes.size();
    }

    /// <summary>
    /// 创建带 ID、名称和子类型的 FBX 对象节点
    /// </summary>
    /// <param name="context">导出上下文</param>
    /// <param name="type">对象类型</param>
    /// <param name="name">对象名称</param>
    /// <param name="subType">对象子类型</param>
    /// <returns>分配的对象 ID</returns>
    int64   FEFormatFBXWriter::newObject( ExportContext& context,const char* type
                                        , const String& name,const String& subType)
    {
        const   int64   id  =   context._nextId++;
        auto&   object  =   child(*context._objects,type);
        object._properties.push_back(FEFbxProperty::fromInt64(id));
        String  fullName    =   name;
        fullName.append("\x00\x01",2);
        fullName    +=  subType;
        object._properties.push_back(FEFbxProperty::fromString(fullName));
        object._properties.push_back(FEFbxProperty::fromString(subType));
        ++context._objectCounts[type];
        return  id;
    }

    /// <summary>
    /// 添加 OO 对象连接
    /// </summary>
    /// <param name="context">导出上下文</param>
    /// <param name="childId">子对象 ID</param>
    /// <param name="parentId">父对象 ID</param>
    void    FEFormatFBXWriter::connectOO(ExportContext& context,int64 childId,int64 parentId)
    {
        auto&   connection  =   child(*context._connections,"C");
        connection._properties.push_back(FEFbxProperty::fromString("OO"));
        connection._properties.push_back(FEFbxProperty::fromInt64(childId));
        connection._properties.push_back(FEFbxProperty::fromInt64(parentId));
    }

    /// <summary>
    /// 添加 OP 属性连接
    /// </summary>
    /// <param name="context">导出上下文</param>
    /// <param name="childId">子对象 ID</param>
    /// <param name="parentId">父对象 ID</param>
    /// <param name="property">父对象属性名</param>
    void    FEFormatFBXWriter::connectOP( ExportContext& context,int64 childId,int64 parentId
                                        , const String& property)
    {
        auto&   connection  =   child(*context._connections,"C");
        connection._properties.push_back(FEFbxProperty::fromString("OP"));
        connection._properties.push_back(FEFbxProperty::fromInt64(childId));
        connection._properties.push_back(FEFbxProperty::fromInt64(parentId));
        connection._properties.push_back(FEFbxProperty::fromString(property));
    }

    /// <summary>
    /// 添加 Properties70 三分量向量属性
    /// </summary>
    /// <param name="object">对象节点</param>
    /// <param name="name">属性名</param>
    /// <param name="type">FBX 属性类型名</param>
    /// <param name="value">属性值</param>
    void    FEFormatFBXWriter::addPropertyVector( FEFbxNode& object,const char* name
                                                 , const char* type,const real3& value)
    {
        auto*   properties  =   object.find("Properties70");
        if (properties == nullptr)
            properties  =   &child(object,"Properties70");
        auto&   p   =   child(*properties,"P");
        p._properties.push_back(FEFbxProperty::fromString(name));
        p._properties.push_back(FEFbxProperty::fromString(type));
        p._properties.push_back(FEFbxProperty::fromString(""));
        p._properties.push_back(FEFbxProperty::fromString("A"));
        p._properties.push_back(FEFbxProperty::number(value.x));
        p._properties.push_back(FEFbxProperty::number(value.y));
        p._properties.push_back(FEFbxProperty::number(value.z));
    }

    /// <summary>
    /// 添加 Properties70 数值属性
    /// </summary>
    /// <param name="object">对象节点</param>
    /// <param name="name">属性名</param>
    /// <param name="value">属性值</param>
    void    FEFormatFBXWriter::addPropertyNumber(FEFbxNode& object,const char* name,double value)
    {
        auto*   properties  =   object.find("Properties70");
        if (properties == nullptr)
            properties  =   &child(object,"Properties70");
        auto&   p   =   child(*properties,"P");
        p._properties.push_back(FEFbxProperty::fromString(name));
        p._properties.push_back(FEFbxProperty::fromString("double"));
        p._properties.push_back(FEFbxProperty::fromString("Number"));
        p._properties.push_back(FEFbxProperty::fromString(""));
        p._properties.push_back(FEFbxProperty::number(value));
    }

    /// <summary>
    /// 添加 double 数组子节点
    /// </summary>
    /// <param name="parent">父节点</param>
    /// <param name="name">节点名</param>
    /// <param name="values">数组值</param>
    void    FEFormatFBXWriter::addDoubleArray(FEFbxNode& parent,const char* name,const FEFbxDoubles& values)
    {
        auto&   node    =   child(parent,name);
        node._properties.push_back(FEFbxProperty::doubles(values));
    }

    /// <summary>
    /// 添加 int64 数组子节点
    /// </summary>
    /// <param name="parent">父节点</param>
    /// <param name="name">节点名</param>
    /// <param name="values">数组值</param>
    void    FEFormatFBXWriter::addInt64Array(FEFbxNode& parent,const char* name,const FEFbxInt64s& values)
    {
        auto&   node    =   child(parent,name);
        node._properties.push_back(FEFbxProperty::int64s(values));
    }

    /// <summary>
    /// 添加 16 个 double 的矩阵节点
    /// </summary>
    /// <param name="parent">父节点</param>
    /// <param name="name">节点名</param>
    /// <param name="matrix">矩阵</param>
    void    FEFormatFBXWriter::addMatrix(FEFbxNode& parent,const char* name,const mat4r& matrix)
    {
        FEFbxDoubles    values;
        values.reserve(16);
        for (int column = 0; column < 4; ++column)
            for (int row = 0; row < 4; ++row)
                values.push_back(matrix[column][row]);
        addDoubleArray(parent,name,values);
    }

    /// <summary>
    /// 导出节点变换和 Model 对象,已导出时复用对象 ID
    /// </summary>
    /// <param name="context">导出上下文</param>
    /// <param name="node">引擎节点</param>
    /// <returns>FBX Model 对象 ID</returns>
    int64   FEFormatFBXWriter::exportModel(ExportContext& context,FENode* node)
    {
        const   auto    existing    =   context._nodeIds.find(node);
        if (existing != context._nodeIds.end())
            return  existing->second;
        const   String  name    =   node->name();
        const   String  subType =   node->mesh() != nullptr ? "Mesh" : "LimbNode";
        const   int64   id      =   newObject(context,"Model",name,subType);
        context._nodeIds[node]  =   id;
        auto&   object  =   context._objects->_children.back();
        auto&   properties  =   child(object,"Properties70");
        UNUSED(properties);
        addPropertyVector(object,"Lcl Translation","Lcl Translation",node->localTranslation());
        addPropertyVector(object,"Lcl Rotation","Lcl Rotation",real3(node->localEuler()));
        addPropertyVector(object,"Lcl Scaling","Lcl Scaling",node->localScaling());
        return  id;
    }

    /// <summary>
    /// 递归导出节点、网格、动画及全部子节点
    /// </summary>
    /// <param name="context">导出上下文</param>
    /// <param name="node">当前引擎节点</param>
    void    FEFormatFBXWriter::exportNode(ExportContext& context,FENode* node)
    {
        if (node == nullptr)
            return;
        const   int64   modelId =   exportModel(context,node);
        int64   parentId    =   0;
        if (node->parent() != nullptr)
            parentId    =   exportModel(context,node->parent());
        connectOO(context,modelId,parentId);
        exportMeshAndSkin(context,node,modelId);
        for (auto& component : node->components())
        {
            if (component != nullptr && component->classId() == UUIDOF(FEAnimation))
                exportAnimation(context,node,static_cast<FEAnimation*>(const_cast<FEComponent*>(component.get())));
        }
        for (const auto& childNode : node->children())
            exportNode(context,const_cast<FENode*>(childNode->as<FENode>()));
    }

    /// <summary>
    /// 导出网格、图层、材质关联和蒙皮簇数据
    /// </summary>
    /// <param name="context">导出上下文</param>
    /// <param name="node">网格节点</param>
    /// <param name="modelId">对应 Model ID</param>
    void    FEFormatFBXWriter::exportMeshAndSkin(ExportContext& context,FENode* node,int64 modelId)
    {
        const   auto&   meshRef =   node->mesh();
        if (meshRef == nullptr)
            return;
        const   FEMesh* mesh    =   meshRef.get();
        const   int64   geometryId  =   newObject(context,"Geometry",String(node->name()) + "Mesh","Mesh");
        context._geometryByNode[node]   =   geometryId;
        connectOO(context,geometryId,modelId);
        auto&   geometry    =   context._objects->_children.back();
        const   auto    positions   =   readFloatAttribute(*mesh,IS_VERTEX_POS,3);
        addDoubleArray(geometry,"Vertices",positions);
        const   uints   indices =   readIndices(*mesh);
        ints polygonIndices;
        polygonIndices.reserve(indices.size());
        for (size_t i = 0; i + 2 < indices.size(); i += 3)
        {
            polygonIndices.push_back(int(indices[i]));
            polygonIndices.push_back(int(indices[i + 1]));
            polygonIndices.push_back(-int(indices[i + 2]) - 1);
        }
        auto&   polygonNode =   child(geometry,"PolygonVertexIndex");
        polygonNode._properties.push_back(FEFbxProperty::int32s(polygonIndices));
        int32Node(geometry,"GeometryVersion",124);

        const   auto    normals =   readFloatAttribute(*mesh,IS_VERTEX_NOR,3);
        if (!normals.empty())
        {
            FEFbxDoubles    cornerNormals;
            cornerNormals.reserve(indices.size() * 3);
            for (const uint32 index : indices)
                for (size_t k = 0; k < 3; ++k)
                    cornerNormals.push_back(normals[index * 3 + k]);
            auto&   layer   =   child(geometry,"LayerElementNormal");
            int32Node(layer,"Version",102);
            stringNode(layer,"Name","");
            stringNode(layer,"MappingInformationType","ByPolygonVertex");
            stringNode(layer,"ReferenceInformationType","Direct");
            addDoubleArray(layer,"Normals",cornerNormals);
        }
        const   auto    uvs =   readFloatAttribute(*mesh,IS_VERTEX_TEXCOORD0,2);
        if (!uvs.empty())
        {
            ints    uvIndices;
            uvIndices.reserve(indices.size());
            for (const uint32 index : indices)
                uvIndices.push_back(int(index));
            auto&   layer   =   child(geometry,"LayerElementUV");
            int32Node(layer,"Version",101);
            stringNode(layer,"Name","UVChannel_1");
            stringNode(layer,"MappingInformationType","ByPolygonVertex");
            stringNode(layer,"ReferenceInformationType","IndexToDirect");
            addDoubleArray(layer,"UV",uvs);
            auto&   uvIndex =   child(layer,"UVIndex");
            uvIndex._properties.push_back(FEFbxProperty::int32s(uvIndices));
        }
        auto&   materialLayer   =   child(geometry,"LayerElementMaterial");
        int32Node(materialLayer,"Version",101);
        stringNode(materialLayer,"MappingInformationType","AllSame");
        stringNode(materialLayer,"ReferenceInformationType","IndexToDirect");
        FEFbxInt64s materialIndices {0};
        addInt64Array(materialLayer,"Materials",materialIndices);

        auto&   layerTable  =   child(geometry,"Layer");
        int32Node(layerTable,"Version",100);
        auto    layerEntry   =   [&](const char* type)
        {
            auto&   entry   =   child(layerTable,"LayerElement");
            stringNode(entry,"Type",type);
            int32Node(entry,"TypedIndex",0);
        };
        if (!normals.empty())
            layerEntry("LayerElementNormal");
        if (!uvs.empty())
            layerEntry("LayerElementUV");
        layerEntry("LayerElementMaterial");

        if (node->material() != nullptr)
        {
            FEMaterial* material    =   const_cast<FEMaterial*>(node->material().get());
            int64   materialId  =   0;
            const   auto    cached  =   context._materialIds.find(material);
            if (cached != context._materialIds.end())
                materialId  =   cached->second;
            else
            {
                materialId  =   newObject(context,"Material",String(node->name()) + "_material","");
                context._materialIds[material] =   materialId;
                connectOO(context,materialId,modelId);
            }
        }

        for (auto& component : node->components())
        {
            if (component == nullptr || component->classId() != UUIDOF(FESkin))
                continue;
            auto*   skin    =   static_cast<FESkin*>(const_cast<FEComponent*>(component.get()));
            auto    data    =   skin->data();
            if (data == nullptr)
                continue;
            const   int64   skinId  =   newObject(context,"Deformer","","Skin");
            context._skinIds[data.get()]    =   skinId;
            context._skinByNode[node]      =   skinId;
            connectOO(context,skinId,geometryId);
            auto&   skinNode    =   context._objects->_children.back();
            int32Node(skinNode,"Version",101);
            const   auto    joints  =   readJointIndices(*mesh);
            const   auto    weights =   readFloatAttribute(*mesh,IS_VERTEX_BONE_WEIGHT,4);
            struct  ClusterBuffers
            {
                /// <summary>
                /// 控制点索引
                /// </summary>
                ints _indices;
                /// <summary>
                /// 控制点权重
                /// </summary>
                FEFbxDoubles _weights;
            };
            /// <summary>
            /// 骨骼索引到簇缓冲数据的映射
            /// </summary>
            using   ClusterMap  =   std::unordered_map<uint16,ClusterBuffers>;
            ClusterMap  clusters;
            for (size_t boneIndex = 0; boneIndex < data->bones().size(); ++boneIndex)
                clusters[uint16(boneIndex)];
            const   size_t  vertexCount    =   positions.size() / 3;
            for (size_t vi = 0; vi < vertexCount && vi * 4 < joints.size(); ++vi)
            {
                for (size_t k = 0; k < 4; ++k)
                {
                    const   uint16  joint   =   joints[vi * 4 + k];
                    const   double  weight  =   weights.size() > vi * 4 + k ? weights[vi * 4 + k] : 0.0;
                    if (weight <= 0.0)
                        continue;
                    auto&   cluster =   clusters[joint];
                    cluster._indices.push_back(int(vi));
                    cluster._weights.push_back(weight);
                }
            }
            for (auto& [boneIndex,buffers] : clusters)
            {
                if (boneIndex >= data->bones().size())
                    continue;
                const   int64   clusterId   =   newObject(context,"Deformer","","Cluster");
                connectOO(context,clusterId,skinId);
                auto&   cluster =   context._objects->_children.back();
                int32Node(cluster,"Version",100);
                auto&   indexes =   child(cluster,"Indexes");
                indexes._properties.push_back(FEFbxProperty::int32s(buffers._indices));
                addDoubleArray(cluster,"Weights",buffers._weights);
                addMatrix(cluster,"Transform",node->globalTransform());
                /// inverseBind = inverse(TransformLink) * Transform,因此 TransformLink = Transform * inverse(inverseBind)。
                addMatrix(cluster,"TransformLink",node->globalTransform() * inverse(mat4r(data->bones()[boneIndex].inverseBind)));
                FENode* bone    =   data->bones()[boneIndex].node.get();
                if (bone != nullptr)
                {
                    const   int64   boneId  =   exportModel(context,bone);
                    connectOO(context,boneId,clusterId);
                }
            }
        }
    }

    /// <summary>
    /// 导出动画堆栈、曲线节点及关键帧数据
    /// </summary>
    /// <param name="context">导出上下文</param>
    /// <param name="node">目标节点</param>
    /// <param name="animation">动画组件</param>
    void    FEFormatFBXWriter::exportAnimation( ExportContext& context,FENode* node
                                              , FEAnimation* animation)
    {
        if (animation->clip() == nullptr || animation->clip()->tracks().empty())
            return;
        const   FEAnimClip* clipKey =   animation->clip().get();
        auto    clipIt  =   context._animationClips.find(clipKey);
        int64   stackId =   0;
        int64   layerId =   0;
        if (clipIt == context._animationClips.end())
        {
            stackId =   newObject(context,"AnimationStack",animation->name(),"");
            auto&   stack   =   context._objects->_children.back();
            auto&   stackProps  =   child(stack,"Properties70");
            UNUSED(stackProps);
            layerId =   newObject(context,"AnimationLayer","Layer0","");
            connectOO(context,layerId,stackId);
            context._animationClips[clipKey]    =   {stackId,layerId};
        }
        else
        {
            stackId =   clipIt->second.first;
            layerId =   clipIt->second.second;
        }

        const   int64   modelId =   context._nodeIds[node];
        for (auto& trackRef : animation->clip()->tracks())
        {
            auto*   track   =   trackRef.get();
            if (track == nullptr || track->times() == nullptr)
                continue;
            const   auto&   times   =   track->times()->values();
            const   auto&   values  =   track->values();
            if (times.empty())
                continue;
            const   PropIndex   property    =   track->propertyIndex();
            String  propertyName;
            size_t  channels    =   0;
            size_t  firstAxis   =   0;
            if (property == PROP_TRANSFORM_XYZ)     { propertyName = "Lcl Translation"; channels = 3; }
            else if (property == PROP_TRANSFORM_X)  { propertyName = "Lcl Translation"; channels = 1; firstAxis = 0; }
            else if (property == PROP_TRANSFORM_Y)  { propertyName = "Lcl Translation"; channels = 1; firstAxis = 1; }
            else if (property == PROP_TRANSFORM_Z)  { propertyName = "Lcl Translation"; channels = 1; firstAxis = 2; }
            else if (property == PROP_SCALE_XYZ)    { propertyName = "Lcl Scaling"; channels = 3; }
            else if (property == PROP_SCALE_X)      { propertyName = "Lcl Scaling"; channels = 1; firstAxis = 0; }
            else if (property == PROP_SCALE_Y)      { propertyName = "Lcl Scaling"; channels = 1; firstAxis = 1; }
            else if (property == PROP_SCALE_Z)      { propertyName = "Lcl Scaling"; channels = 1; firstAxis = 2; }
            else if (property == PROP_QUAT)         { propertyName = "Lcl Rotation"; channels = 3; }
            else if (property == PROP_ROTATE_XYZ)   { propertyName = "Lcl Rotation"; channels = 3; }
            else if (property == PROP_ROTATE_X)     { propertyName = "Lcl Rotation"; channels = 1; firstAxis = 0; }
            else if (property == PROP_ROTATE_Y)     { propertyName = "Lcl Rotation"; channels = 1; firstAxis = 1; }
            else if (property == PROP_ROTATE_Z)     { propertyName = "Lcl Rotation"; channels = 1; firstAxis = 2; }
            else continue;

            for (size_t channel = 0; channel < channels; ++channel)
            {
                const   int64   curveNodeId =   newObject(context,"AnimationCurveNode",propertyName,"");
                connectOO(context,curveNodeId,layerId);
                connectOP(context,curveNodeId,modelId,propertyName);
                const   size_t  axis    =   firstAxis + channel;
                const   char    axisName    =   axis == 0 ? 'X' : (axis == 1 ? 'Y' : 'Z');
                const   int64   curveId =   newObject(context,"AnimationCurve","","");
                connectOO(context,curveId,curveNodeId);
                connectOP(context,curveId,curveNodeId,String("d|") + axisName);
                auto&   curve   =   context._objects->_children.back();
                FEFbxInt64s keyTimes;
                FEFbxDoubles    keyValues;
                keyTimes.reserve(times.size());
                keyValues.reserve(times.size());
                for (size_t i = 0; i < times.size(); ++i)
                {
                    keyTimes.push_back(int64(double(times[i]) * FbxTicksPerSecond));
                    double  value   =   0.0;
                    if (property == PROP_TRANSFORM_XYZ || property == PROP_SCALE_XYZ || property == PROP_ROTATE_XYZ)
                    {
                        const   auto*   array   =   std::get_if<Real3sObject>(&values);
                        if (array != nullptr && *array != nullptr && i < (*array)->values().size())
                            value   =   (*array)->values()[i][axis];
                    }
                    else if (property == PROP_TRANSFORM_X || property == PROP_TRANSFORM_Y || property == PROP_TRANSFORM_Z
                          || property == PROP_SCALE_X || property == PROP_SCALE_Y || property == PROP_SCALE_Z
                          || property == PROP_ROTATE_X || property == PROP_ROTATE_Y || property == PROP_ROTATE_Z)
                    {
                        const   auto*   array   =   std::get_if<RealsObject>(&values);
                        if (array != nullptr && *array != nullptr && i < (*array)->values().size())
                            value   =   (*array)->values()[i];
                    }
                    else if (property == PROP_QUAT)
                    {
                        const   auto*   array   =   std::get_if<QuatrsObject>(&values);
                        if (array != nullptr && *array != nullptr && i < (*array)->values().size())
                        {
                            const   quatr&  q   =   (*array)->values()[i];
                            const   real3   euler   =   glm::eulerAngles(q);
                            value   =   euler[axis] * 180.0 / 3.14159265358979323846;
                        }
                    }
                    keyValues.push_back(value);
                }
                addInt64Array(curve,"KeyTime",keyTimes);
                addDoubleArray(curve,"KeyValueFloat",keyValues);
                const   int32   interpolationFlag   =   track->_type == FEKeyFrameTrack::IT_Constant ? 2
                                                        : track->_type == FEKeyFrameTrack::IT_Linear ? 4 : 8;
                FEFbxInt64s flags(keyTimes.size(),interpolationFlag);
                addInt64Array(curve,"KeyAttrFlags",flags);
                FEFbxDoubles    tangentData(keyTimes.size() * 4,0.0);
                addDoubleArray(curve,"KeyAttrDataFloat",tangentData);
            }
        }
    }
}
