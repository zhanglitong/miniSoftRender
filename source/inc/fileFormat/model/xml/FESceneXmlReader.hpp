#pragma     once

#include    <filesystem>
#include    <fstream>
#include    <string>
#include    <type_traits>
#include    <utility>
#include    <vector>

#include    "FESceneXmlGeometry.hpp"
#include    "FESceneXmlComponent.hpp"

#include    "../../../FEObjectHelper.hpp"
#include    "../../../FEBuffer.hpp"
#include    "../../../FEFileBuffer.hpp"
#include    "../../../graphic/FETexture.h"
#include    "../../../image/FEImage.h"
#include    "../../../node/FENode.hpp"
#include    "../../../node/FESkin.hpp"
#include    "../../../mesh/FEMesh.hpp"
#include    "../../../material/FEMaterialPBR.hpp"

namespace   FE
{
    /// <summary>
    /// 场景明文读取器:把明文 XML 还原为对象。
    /// 三阶段执行:
    ///   1) 创建全部对象(扁平对象 + 节点树)并登记 id,不填属性;
    ///   2) 回填扁平对象(几何体参数 / 材质 / 网格 / 骨骼数据);
    ///   3) 回填节点属性并按 id 解析引用,最后读取入口列表。
    /// </summary>
    class   FESceneXmlReader
    {
    public:

    protected:
        /// XML 文件所在目录,相对路径 texture/xxx.bin 相对于它解析;为空时不加载纹理
        std::filesystem::path   _baseDir;
    protected:
        /// <summary>
        /// 按 clsid 创建对象并登记 id
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="n">对象元素</param>
        /// <returns>创建出的对象,失败返回空</returns>
        static  Object      createObject(FEContext& ctx,XMLNode* n)
        {
            const   char*   clsIdText   =   FESceneXml::attrOf(n,"clsid");
            if (clsIdText == nullptr)
            {
                ctx.log().error("xml: object element without clsid, skipped");
                return  nullptr;
            }
            bool    ok      =   false;
            FEUuid  clsId   =   FEUuid::from(clsIdText,&ok);
            if (!ok)
            {
                ctx.log().error("xml: invalid clsid %s, skipped",clsIdText);
                return  nullptr;
            }
            Object  obj =   FEObjectHelper::createObject(ctx,clsId);
            if (obj == nullptr)
            {
                ctx.log().error("xml: cannot create object of class %s",clsIdText);
                return  nullptr;
            }
            FEUuid  id  =   FESceneXml::attrUuid(n,"id");
            if (id == FEUuid::zero())
                id  =   FEUuid::create();
            obj->setObjectId(id);
            return  obj;
        }
        /// <summary>
        /// 递归创建节点(只建层级与 id,属性留到第三阶段)
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="n">节点元素</param>
        /// <param name="objects">对象登记表</param>
        /// <param name="nodes">已创建节点列表(元素,节点)</param>
        /// <returns>创建出的节点</returns>
        static  Node        createNode(FEContext& ctx,XMLNode* n,FESceneXml::ObjectMap& objects,
                                       std::vector<std::pair<XMLNode*,Node>>& nodes)
        {
            Object  obj =   createObject(ctx,n);
            if (obj == nullptr)
                return  Node(nullptr);
            Node    node(const_cast<FENode*>(obj->cast<FENode>()));
            if (node == nullptr)
            {
                ctx.log().error("xml: element is not a node, skipped");
                return  Node(nullptr);
            }
            objects[node->objectId()]   =   obj;
            nodes.emplace_back(n,node);

            XMLNode*    children    =   FESceneXml::child(n,"children");
            if (children == nullptr)
                return  node;
            for (XMLNode* c = children->first_node(); c != nullptr; c = c->next_sibling())
            {
                if (c->type() != rapidxml::node_element)
                    continue;
                Node    child   =   createNode(ctx,c,objects,nodes);
                if (child != nullptr)
                    node->addChild(child);
            }
            return  node;
        }
        /// <summary>
        /// 按 id 在登记表中解析对象
        /// </summary>
        /// <typeparam name="T">期望类型</typeparam>
        /// <param name="objects">对象登记表</param>
        /// <param name="id">对象 id</param>
        /// <returns>解析出的对象,缺失或类型不符时返回空</returns>
        template<class T>
        static  SharedPtr<T>    resolve(FESceneXml::ObjectMap& objects,const FEUuid& id)
        {
            if (id == FEUuid::zero())
                return  SharedPtr<T>(nullptr);
            auto    itr =   objects.find(id);
            if (itr == objects.end() || itr->second == nullptr)
                return  SharedPtr<T>(nullptr);
            return  SharedPtr<T>(const_cast<T*>(itr->second->cast<T>()));
        }
    protected:
        /// <summary>
        /// 从给定父元素读回顶点缓冲与图元
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="root">包含 buffers/primitives 的元素(内联 mesh 或外置 meshBuffer)</param>
        /// <param name="mesh">目标网格</param>
        static  void        readMeshData(FEContext& ctx,XMLNode* root,FEMesh* mesh)
        {
            Primitives  primitives;
            XMLNode*    buffersNode =   FESceneXml::child(root,"buffers");
            if (buffersNode != nullptr)
            {
                for (XMLNode* a = buffersNode->first_node(); a != nullptr; a = a->next_sibling())
                {
                    if (a->type() != rapidxml::node_element)
                        continue;
                    FEAttribute attr;
                    if (!readAttributeDesc(a,attr))
                        continue;
                    const   std::string text    =   FESceneXml::nodeText(a);
                    uint8s              bytes;
                    FESceneXml::readBufferText(text.c_str(),attr.format(),bytes);
                    if (bytes.empty())
                        continue;
                    mesh->getOrCreate(attr).setBuffer(std::move(bytes));
                }
            }
            XMLNode*    primsNode   =   FESceneXml::child(root,"primitives");
            if (primsNode != nullptr)
            {
                for (XMLNode* p = primsNode->first_node(); p != nullptr; p = p->next_sibling())
                {
                    if (p->type() != rapidxml::node_element)
                        continue;
                    Primitive   pri =   createPrimitive(ctx,p);
                    if (pri != nullptr)
                        primitives.push_back(pri);
                }
            }
            if (!primitives.empty())
                mesh->setPrimitives(primitives);
            mesh->updateAabb();
        }
        /// <summary>
        /// 读取外置网格数据文件并解析成 DOM。
        /// text 由调用方持有, 必须比 DOM 节点活得更久(rapidxml 原地解析)。
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="baseDir">XML 所在目录</param>
        /// <param name="src">mesh 元素的相对路径属性</param>
        /// <param name="doc">输出的解析文档</param>
        /// <param name="text">输出的文件文本缓冲(供 DOM 引用)</param>
        /// <returns>true 表示读取并解析成功</returns>
        static  bool        loadMeshDataFile(FEContext& ctx,const std::filesystem::path& baseDir,
                                             const char* src,XMLDoc& doc,std::string& text)
        {
            if (baseDir.empty())
            {
                ctx.log().warning("xml: mesh src '%s' cannot be resolved without a base directory",src);
                return  false;
            }
            const   std::filesystem::path   path    =   baseDir / std::filesystem::path(src);
            std::ifstream   stream(path,std::ios::binary);
            if (!stream.is_open())
            {
                ctx.log().warning("xml: mesh data file %s not found",path.string().c_str());
                return  false;
            }
            text.assign(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());
            stream.close();
            if (text.empty())
            {
                ctx.log().warning("xml: mesh data file %s is empty",path.string().c_str());
                return  false;
            }
            text.push_back('\0');
            try
            {
                doc.parse<0>(&text[0]);
            }
            catch (...)
            {
                ctx.log().warning("xml: mesh data file %s is not valid XML",path.string().c_str());
                return  false;
            }
            return  true;
        }
        /// <summary>
        /// 用参数化几何体重建网格数据
        /// </summary>
        /// <param name="mesh">目标网格</param>
        /// <param name="geo">参数化几何体</param>
        /// <param name="inputs">顶点属性组合</param>
        static  void        buildFromGeometry(FEContext& ctx,FEMesh* mesh,FEGeometryParam* geo,const Attrs& inputs)
        {
            Mesh    built   =   geo->triangular(inputs);
            if (built == nullptr)
            {
                ctx.log().error("xml: geometry triangular() failed, mesh left empty");
                return;
            }
            mesh->setPrimitives(built->primitives());
            mesh->buffers() =   built->buffers();
            mesh->setGeometry(geo);
            mesh->updateAabb();
        }
        /// <summary>
        /// 读取属性描述(slot + format)
        /// </summary>
        /// <param name="n">属性元素</param>
        /// <param name="attr">输出属性</param>
        /// <returns>true 表示描述有效</returns>
        static  bool        readAttributeDesc(XMLNode* n,FEAttribute& attr)
        {
            const   char*   slot    =   FESceneXml::attrOf(n,"slot");
            const   char*   format  =   FESceneXml::attrOf(n,"format");
            if (slot == nullptr || format == nullptr)
                return  false;
            attr    =   FEAttribute(FEInputSlotHelper::enumFromName(slot),FEFormatHelper::formatFromName(format));
            return  true;
        }
        /// <summary>
        /// 创建一个图元并读回参数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="n">图元元素</param>
        /// <returns>创建出的图元,失败返回空</returns>
        static  Primitive   createPrimitive(FEContext& ctx,XMLNode* n)
        {
            Object  obj =   createObject(ctx,n);
            if (obj == nullptr)
                return  Primitive(nullptr);
            Primitive   pri(const_cast<FEPrimitive*>(obj->cast<FEPrimitive>()));
            if (pri == nullptr)
                return  Primitive(nullptr);

            if (const char* topo = FESceneXml::attrOf(n,"topology"))
                pri->setPrimitive(primitiveFromName(topo));
            pri->setVertexOffset(int(FESceneXml::attrInt(n,"vertexOffset",0)));

            if (auto* array = dynamic_cast<FEDrawArray*>(pri.get()))
            {
                array->setStart(uint32(FESceneXml::attrUint(n,"start",0)));
                array->setCount(uint32(FESceneXml::attrUint(n,"count",0)));
                return  pri;
            }
            uints       indices;
            XMLNode*    indexNode   =   FESceneXml::child(n,"index");
            if (indexNode != nullptr)
            {
                const   std::string text    =   FESceneXml::nodeText(indexNode);
                FESceneXml::value(text.c_str(),indices);
            }
            if (auto* elems = dynamic_cast<FEDrawElementUint8*>(pri.get()))
            {
                elems->setIndexOffset(uint(FESceneXml::attrUint(n,"indexOffset",0)));
                auto&   data    =   elems->index();
                data.clear();
                data.reserve(indices.size());
                for (auto v : indices)
                    data.push_back(uint8(v));
                return  pri;
            }
            if (auto* elems16 = dynamic_cast<FEDrawElementUint16*>(pri.get()))
            {
                elems16->setIndexOffset(uint(FESceneXml::attrUint(n,"indexOffset",0)));
                auto&   data    =   elems16->index();
                data.clear();
                data.reserve(indices.size());
                for (auto v : indices)
                    data.push_back(uint16(v));
                return  pri;
            }
            if (auto* elems32 = dynamic_cast<FEDrawElementUint32*>(pri.get()))
            {
                elems32->setIndexOffset(uint(FESceneXml::attrUint(n,"indexOffset",0)));
                auto&   data    =   elems32->index();
                data.clear();
                data.reserve(indices.size());
                for (auto v : indices)
                    data.push_back(uint32(v));
                return  pri;
            }
            return  pri;
        }
        /// <summary>
        /// 回填共享骨骼数据
        /// </summary>
        /// <param name="n">元素</param>
        /// <param name="data">骨骼数据对象</param>
        /// <param name="objects">对象登记表</param>
        static  void        fillSkinData(XMLNode* n,FESkinData* data,FESceneXml::ObjectMap& objects)
        {
            XMLNode*    rotNode =   FESceneXml::child(n,"worldRotation");
            if (rotNode != nullptr)
            {
                mat4r   rot(1.0);
                const   std::string text    =   FESceneXml::nodeText(rotNode);
                if (FESceneXml::value(text.c_str(),rot))
                    data->setWorldRotation(rot);
            }
            Bones   bones;
            for (XMLNode* b = n->first_node("bone"); b != nullptr; b = b->next_sibling("bone"))
            {
                FEBone  bone;
                bone.node   =   resolve<FENode>(objects,FESceneXml::attrUuid(b,"joint"));
                const   char*   bind    =   FESceneXml::attrOf(b,"inverseBind");
                if (bind != nullptr)
                    FESceneXml::value(bind,bone.inverseBind);
                bones.push_back(bone);
            }
            if (!bones.empty())
                data->setBones(bones);
        }
        /// <summary>
        /// 回填蒙皮组件(只恢复引用与开关,不重建蒙皮矩阵)
        /// </summary>
        /// <param name="n">元素</param>
        /// <param name="skin">蒙皮组件</param>
        /// <param name="objects">对象登记表</param>
        static  void        fillSkin(XMLNode* n,FESkin* skin,FESceneXml::ObjectMap& objects)
        {
            /// 兼容两种格式: attribute 模式(serializeObject 输出) 和子元素模式(原手写格式)
            if (const char* dataAttr = FESceneXml::attrOf(n,"data"))
            {
                auto    data    =   resolve<FESkinData>(objects,FEUuid::from(dataAttr));
                if (data != nullptr)
                    skin->setData(data);
            }
            else
            {
                XMLNode*    dataRef =   FESceneXml::child(n,"data");
                if (dataRef != nullptr)
                {
                    auto    data    =   resolve<FESkinData>(objects,FESceneXml::attrUuid(dataRef,"ref"));
                    if (data != nullptr)
                        skin->setData(data);
                }
            }

            if (const char* cpuAttr = FESceneXml::attrOf(n,"cpuSkin"))
                skin->setCpuSkin(FESceneXml::attrBool(n,"cpuSkin",false));
            else
            {
                XMLNode*    flagsNode   =   FESceneXml::child(n,"flags");
                if (flagsNode != nullptr)
                    skin->setCpuSkin(FESceneXml::attrBool(flagsNode,"cpuSkin",false));
            }
        }
        /// <summary>
        /// 回填节点属性与引用(子节点已在创建阶段挂接)
        /// </summary>
        /// <param name="n">节点元素</param>
        /// <param name="node">节点对象</param>
        /// <param name="objects">对象登记表</param>
        static  void        fillNode(XMLNode* n,FENode* node,FESceneXml::ObjectMap& objects)
        {
            if (const char* name = FESceneXml::attrOf(n,"name"))
                node->setName(name);

            if (const char* flags = FESceneXml::attrOf(n,"flags"))
            {
                using   Flags   =   std::remove_reference_t<decltype(node->flags())>;
                node->flags()   =   Flags(uint32(FESceneXml::attrUint(n,"flags",node->flags().data())));
                UNUSED(flags);
            }
            if (const char* color = FESceneXml::attrOf(n,"color"))
            {
                Rgba8   value;
                if (FESceneXml::value(color,value))
                    node->setColor(value);
            }
            if (const char* trans = FESceneXml::attrOf(n,"translation"))
            {
                real3   value(0.0);
                if (FESceneXml::value(trans,value))
                    node->setLocalTranslation(value);
            }
            if (const char* rot = FESceneXml::attrOf(n,"rotation"))
            {
                quatr   value(1,0,0,0);
                if (FESceneXml::value(rot,value))
                    node->setLocalRotation(value);
            }
            if (const char* scale = FESceneXml::attrOf(n,"scaling"))
            {
                real3   value(1.0);
                if (FESceneXml::value(scale,value))
                    node->setLocalScaling(value);
            }
            if (const char* euler = FESceneXml::attrOf(n,"euler"))
            {
                real3   value(0.0);
                if (FESceneXml::value(euler,value))
                    node->adoptLocalEuler(value,true);
            }
            if (const char* center = FESceneXml::attrOf(n,"center"))
            {
                real3   value(0.0);
                if (FESceneXml::value(center,value))
                    node->setRotationCenter(value);
            }

            XMLNode*    meshRef =   FESceneXml::child(n,"mesh");
            if (meshRef != nullptr)
            {
                Mesh    mesh    =   resolve<FEMesh>(objects,FESceneXml::attrUuid(meshRef,"ref"));
                if (mesh != nullptr)
                    node->setMesh(mesh.get());
            }
            XMLNode*    matRef  =   FESceneXml::child(n,"material");
            if (matRef != nullptr)
            {
                Material    material    =   resolve<FEMaterial>(objects,FESceneXml::attrUuid(matRef,"ref"));
                if (material != nullptr)
                    node->setMaterial(material.get());
            }
            for (XMLNode* c = n->first_node("component"); c != nullptr; c = c->next_sibling("component"))
            {
                Component   com =   resolve<FEComponent>(objects,FESceneXml::attrUuid(c,"ref"));
                if (com != nullptr)
                    node->addComponent(com);
            }
        }
    };
}
