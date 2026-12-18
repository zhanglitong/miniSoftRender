#pragma     once

#include    <filesystem>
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
        /// <summary>
        /// 解析一份场景 XML 文本(纯文本,不带文件路径,纹理 src 不自动加载)
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="text">XML 文本</param>
        /// <param name="objects">跨文件复用的对象登记表</param>
        /// <returns>入口对象列表</returns>
        static  Objects     parse(FEContext& ctx,const std::string& text,FESceneXml::ObjectMap& objects)
        {
            FESceneXmlReader    reader;
            return  reader.parseImpl(ctx,text,objects);
        }

        /// <summary>
        /// 解析一份场景 XML 文本并绑定文件路径,自动加载纹理 src 属性指向的 texture/ 目录
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="text">XML 文本</param>
        /// <param name="xmlPath">XML 文件完整路径,用于解析 texture/xxx 相对路径</param>
        /// <param name="objects">跨文件复用的对象登记表</param>
        /// <returns>入口对象列表</returns>
        static  Objects     parse(FEContext& ctx,const std::string& text,const std::filesystem::path& xmlPath,FESceneXml::ObjectMap& objects)
        {
            FESceneXmlReader    reader;
            reader._baseDir =   xmlPath.parent_path();
            return  reader.parseImpl(ctx,text,objects);
        }

    protected:
        /// XML 文件所在目录,相对路径 texture/xxx.bin 相对于它解析;为空时不加载纹理
        std::filesystem::path   _baseDir;

        Objects     parseImpl(FEContext& ctx,const std::string& text,FESceneXml::ObjectMap& objects)
        {
            Objects     result;
            if (text.empty())
                return  result;

            /// rapidxml 需要可写的以 '\0' 结尾的缓冲区
            std::string     buffer  =   text;
            buffer.push_back('\0');

            XMLDoc  doc;
            XMLNode*    root    =   nullptr;
            try
            {
                doc.parse<0>(&buffer[0]);
                root    =   doc.first_node("feScene");
            }
            catch(...)
            {
                ctx.log().error("xml: parse failed, file is not a valid feScene document");
                return  result;
            }
            if (root == nullptr)
            {
                ctx.log().error("xml: <feScene> root element not found");
                return  result;
            }

            std::vector<std::pair<XMLNode*,Object>> flats;
            std::vector<std::pair<XMLNode*,Node>>   nodes;

            /// 第一阶段:创建对象
            XMLNode*    objectsNode =   FESceneXml::child(root,"objects");
            if (objectsNode != nullptr)
            {
                for (XMLNode* n = objectsNode->first_node(); n != nullptr; n = n->next_sibling())
                {
                    if (n->type() != rapidxml::node_element)
                        continue;
                    Object  obj =   createObject(ctx,n);
                    if (obj == nullptr)
                        continue;
                    objects[obj->objectId()]    =   obj;
                    flats.emplace_back(n,obj);
                }
            }
            XMLNode*    nodesNode   =   FESceneXml::child(root,"nodes");
            if (nodesNode != nullptr)
            {
                for (XMLNode* n = nodesNode->first_node(); n != nullptr; n = n->next_sibling())
                {
                    if (n->type() != rapidxml::node_element)
                        continue;
                    Node    node    =   createNode(ctx,n,objects,nodes);
                    if (node != nullptr)
                        result.push_back(Object(node.get()));
                }
            }

            /// 第二阶段:回填扁平对象
            for (auto& var : flats)
            {
                fillObject(ctx,var.first,var.second.get(),objects);
            }
            /// 第三阶段:回填节点属性与引用
            for (auto& var : nodes)
            {
                fillNode(var.first,var.second.get(),objects);
            }

            /// 入口列表:定义了入口时以入口为准
            XMLNode*    entriesNode =   FESceneXml::child(root,"entries");
            if (entriesNode != nullptr)
            {
                Objects entries;
                for (XMLNode* n = entriesNode->first_node(); n != nullptr; n = n->next_sibling())
                {
                    if (n->type() != rapidxml::node_element)
                        continue;
                    const   FEUuid  id  =   FESceneXml::attrUuid(n,"ref");
                    auto    itr =   objects.find(id);
                    if (itr != objects.end() && itr->second != nullptr)
                        entries.push_back(itr->second);
                }
                if (!entries.empty())
                    result =   entries;
            }
            return  result;
        }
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
        /// <summary>
        /// 回填一个扁平对象(几何体参数 / 材质 / 网格 / 骨骼数据)
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="n">对象元素</param>
        /// <param name="obj">对象</param>
        /// <param name="objects">对象登记表</param>
        static  void    fillObject(FEContext& ctx,XMLNode* n,FEObject* obj,FESceneXml::ObjectMap& objects)
        {
            if (obj == nullptr) return;
            if (auto* geo = dynamic_cast<FEGeometryParam*>(obj))
            {
                sceneXmlGeometry::readGeometryParam(FESceneXml::child(n,"param"),geo);
                if (auto* svg = dynamic_cast<FEGeometrySVG*>(geo))
                {
                    std::string     source  =   FESceneXml::nodeText(FESceneXml::child(n,"source"));
                    if (!source.empty())
                        svg->parse(source);
                }
                return;
            }
            if (auto* material = dynamic_cast<FEMaterialPBR*>(obj))
            {
                fillMaterial(n,material,objects);
                return;
            }
            if (auto* mesh = dynamic_cast<FEMesh*>(obj))
            {
                fillMesh(ctx,n,mesh,objects);
                return;
            }
            if (auto* data = dynamic_cast<FESkinData*>(obj))
            {
                fillSkinData(n,data,objects);
                return;
            }
            if (auto* skin = dynamic_cast<FESkin*>(obj))
            {
                fillSkin(n,skin,objects);
                return;
            }
            /// KeyFrameTrack / AnimClip / Component 都在 FESceneXmlComponent 中统一处理
            if (auto* track = dynamic_cast<FEKeyFrameTrack*>(obj))
            {
                FESceneXmlComponent::fillKeyFrameTrack(ctx,n,track);
                return;
            }
            if (auto* clip = dynamic_cast<FEAnimClip*>(obj))
            {
                FESceneXmlComponent::fillAnimClip(ctx,n,clip,objects);
                return;
            }
            if (auto* com = dynamic_cast<FEComponent*>(obj))
            {
                FESceneXmlComponent::fillComponent(ctx,n,com,objects);
                return;
            }
        }
        /// <summary>
        /// 回填 PBR 材质
        /// </summary>
        /// <param name="n">材质元素</param>
        /// <param name="material">材质对象</param>
        /// <param name="objects">对象登记表(纹理 FETexture ref 回填用)</param>
        static  void    fillMaterial(XMLNode* n,FEMaterialPBR* material,FESceneXml::ObjectMap& objects)
        {
            XMLNode*    pbrNode =   FESceneXml::child(n,"pbr");
            if (pbrNode != nullptr)
            {
                auto&   pbr =   material->data()._value;
                FESceneXml::value(FESceneXml::attrOf(pbrNode,"emissive",         "0.1 0.1 0.1 1"),pbr._emissive);
                FESceneXml::value(FESceneXml::attrOf(pbrNode,"diffuse",          "1 0 0 1"),      pbr._diffuse);
                FESceneXml::value(FESceneXml::attrOf(pbrNode,"specular",         "0.1 0.1 0.1 1"),pbr._spacular);
                pbr._roughness  =   float(FESceneXml::attrFloat(pbrNode,"roughness",0.5));
                pbr._metallic   =   float(FESceneXml::attrFloat(pbrNode,"metallic", 0.5));
                pbr._transmission._factor   =   float(FESceneXml::attrFloat(pbrNode,"transmission",0.0));
                pbr._iri._factor            =   float(FESceneXml::attrFloat(pbrNode,"iriFactor",0.0));
                pbr._iri._ior               =   float(FESceneXml::attrFloat(pbrNode,"iriIor",1.3));
                pbr._iri._thicknessMin      =   float(FESceneXml::attrFloat(pbrNode,"iriThicknessMin",100.0));
                pbr._iri._thicknessMax      =   float(FESceneXml::attrFloat(pbrNode,"iriThicknessMax",400.0));
                pbr._clearcoat._strength    =   float(FESceneXml::attrFloat(pbrNode,"clearcoatStrength", 0.0));
                pbr._clearcoat._roughness   =   float(FESceneXml::attrFloat(pbrNode,"clearcoatRoughness",0.0));
                pbr._volume._colorR         =   float(FESceneXml::attrFloat(pbrNode,"volumeColorR",0.0));
                pbr._volume._colorG         =   float(FESceneXml::attrFloat(pbrNode,"volumeColorG",0.0));
                pbr._volume._colorB         =   float(FESceneXml::attrFloat(pbrNode,"volumeColorB",0.0));
                pbr._volume._thickness      =   float(FESceneXml::attrFloat(pbrNode,"volumeThickness",0.0));
                pbr._volume._distance       =   float(FESceneXml::attrFloat(pbrNode,"volumeDistance",0.0));
                material->data().update();
            }
            XMLNode*    texNode =   FESceneXml::child(n,"texParams");
            if (texNode != nullptr)
            {
                auto&   tex =   material->texParams()._value;
                tex._flags              =   uint(FESceneXml::attrUint(texNode,"flags",0));
                tex._normalScale        =   float(FESceneXml::attrFloat(texNode,"normalScale",1.0));
                tex._occlusionStrength  =   float(FESceneXml::attrFloat(texNode,"occlusionStrength",1.0));
                tex._emissiveStrength   =   float(FESceneXml::attrFloat(texNode,"emissiveStrength",1.0));
                tex._transmissionFactor =   float(FESceneXml::attrFloat(texNode,"transmissionFactor",0.0));
                tex._clearcoatStrength  =   float(FESceneXml::attrFloat(texNode,"clearcoatStrength",0.0));
                tex._clearcoatRoughness =   float(FESceneXml::attrFloat(texNode,"clearcoatRoughness",0.0));
                tex._iriFactor          =   float(FESceneXml::attrFloat(texNode,"iriFactor",0.0));
                tex._iriIor             =   float(FESceneXml::attrFloat(texNode,"iriIor",1.3));
                tex._iriTmin            =   float(FESceneXml::attrFloat(texNode,"iriTmin",100.0));
                tex._iriTmax            =   float(FESceneXml::attrFloat(texNode,"iriTmax",400.0));
                tex._aoTexCoord         =   float(FESceneXml::attrFloat(texNode,"aoTexCoord",0.0));
                material->texParams().update();
            }
            XMLNode*    pipelineNode    =   FESceneXml::child(n,"pipeline");
            if (pipelineNode != nullptr)
            {
                const   char*   prefix  =   FESceneXml::attrOf(pipelineNode,"prefix","pbr");
                material->setPipelinePrefix(prefix);
                if (FESceneXml::attrBool(pipelineNode,"doubleSided",false))
                    material->setDoubleSided(true);
                if (FESceneXml::attrBool(pipelineNode,"alphaBlend",false))
                    material->setAlphaBlend(true);
                /// 材质级渲染状态:只读取 XML 中存在的属性,缺失保持"继承管线"
                auto&   st  =   material->renderState();
                if (FESceneXml::attrOf(pipelineNode,"cullMode") != nullptr)
                    st._cullMode        =   int(FESceneXml::attrInt(pipelineNode,"cullMode",-1));
                if (FESceneXml::attrOf(pipelineNode,"depthTest") != nullptr)
                    st._depthTest       =   int(FESceneXml::attrInt(pipelineNode,"depthTest",-1));
                if (FESceneXml::attrOf(pipelineNode,"depthWrite") != nullptr)
                    st._depthWrite      =   int(FESceneXml::attrInt(pipelineNode,"depthWrite",-1));
                if (FESceneXml::attrOf(pipelineNode,"depthCompare") != nullptr)
                    st._depthCompare    =   int(FESceneXml::attrInt(pipelineNode,"depthCompare",FEDC_INHERIT));
                if (FESceneXml::attrOf(pipelineNode,"depthBias") != nullptr)
                {
                    st._depthBias           =   int(FESceneXml::attrInt(pipelineNode,"depthBias",-1));
                    st._depthBiasConstant   =   float(FESceneXml::attrFloat(pipelineNode,"depthBiasConstant",0.0));
                    st._depthBiasSlope      =   float(FESceneXml::attrFloat(pipelineNode,"depthBiasSlope",0.0));
                    st._depthBiasClamp      =   float(FESceneXml::attrFloat(pipelineNode,"depthBiasClamp",0.0));
                }
                if (FESceneXml::attrOf(pipelineNode,"depthBounds") != nullptr)
                {
                    st._depthBounds         =   int(FESceneXml::attrInt(pipelineNode,"depthBounds",-1));
                    st._depthBoundsMin      =   float(FESceneXml::attrFloat(pipelineNode,"depthBoundsMin",0.0));
                    st._depthBoundsMax      =   float(FESceneXml::attrFloat(pipelineNode,"depthBoundsMax",1.0));
                }
                if (FESceneXml::attrOf(pipelineNode,"stencilEnable") != nullptr)
                {
                    st._stencilEnable           =   int(FESceneXml::attrInt(pipelineNode,"stencilEnable",-1));
                    st._stencil._compare        =   int(FESceneXml::attrInt(pipelineNode,"stencilCompare",FEDC_ALWAYS));
                    st._stencil._failOp         =   int(FESceneXml::attrInt(pipelineNode,"stencilFail",FESO_KEEP));
                    st._stencil._depthFailOp    =   int(FESceneXml::attrInt(pipelineNode,"stencilDepthFail",FESO_KEEP));
                    st._stencil._passOp         =   int(FESceneXml::attrInt(pipelineNode,"stencilPass",FESO_KEEP));
                    st._stencil._readMask       =   uint8(FESceneXml::attrUint(pipelineNode,"stencilReadMask",0xFF));
                    st._stencil._writeMask      =   uint8(FESceneXml::attrUint(pipelineNode,"stencilWriteMask",0xFF));
                    st._stencil._reference      =   uint32(FESceneXml::attrUint(pipelineNode,"stencilReference",0));
                }
                if (FESceneXml::attrOf(pipelineNode,"blend") != nullptr)
                    st._blend           =   int(FESceneXml::attrInt(pipelineNode,"blend",-1));
                if (FESceneXml::attrOf(pipelineNode,"premultipliedAlpha") != nullptr)
                    st._premultipliedAlpha = int(FESceneXml::attrInt(pipelineNode,"premultipliedAlpha",-1));
                if (FESceneXml::attrOf(pipelineNode,"blendSrcColor") != nullptr)
                    st._blendSrcColor   =   int(FESceneXml::attrInt(pipelineNode,"blendSrcColor",-1));
                if (FESceneXml::attrOf(pipelineNode,"blendDstColor") != nullptr)
                    st._blendDstColor   =   int(FESceneXml::attrInt(pipelineNode,"blendDstColor",-1));
                if (FESceneXml::attrOf(pipelineNode,"blendColorOp") != nullptr)
                    st._blendColorOp    =   int(FESceneXml::attrInt(pipelineNode,"blendColorOp",-1));
                if (FESceneXml::attrOf(pipelineNode,"blendSrcAlpha") != nullptr)
                    st._blendSrcAlpha   =   int(FESceneXml::attrInt(pipelineNode,"blendSrcAlpha",-1));
                if (FESceneXml::attrOf(pipelineNode,"blendDstAlpha") != nullptr)
                    st._blendDstAlpha   =   int(FESceneXml::attrInt(pipelineNode,"blendDstAlpha",-1));
                if (FESceneXml::attrOf(pipelineNode,"blendAlphaOp") != nullptr)
                    st._blendAlphaOp    =   int(FESceneXml::attrInt(pipelineNode,"blendAlphaOp",-1));
                if (FESceneXml::attrOf(pipelineNode,"fillMode") != nullptr)
                    st._fillMode        =   int(FESceneXml::attrInt(pipelineNode,"fillMode",-1));
                if (FESceneXml::attrOf(pipelineNode,"frontFace") != nullptr)
                    st._frontFace       =   int(FESceneXml::attrInt(pipelineNode,"frontFace",-1));
                if (FESceneXml::attrOf(pipelineNode,"lineWidth") != nullptr)
                    st._lineWidth       =   float(FESceneXml::attrFloat(pipelineNode,"lineWidth",-1.0));
                if (FESceneXml::attrOf(pipelineNode,"colorWriteMask") != nullptr)
                    st._colorWriteMask  =   int(FESceneXml::attrInt(pipelineNode,"colorWriteMask",-1));
                if (FESceneXml::attrOf(pipelineNode,"blendConstant0") != nullptr)
                {
                    st._blendConstants[0]   =   float(FESceneXml::attrFloat(pipelineNode,"blendConstant0",0.0));
                    st._blendConstants[1]   =   float(FESceneXml::attrFloat(pipelineNode,"blendConstant1",0.0));
                    st._blendConstants[2]   =   float(FESceneXml::attrFloat(pipelineNode,"blendConstant2",0.0));
                    st._blendConstants[3]   =   float(FESceneXml::attrFloat(pipelineNode,"blendConstant3",0.0));
                }
            }

            /// ---------- 纹理 slot:从 objects 表取回 FETexture 并挂到材质 ----------
            for (XMLNode* texNode = n->first_node("texture"); texNode; texNode = texNode->next_sibling("texture"))
            {
                if (!FESceneXml::attrBool(texNode,"present",true))
                    continue;
                const   char*   slot    =   FESceneXml::attrOf(texNode,"slot");
                if (slot == nullptr) continue;

                /// 通过 ref id 从 objects 表取 FETexture(Writer 里 FETexture 进 flat 表)
                FEUuid  texId;
                TexPtr  tex;
                if (const char* ref = FESceneXml::attrOf(texNode,"ref"))
                {
                    texId = FEUuid::from(ref);
                    auto    it  =   objects.find(texId);
                    if (it != objects.end())
                    {
                        if (auto* p = it->second->cast<FETexture>())
                            tex = SharedPtr<FETexture>(p);
                    }
                }

                /// 挂到材质对应 slot
                if (tex != nullptr)
                {
                    if      (strcmp(slot,"baseColor")     == 0) material->setBaseColorMap(tex);
                    else if (strcmp(slot,"metallicRough") == 0) material->setMetallicRoughnessMap(tex);
                    else if (strcmp(slot,"normal")        == 0) material->setNormalMap(tex);
                    else if (strcmp(slot,"occlusion")     == 0) material->setOcclusionMap(tex);
                    else if (strcmp(slot,"emissive")      == 0) material->setEmissiveMap(tex);
                    else if (strcmp(slot,"iriThickness")  == 0) material->setIriThicknessMap(tex);
                }
            }
        }
        /// <summary>
        /// 回填网格:参数化网格按几何体 + 属性组合重建顶点,否则读回缓冲与图元
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="n">网格元素</param>
        /// <param name="mesh">网格对象</param>
        /// <param name="objects">对象登记表</param>
        static  void        fillMesh(FEContext& ctx,XMLNode* n,FEMesh* mesh,FESceneXml::ObjectMap& objects)
        {
            XMLNode*    geoRef  =   FESceneXml::child(n,"geometry");
            if (geoRef != nullptr)
            {
                const   FEUuid  id  =   FESceneXml::attrUuid(geoRef,"ref");
                Attrs           inputs;
                XMLNode*        inputsNode  =   FESceneXml::child(n,"inputs");
                if (inputsNode != nullptr)
                {
                    for (XMLNode* a = inputsNode->first_node(); a != nullptr; a = a->next_sibling())
                    {
                        if (a->type() != rapidxml::node_element)
                            continue;
                        FEAttribute attr;
                        if (readAttributeDesc(a,attr))
                            inputs.push_back(attr);
                    }
                }
                FEGeometryParam*    geo =   resolve<FEGeometryParam>(objects,id).get();
                if (geo != nullptr)
                    buildFromGeometry(ctx,mesh,geo,inputs);
                else
                    ctx.log().warning("xml: mesh geometry %s not found, mesh left empty",id.toString().c_str());
            }
            else
            {
                Primitives  primitives;
                XMLNode*    buffersNode =   FESceneXml::child(n,"buffers");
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
                XMLNode*    primsNode   =   FESceneXml::child(n,"primitives");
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
