#pragma     once

#include    <string>
#include    <unordered_set>
#include    <vector>

#include    "FESceneXmlGeometry.hpp"

#include    "../../../node/FENode.hpp"
#include    "../../../node/FESkin.hpp"
#include    "../../../mesh/FEMesh.hpp"
#include    "../../../FEFileBuffer.hpp"
#include    "../../../image/FEImage.h"
#include    "../../../material/FEMaterialPBR.hpp"

namespace   FE
{
    /// <summary>
    /// 场景明文写出器:把节点树、网格、参数化几何体、PBR 材质写成可读的 XML 文本。
    /// 纹理只记录引用与采样参数,不写出任何像素数据(FEImage/FEFileBuffer 被跳过)。
    /// </summary>
    class   FESceneXmlWriter
    {
    public:
        /// <summary>
        /// 生成整份场景 XML 文本
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="roots">根对象列表</param>
        /// <returns>XML 文本</returns>
        static  String  build(FEContext& ctx,const Objects& roots)
        {
            UNUSED(ctx);
            FESceneXmlWriter    writer;
            return  writer.run(roots);
        }
    protected:
        /// <summary>
        /// 对象输出顺序:几何体 -> 材质 -> 网格 -> 骨骼数据 -> 组件 -> 其它
        /// </summary>
        enum    Category
        {
            CAT_GEOMETRY    =   0,
            CAT_MATERIAL    ,
            CAT_MESH        ,
            CAT_SKINDATA    ,
            CAT_COMPONENT   ,
            CAT_OTHER       ,
            CAT_MAX         ,
        };
    protected:
        /// <summary>
        /// 收集所有需要写出的对象并生成文本
        /// </summary>
        /// <param name="roots">根对象列表</param>
        /// <returns>XML 文本</returns>
        String  run(const Objects& roots)
        {
            for (auto& var : roots)
            {
                if (var == nullptr || !var->supportSerial())
                    continue;
                if (auto* node = dynamic_cast<FENode*>(const_cast<FEObject*>(var.get())))
                {
                    if (std::find(_rootNodes.begin(),_rootNodes.end(),node) == _rootNodes.end())
                        _rootNodes.push_back(node);
                    collectNode(node);
                }
                else
                {
                    FEObject*   object  =   const_cast<FEObject*>(var.get());
                    if (std::find(_rootOthers.begin(),_rootOthers.end(),object) == _rootOthers.end())
                        _rootOthers.push_back(object);
                    collectObject(object);
                }
            }

            std::string     out;
            out.reserve(1u << 16);
            out +=  "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n";
            out +=  "<!-- FE plain-text scene: node / mesh / geometry / material (textures are references only) -->\n";
            out +=  "<feScene version=\"1\">\n";

            writeFlatObjects(out);
            writeNodes(out);

            /// 入口列表:根对象 id
            if (!_rootNodes.empty() || !_rootOthers.empty())
            {
                FESceneXml::indent(out,1);
                out +=  "<entries>\n";
                for (auto* node : _rootNodes)
                    writeRef(out,1,node->objectId());
                for (auto* obj : _rootOthers)
                    writeRef(out,1,obj->objectId());
                FESceneXml::indent(out,1);
                out +=  "</entries>\n";
            }

            out +=  "</feScene>\n";
            return  out;
        }
        /// <summary>
        /// 写出扁平依赖对象(按类别分组,保证被引用者在引用者之前)
        /// </summary>
        /// <param name="out">输出文本</param>
        void    writeFlatObjects(std::string& out)
        {
            if (_flat.empty())
                return;
            FESceneXml::indent(out,1);
            out +=  "<objects>\n";
            for (int cat = 0; cat < CAT_MAX; ++cat)
            {
                for (auto* obj : _flat)
                {
                    if (categoryOf(obj) != cat)
                        continue;
                    writeObject(out,obj,2);
                }
            }
            FESceneXml::indent(out,1);
            out +=  "</objects>\n";
        }
        /// <summary>
        /// 写出节点树
        /// </summary>
        /// <param name="out">输出文本</param>
        void    writeNodes(std::string& out)
        {
            if (_rootNodes.empty())
                return;
            FESceneXml::indent(out,1);
            out +=  "<nodes>\n";
            for (auto* node : _rootNodes)
                writeNode(out,node,2);
            FESceneXml::indent(out,1);
            out +=  "</nodes>\n";
        }
        /// <summary>
        /// 对象分类
        /// </summary>
        /// <param name="obj">对象</param>
        /// <returns>类别</returns>
        static  Category    categoryOf(FEObject* obj)
        {
            if (dynamic_cast<FEGeometry*>(obj) != nullptr)      return  CAT_GEOMETRY;
            if (dynamic_cast<FEMaterial*>(obj) != nullptr)      return  CAT_MATERIAL;
            if (dynamic_cast<FEMesh*>(obj) != nullptr)          return  CAT_MESH;
            if (dynamic_cast<FESkinData*>(obj) != nullptr)      return  CAT_SKINDATA;
            if (dynamic_cast<FEComponent*>(obj) != nullptr)     return  CAT_COMPONENT;
            return  CAT_OTHER;
        }
        /// <summary>
        /// 收集节点依赖(网格/材质/组件)并递归子节点
        /// </summary>
        /// <param name="node">节点</param>
        void    collectNode(FENode* node)
        {
            if (node == nullptr || !_nodeSeen.insert(node).second)
                return;
            if (node->mesh() != nullptr)
                collectObject(node->mesh().get());
            if (node->material() != nullptr)
                collectObject(node->material().get());
            for (auto& com : node->components())
                collectObject(const_cast<FEComponent*>(com.get()));
            for (auto& child : node->children())
                collectNode(child.get());
        }
        /// <summary>
        /// 收集扁平对象及其依赖(几何体/骨骼数据)
        /// </summary>
        /// <param name="obj">对象</param>
        void    collectObject(FEObject* obj)
        {
            if (obj == nullptr || !obj->supportSerial())
                return;
            /// 节点只在节点树里输出,避免同一节点写出两份
            if (dynamic_cast<FENode*>(obj) != nullptr)
                return;
            /// 纹理像素来源不写出:只保留引用
            if (dynamic_cast<FEFileBuffer*>(obj) != nullptr || dynamic_cast<FEImage*>(obj) != nullptr)
                return;
            if (!_flatSeen.insert(obj).second)
                return;
            _flat.push_back(obj);

            if (auto* mesh = dynamic_cast<FEMesh*>(obj))
            {
                if (mesh->geometry() != nullptr)
                    collectObject(mesh->geometry());
            }
            else if (auto* skin = dynamic_cast<FESkin*>(obj))
            {
                if (skin->data() != nullptr)
                    collectObject(skin->data().get());
            }
        }
    public:
        /// <summary>
        /// 写出一个引用元素
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="depth">缩进层级</param>
        /// <param name="id">引用对象 id</param>
        /// <param name="tag">元素名</param>
        static  void    writeRef(std::string& out,int depth,const FEUuid& id,const char* tag = "entry")
        {
            FESceneXml::indent(out,depth);
            out +=  '<';
            out +=  tag;
            FESceneXml::attr(out,"ref",id.toString());
            out +=  "/>\n";
        }
        /// <summary>
        /// 写出对象公共头属性(clsid/class/id)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="obj">对象</param>
        static  void    writeHeader(std::string& out,FEObject* obj)
        {
            FESceneXml::attr(out,"clsid",obj->classId().toString());
            FESceneXml::attr(out,"class",obj->className());
            FESceneXml::attr(out,"id",obj->objectId().toString());
        }
    protected:
        /// <summary>
        /// 写出一个扁平对象
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="obj">对象</param>
        /// <param name="depth">缩进层级</param>
        void    writeObject(std::string& out,FEObject* obj,int depth)
        {
            if (auto* geo = dynamic_cast<FEGeometryParam*>(obj))
            {
                FESceneXml::indent(out,depth);
                out +=  "<geometry";
                writeHeader(out,obj);
                out +=  ">\n";
                sceneXmlGeometry::writeGeometryParam(out,geo,depth + 1);
                if (auto* svg = dynamic_cast<FEGeometrySVG*>(geo))
                    writeSvgSource(out,svg,depth + 1);
                FESceneXml::indent(out,depth);
                out +=  "</geometry>\n";
                return;
            }
            if (auto* material = dynamic_cast<FEMaterialPBR*>(obj))
            {
                writeMaterial(out,material,depth);
                return;
            }
            if (auto* mesh = dynamic_cast<FEMesh*>(obj))
            {
                writeMesh(out,mesh,depth);
                return;
            }
            if (auto* data = dynamic_cast<FESkinData*>(obj))
            {
                writeSkinData(out,data,depth);
                return;
            }
            if (auto* skin = dynamic_cast<FESkin*>(obj))
            {
                FESceneXml::indent(out,depth);
                out +=  "<skin";
                writeHeader(out,obj);
                out +=  ">\n";
                if (skin->data() != nullptr)
                    writeRef(out,depth + 1,skin->data()->objectId(),"data");
                FESceneXml::indent(out,depth + 1);
                out +=  "<flags";
                FESceneXml::attrValue(out,"cpuSkin",skin->cpuSkin());
                out +=  "/>\n";
                FESceneXml::indent(out,depth);
                out +=  "</skin>\n";
                return;
            }
            /// 其它类型:只写对象头,参数无法明文描述
            FESceneXml::indent(out,depth);
            out +=  "<object";
            writeHeader(out,obj);
            FESceneXml::attr(out,"note","properties not exported");
            out +=  "/>\n";
        }
        /// <summary>
        /// 写出 SVG 源文本(CDATA,避免转义)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="svg">SVG 几何体</param>
        /// <param name="depth">缩进层级</param>
        void    writeSvgSource(std::string& out,FEGeometrySVG* svg,int depth)
        {
            const   String& source  =   svg->source();
            if (source.empty())
                return;
            FESceneXml::indent(out,depth);
            out +=  "<source><![CDATA[";
            out +=  source;
            out +=  "]]></source>\n";
        }
        /// <summary>
        /// 写出 PBR 材质
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="material">材质</param>
        /// <param name="depth">缩进层级</param>
        void    writeMaterial(std::string& out,FEMaterialPBR* material,int depth)
        {
            FESceneXml::indent(out,depth);
            out +=  "<material";
            writeHeader(out,material);
            out +=  ">\n";

            const   auto&   pbr     =   material->data()._value;
            FESceneXml::indent(out,depth + 1);
            out +=  "<pbr";
            FESceneXml::attrValue(out,"emissive",        pbr._emissive);
            FESceneXml::attrValue(out,"diffuse",         pbr._diffuse);
            FESceneXml::attrValue(out,"specular",        pbr._spacular);
            FESceneXml::attrValue(out,"roughness",       pbr._roughness);
            FESceneXml::attrValue(out,"metallic",        pbr._metallic);
            FESceneXml::attrValue(out,"transmission",    pbr._transmission._factor);
            FESceneXml::attrValue(out,"iriFactor",       pbr._iri._factor);
            FESceneXml::attrValue(out,"iriIor",          pbr._iri._ior);
            FESceneXml::attrValue(out,"iriThicknessMin", pbr._iri._thicknessMin);
            FESceneXml::attrValue(out,"iriThicknessMax", pbr._iri._thicknessMax);
            FESceneXml::attrValue(out,"clearcoatStrength",  pbr._clearcoat._strength);
            FESceneXml::attrValue(out,"clearcoatRoughness", pbr._clearcoat._roughness);
            FESceneXml::attrValue(out,"volumeColorR",    pbr._volume._colorR);
            FESceneXml::attrValue(out,"volumeColorG",    pbr._volume._colorG);
            FESceneXml::attrValue(out,"volumeColorB",    pbr._volume._colorB);
            FESceneXml::attrValue(out,"volumeThickness", pbr._volume._thickness);
            FESceneXml::attrValue(out,"volumeDistance",  pbr._volume._distance);
            out +=  "/>\n";

            const   auto&   tex =   material->texParams()._value;
            FESceneXml::indent(out,depth + 1);
            out +=  "<texParams";
            FESceneXml::attrValue(out,"flags",              tex._flags);
            FESceneXml::attrValue(out,"normalScale",        tex._normalScale);
            FESceneXml::attrValue(out,"occlusionStrength",  tex._occlusionStrength);
            FESceneXml::attrValue(out,"emissiveStrength",   tex._emissiveStrength);
            FESceneXml::attrValue(out,"transmissionFactor", tex._transmissionFactor);
            FESceneXml::attrValue(out,"clearcoatStrength",  tex._clearcoatStrength);
            FESceneXml::attrValue(out,"clearcoatRoughness", tex._clearcoatRoughness);
            FESceneXml::attrValue(out,"iriFactor",          tex._iriFactor);
            FESceneXml::attrValue(out,"iriIor",             tex._iriIor);
            FESceneXml::attrValue(out,"iriTmin",            tex._iriTmin);
            FESceneXml::attrValue(out,"iriTmax",            tex._iriTmax);
            FESceneXml::attrValue(out,"aoTexCoord",         tex._aoTexCoord);
            out +=  "/>\n";

            FESceneXml::indent(out,depth + 1);
            out +=  "<pipeline";
            FESceneXml::attr(out,"prefix",material->pipelinePrefix());
            FESceneXml::attrValue(out,"doubleSided",material->doubleSided());
            FESceneXml::attrValue(out,"alphaBlend",material->isTransparent());
            /// 只写出被显式覆盖的材质状态,未写出的字段读取时保持"继承管线"
            const   auto&   st  =   material->renderState();
            if (st._cullMode >= 0)          FESceneXml::attrValue(out,"cullMode",st._cullMode);
            if (st._depthTest >= 0)         FESceneXml::attrValue(out,"depthTest",st._depthTest);
            if (st._depthWrite >= 0)        FESceneXml::attrValue(out,"depthWrite",st._depthWrite);
            if (st._depthCompare != FEDC_INHERIT)
                FESceneXml::attrValue(out,"depthCompare",st._depthCompare);
            if (st._depthBias >= 0)
            {
                FESceneXml::attrValue(out,"depthBias",st._depthBias);
                FESceneXml::attrValue(out,"depthBiasConstant",st._depthBiasConstant);
                FESceneXml::attrValue(out,"depthBiasSlope",st._depthBiasSlope);
                FESceneXml::attrValue(out,"depthBiasClamp",st._depthBiasClamp);
            }
            if (st._depthBounds >= 0)
            {
                FESceneXml::attrValue(out,"depthBounds",st._depthBounds);
                FESceneXml::attrValue(out,"depthBoundsMin",st._depthBoundsMin);
                FESceneXml::attrValue(out,"depthBoundsMax",st._depthBoundsMax);
            }
            if (st._stencilEnable >= 0)
            {
                FESceneXml::attrValue(out,"stencilEnable",st._stencilEnable);
                FESceneXml::attrValue(out,"stencilCompare",st._stencil._compare);
                FESceneXml::attrValue(out,"stencilFail",st._stencil._failOp);
                FESceneXml::attrValue(out,"stencilDepthFail",st._stencil._depthFailOp);
                FESceneXml::attrValue(out,"stencilPass",st._stencil._passOp);
                FESceneXml::attrValue(out,"stencilReadMask",st._stencil._readMask);
                FESceneXml::attrValue(out,"stencilWriteMask",st._stencil._writeMask);
                FESceneXml::attrValue(out,"stencilReference",st._stencil._reference);
            }
            if (st._blend >= 0)             FESceneXml::attrValue(out,"blend",st._blend);
            if (st._premultipliedAlpha >= 0)
                FESceneXml::attrValue(out,"premultipliedAlpha",st._premultipliedAlpha);
            if (st._blendSrcColor >= 0)     FESceneXml::attrValue(out,"blendSrcColor",st._blendSrcColor);
            if (st._blendDstColor >= 0)     FESceneXml::attrValue(out,"blendDstColor",st._blendDstColor);
            if (st._blendColorOp >= 0)      FESceneXml::attrValue(out,"blendColorOp",st._blendColorOp);
            if (st._blendSrcAlpha >= 0)     FESceneXml::attrValue(out,"blendSrcAlpha",st._blendSrcAlpha);
            if (st._blendDstAlpha >= 0)     FESceneXml::attrValue(out,"blendDstAlpha",st._blendDstAlpha);
            if (st._blendAlphaOp >= 0)      FESceneXml::attrValue(out,"blendAlphaOp",st._blendAlphaOp);
            if (st._fillMode >= 0)          FESceneXml::attrValue(out,"fillMode",st._fillMode);
            if (st._frontFace >= 0)         FESceneXml::attrValue(out,"frontFace",st._frontFace);
            if (st._lineWidth > 0.0f)       FESceneXml::attrValue(out,"lineWidth",st._lineWidth);
            if (st._colorWriteMask >= 0)
                FESceneXml::attrValue(out,"colorWriteMask",st._colorWriteMask);
            /// 混合常量仅在非全零(被显式设置)时写出,避免污染默认材质节点
            if (st._blendConstants[0] != 0.0f || st._blendConstants[1] != 0.0f
                || st._blendConstants[2] != 0.0f || st._blendConstants[3] != 0.0f)
            {
                FESceneXml::attrValue(out,"blendConstant0",st._blendConstants[0]);
                FESceneXml::attrValue(out,"blendConstant1",st._blendConstants[1]);
                FESceneXml::attrValue(out,"blendConstant2",st._blendConstants[2]);
                FESceneXml::attrValue(out,"blendConstant3",st._blendConstants[3]);
            }
            out +=  "/>\n";

            writeTextureSlot(out,material,"baseColor",      material->baseColorMap(),       depth + 1);
            writeTextureSlot(out,material,"metallicRough",  material->metallicRoughnessMap(),depth + 1);
            writeTextureSlot(out,material,"normal",         material->normalMap(),         depth + 1);
            writeTextureSlot(out,material,"occlusion",      material->occlusionMap(),      depth + 1);
            writeTextureSlot(out,material,"emissive",       material->emissiveMap(),       depth + 1);
            writeTextureSlot(out,material,"iriThickness",   material->iriThicknessMap(),   depth + 1);

            FESceneXml::indent(out,depth);
            out +=  "</material>\n";
        }
        /// <summary>
        /// 写出一个贴图槽位:只记录来源对象引用与采样参数,不写出像素
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="material">所属材质</param>
        /// <param name="slot">槽位名</param>
        /// <param name="tex">贴图</param>
        /// <param name="depth">缩进层级</param>
        void    writeTextureSlot(std::string& out,FEMaterialPBR* material,const char* slot,const TexPtr& tex,int depth)
        {
            UNUSED(material);
            const   Object  source  =   (tex != nullptr) ? tex->source() : Object();
            FESceneXml::indent(out,depth);
            out +=  "<texture";
            FESceneXml::attr(out,"slot",slot);
            if (source == nullptr)
            {
                FESceneXml::attrValue(out,"present",false);
                out +=  "/>\n";
                return;
            }
            FESceneXml::attrValue(out,"present",true);
            FESceneXml::attr(out,"ref",source->objectId().toString());
            FESceneXml::attr(out,"class",source->className());
            const   auto&   ci  =   tex->cInfo();
            FESceneXml::attrValue(out,"mag",        uint32(ci._magFilter));
            FESceneXml::attrValue(out,"min",        uint32(ci._minFilter));
            FESceneXml::attrValue(out,"address",    uint32(ci._addressMode));
            FESceneXml::attrValue(out,"mips",       uint32(ci._mips));
            FESceneXml::attr(out,"note","pixels not exported");
            out +=  "/>\n";
        }
        /// <summary>
        /// 写出网格(参数化网格只写几何体引用与属性组合,否则写顶点缓冲与图元)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="mesh">网格</param>
        /// <param name="depth">缩进层级</param>
        void    writeMesh(std::string& out,FEMesh* mesh,int depth)
        {
            FESceneXml::indent(out,depth);
            out +=  "<mesh";
            writeHeader(out,mesh);
            out +=  ">\n";

            FEGeometry* geometry    =   mesh->geometry();
            if (geometry != nullptr)
            {
                writeRef(out,depth + 1,geometry->objectId(),"geometry");
                FESceneXml::indent(out,depth + 1);
                out +=  "<inputs>\n";
                for (auto& attr : mesh->inputs())
                    writeAttribute(out,attr,nullptr,0,depth + 2);
                FESceneXml::indent(out,depth + 1);
                out +=  "</inputs>\n";
            }
            else
            {
                const   auto&   buffers =   mesh->buffers();
                if (!buffers.empty())
                {
                    FESceneXml::indent(out,depth + 1);
                    out +=  "<buffers>\n";
                    for (auto& var : buffers)
                        writeAttribute(out,var.attr(),var.data(),var.length(),depth + 2);
                    FESceneXml::indent(out,depth + 1);
                    out +=  "</buffers>\n";
                }
                const   auto&   primitives  =   mesh->primitives();
                if (!primitives.empty())
                {
                    FESceneXml::indent(out,depth + 1);
                    out +=  "<primitives>\n";
                    for (auto& var : primitives)
                        writePrimitive(out,const_cast<FEPrimitive*>(var.get()),depth + 2);
                    FESceneXml::indent(out,depth + 1);
                    out +=  "</primitives>\n";
                }
            }

            FESceneXml::indent(out,depth);
            out +=  "</mesh>\n";
        }
        /// <summary>
        /// 写出一个顶点属性(可选带数据文本)
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="attr">属性标识</param>
        /// <param name="data">数据指针,为空时只写属性描述</param>
        /// <param name="length">数据字节数</param>
        /// <param name="depth">缩进层级</param>
        void    writeAttribute(std::string& out,const FEAttribute& attr,const uint8* data,uint64 length,int depth)
        {
            FESceneXml::indent(out,depth);
            out +=  "<attribute";
            FESceneXml::attr(out,"slot",FEInputSlotHelper::enumOfName(attr.slot()));
            FESceneXml::attr(out,"format",FEFormatHelper::enumName(attr.format()));
            if (data == nullptr || length == 0)
            {
                out +=  "/>\n";
                return;
            }
            const   FESceneXml::BufferLayout    layout  =   FESceneXml::bufferLayout(attr.format());
            FESceneXml::attr(out,"encoding",FESceneXml::encName(layout._enc));
            FESceneXml::attrValue(out,"count",uint32(layout._stride ? length / layout._stride : length));
            FESceneXml::attrValue(out,"bytes",uint64(length));
            out +=  ">";
            std::string     text;
            if (FESceneXml::writeBufferText(text,attr.format(),data,length) && !text.empty())
            {
                out +=  '\n';
                out +=  text;
                out +=  '\n';
            }
            FESceneXml::indent(out,depth);
            out +=  "</attribute>\n";
        }
        /// <summary>
        /// 写出一个图元
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="pri">图元</param>
        /// <param name="depth">缩进层级</param>
        void    writePrimitive(std::string& out,FEPrimitive* pri,int depth)
        {
            if (pri == nullptr)
                return;
            FESceneXml::indent(out,depth);
            out +=  "<primitive";
            FESceneXml::attr(out,"clsid",pri->classId().toString());
            FESceneXml::attr(out,"class",pri->className());
            FESceneXml::attr(out,"topology",nameOfEnum(pri->primitive()));
            FESceneXml::attrValue(out,"draw",uint32(pri->type()));
            FESceneXml::attrValue(out,"vertexOffset",int32(pri->vertexOffset()));

            if (auto* array = dynamic_cast<FEDrawArray*>(pri))
            {
                FESceneXml::attrValue(out,"start",array->start());
                FESceneXml::attrValue(out,"count",array->count());
                out +=  "/>\n";
                return;
            }
            if (auto* elems = dynamic_cast<FEDrawElementUint8*>(pri))
            {
                writeIndices(out,elems->index(),elems->indexOffset(),depth);
                return;
            }
            if (auto* elems16 = dynamic_cast<FEDrawElementUint16*>(pri))
            {
                writeIndices(out,elems16->index(),elems16->indexOffset(),depth);
                return;
            }
            if (auto* elems32 = dynamic_cast<FEDrawElementUint32*>(pri))
            {
                writeIndices(out,elems32->index(),elems32->indexOffset(),depth);
                return;
            }
            out +=  "/>\n";
        }
        /// <summary>
        /// 写出索引数组
        /// </summary>
        /// <typeparam name="T">索引容器类型</typeparam>
        /// <param name="out">输出文本</param>
        /// <param name="indices">索引数组</param>
        /// <param name="indexOffset">索引偏移</param>
        /// <param name="depth">缩进层级</param>
        template<class T>
        void    writeIndices(std::string& out,const T& indices,uint indexOffset,int depth)
        {
            FESceneXml::attrValue(out,"indexOffset",indexOffset);
            FESceneXml::attrValue(out,"count",uint32(indices.size()));
            if (indices.empty())
            {
                out +=  "/>\n";
                return;
            }
            out +=  ">\n";
            FESceneXml::indent(out,depth + 1);
            out +=  "<index>";
            std::string     text;
            text.reserve(indices.size() * 4);
            for (size_t i = 0; i < indices.size(); ++i)
            {
                if (i)
                    text += ' ';
                FESceneXml::number(text,uint32(indices[i]));
            }
            out +=  '\n';
            out +=  text;
            out +=  '\n';
            FESceneXml::indent(out,depth + 1);
            out +=  "</index>\n";
            FESceneXml::indent(out,depth);
            out +=  "</primitive>\n";
        }
        /// <summary>
        /// 写出共享骨骼数据
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="data">骨骼数据</param>
        /// <param name="depth">缩进层级</param>
        void    writeSkinData(std::string& out,FESkinData* data,int depth)
        {
            FESceneXml::indent(out,depth);
            out +=  "<skinData";
            writeHeader(out,data);
            out +=  ">\n";

            std::string     matrix;
            FESceneXml::value(matrix,data->worldRotation());
            FESceneXml::indent(out,depth + 1);
            out +=  "<worldRotation>";
            out +=  matrix;
            out +=  "</worldRotation>\n";

            for (auto& bone : data->bones())
            {
                std::string     bind;
                FESceneXml::value(bind,bone.inverseBind);
                FESceneXml::indent(out,depth + 1);
                out +=  "<bone";
                if (bone.node != nullptr)
                    FESceneXml::attr(out,"joint",bone.node->objectId().toString());
                FESceneXml::attr(out,"inverseBind",bind);
                out +=  "/>\n";
            }

            FESceneXml::indent(out,depth);
            out +=  "</skinData>\n";
        }
        /// <summary>
        /// 写出一个节点及其子树
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="node">节点</param>
        /// <param name="depth">缩进层级</param>
        void    writeNode(std::string& out,FENode* node,int depth)
        {
            FESceneXml::indent(out,depth);
            out +=  "<node";
            writeHeader(out,node);
            if (node->nameIsValid())
                FESceneXml::attr(out,"name",node->name());
            FESceneXml::attrValue(out,"flags",uint32(node->flags().data()));
            FESceneXml::attrValue(out,"color",node->color());
            FESceneXml::attrValue(out,"translation",node->localTranslation());
            FESceneXml::attrValue(out,"rotation",node->localRotation());
            FESceneXml::attrValue(out,"scaling",node->localScaling());
            if (node->localEulerValid())
                FESceneXml::attrValue(out,"euler",node->localEuler());
            if (node->hasRotationCenter())
                FESceneXml::attrValue(out,"center",node->rotationCenter());

            const   bool    hasRef      =   node->mesh() != nullptr
                                        ||  node->material() != nullptr
                                        ||  !node->components().empty();
            const   bool    hasChild    =   !node->children().empty();
            if (!hasRef && !hasChild)
            {
                out +=  "/>\n";
                return;
            }
            out +=  ">\n";
            if (node->mesh() != nullptr)
                writeRef(out,depth + 1,node->mesh()->objectId(),"mesh");
            if (node->material() != nullptr)
                writeRef(out,depth + 1,node->material()->objectId(),"material");
            for (auto& com : node->components())
            {
                if (com == nullptr)
                    continue;
                writeRef(out,depth + 1,com->objectId(),"component");
            }
            if (hasChild)
            {
                FESceneXml::indent(out,depth + 1);
                out +=  "<children>\n";
                for (auto& child : node->children())
                    writeNode(out,child.get(),depth + 2);
                FESceneXml::indent(out,depth + 1);
                out +=  "</children>\n";
            }
            FESceneXml::indent(out,depth);
            out +=  "</node>\n";
        }
    protected:
        /// <summary>
        /// 根节点列表
        /// </summary>
        std::vector<FENode*>        _rootNodes;
        /// <summary>
        /// 非节点的根对象
        /// </summary>
        std::vector<FEObject*>      _rootOthers;
        /// <summary>
        /// 扁平对象列表(保持收集顺序)
        /// </summary>
        std::vector<FEObject*>      _flat;
        /// <summary>
        /// 扁平对象去重集合
        /// </summary>
        std::unordered_set<FEObject*>   _flatSeen;
        /// <summary>
        /// 已处理节点去重集合
        /// </summary>
        std::unordered_set<FENode*>     _nodeSeen;
    };
}
