#pragma     once

#include    <cstdio>
#include    <filesystem>
#include    <string>
#include    <unordered_map>
#include    <unordered_set>
#include    <vector>

#include    "FESceneXmlGeometry.hpp"
#include    "FESceneXmlComponent.hpp"
#include    "../../model/fepj/FEFormatFepjWriter.hpp"

#include    "../../../stream/FEXMLWriter.hpp"

#include    "../../../node/FENode.hpp"
#include    "../../../node/FESkin.hpp"
#include    "../../../mesh/FEMesh.hpp"
#include    "../../../FEFileBuffer.hpp"
#include    "../../../image/FEImage.h"
#include    "../../../material/FEMaterialPBR.hpp"
#include    "../../../FEMd5Key.hpp"

namespace   FE
{
    /// <summary>
    /// 纹理资源落盘通道:负责把 FETexture._source(FEFileBuffer 原始字节或 FEImage 像素)
    /// 写进 XML 同级目录下的 texture/ 子目录,并返回相对引用路径。
    /// 文件类型纹理:保留原始扩展名;buffer 类型:用 MD5 作文件名 + .bin 扩展名。
    /// 写入失败时不抛异常,返回空字符串,由调用方决定降级策略。
    /// </summary>
    class   FEXmlResourceSink
    {
    public:
        /// <summary>
        /// 构造资源落盘通道
        /// </summary>
        /// <param name="xmlPath">XML 文件将要写入的完整路径(决定 baseDir / textureDir)</param>
        FEXmlResourceSink(const std::filesystem::path& xmlPath)
            : _baseDir      (xmlPath.parent_path())
            , _textureDir   (_baseDir / "texture")
        {
            /// 尝试创建 texture 子目录;目录已存在或创建失败都不抛异常,
            /// 后续写入文件时再做最终检查
            std::error_code ec;
            std::filesystem::create_directories(_textureDir,ec);
            _dirReady   =   !ec;
        }

        /// <summary>
        /// 从 FETexture._source 落地纹理并返回相对引用路径。
        /// 识别 FEFileBuffer(原始压缩字节如 .png/.jpg)和 FEImage(CPU 解码图像像素)两种来源。
        /// </summary>
        /// <param name="source">FETexture._source 对象,可能是 FEFileBuffer 或 FEImage</param>
        /// <returns>相对 XML 的引用路径(如 "texture/md5.png" 或 "texture/md5.bin");
        ///          写入失败或 source 为空时返回空串</returns>
        String  saveTexture(const Object& source)
        {
            if (!source)
                return  {};
            try
            {
                /// ------- 分支 A:FEFileBuffer(原始压缩文件字节) -------
                if (auto* fb = dynamic_cast<const FEFileBuffer*>(source.get()))
                    return  saveFromFileBuffer(*const_cast<FEFileBuffer*>(fb));
                /// ------- 分支 B:FEImage(CPU 解码图像,多 layer 缓冲) -------
                if (auto* img = dynamic_cast<const FEImage*>(source.get()))
                    return  saveFromImage(*const_cast<FEImage*>(img));
            }
            catch (...)
            {
                /// 任何意外异常(IO 失败、MD5 计算异常等)都降级返回空串,
                /// 不中断 XML 主流程;source 对象仍会以 ref id 形式写入 XML
            }
            return  {};
        }

        bool    isDirReady()   const   { return  _dirReady; }
        const   auto&   baseDir()      const   { return  _baseDir; }
        const   auto&   textureDir()   const   { return  _textureDir; }

    private:
        /// 目录创建结果缓存
        bool                                _dirReady   =   false;
        /// XML 所在目录
        std::filesystem::path               _baseDir;
        /// 纹理落地子目录(固定名 texture)
        std::filesystem::path               _textureDir;
        /// 同一字节内容只落盘一次的去重:key = md5 -> 已落地相对路径
        std::unordered_map<FEMd5Key,String> _saved;

        /// <summary>
        /// FEFileBuffer 路径:读原始字节,算 MD5,固定落 .bin(扩展名推断后续补)
        /// </summary>
        String  saveFromFileBuffer(const FEFileBuffer& fb)
        {
            const   size_t  sz  =   (size_t)fb.length();
            if (sz == 0 || fb.data() == nullptr)
                return  {};
            const   FEMd5Key    md5     =   FEMD5::fromBuffer(fb.data(),(unsigned)sz);
            auto    it  =   _saved.find(md5);
            if (it != _saved.end())
                return  it->second;

            char    md5Hex[33] = {};
            md5.toString2(md5Hex);

            /// 简化:固定 .bin,扩展名推断(FEFileBuffer.filePath)待后续补
            const   String  ext = ".bin";
            std::string     destName = std::string(md5Hex) + ext.c_str();
            std::filesystem::path   dest    =   _textureDir / destName;
            if (writeBytesToFile(dest,fb.data(),sz))
            {
                String  rel = "texture/" + String(destName.c_str());
                _saved[md5] = rel;
                return  rel;
            }
            return  {};
        }

        /// <summary>
        /// FEImage 路径:把所有 layer + mip 缓冲拼接后算 MD5,落为 .bin 原始像素容器
        /// </summary>
        String  saveFromImage(const FEImage& img)
        {
            /// FEImage 的像素散在 _buffers 里(每个 layer 一个 FEBuffer)
            /// 这里策略:把所有 buffer 的字节按顺序拼接,算 MD5,整个拼成一个 .bin 存
            const auto& cInfo = img.cInfo();
            uint64  total   =   0;
            for (auto& b : cInfo._buffers)
                if (b) total += b->length();
            if (total == 0)
                return  {};

            std::vector<uint8> packed;
            packed.reserve((size_t)total);
            for (auto& b : cInfo._buffers)
                if (b && b->data())
                    packed.insert(packed.end(),b->data(),b->data() + b->length());

            const   FEMd5Key    md5     =   FEMD5::fromBuffer(packed.data(),(unsigned)packed.size());
            auto    it  =   _saved.find(md5);
            if (it != _saved.end())
                return  it->second;

            char    md5Hex[33] = {};
            md5.toString2(md5Hex);
            std::string     destName = std::string(md5Hex) + ".bin";
            std::filesystem::path   dest    =   _textureDir / destName;
            if (writeBytesToFile(dest,packed.data(),packed.size()))
            {
                String  rel = "texture/" + String(destName.c_str());
                _saved[md5] = rel;
                return  rel;
            }
            return  {};
        }

        /// <summary>
        /// 低级写文件:返回 true 表示写入成功
        /// </summary>
        static  bool    writeBytesToFile(const std::filesystem::path& dest,const uint8* data,size_t sz)
        {
            if (data == nullptr || sz == 0) return false;
            try
            {
                FILE*   fp  =   _wfopen(dest.c_str(),L"wb");
                if (fp == nullptr)
                    return  false;
                const   auto    n   =   fwrite(data,1,(size_t)sz,fp);
                fclose(fp);
                return  n == sz;
            }
            catch (...) { return false; }
        }
    };

    /// <summary>
    /// XML 写出上下文:统一封装输出缓冲、缩进、资源落盘通道。
    /// 所有序列化函数都通过这个上下文读写状态,避免全局变量。
    /// </summary>
    struct  FEXmlWriteCtx
    {
        std::string&                out;        ///< 输出缓冲(引用外部 std::string)
        int                         depth       =   0;
        FEXmlResourceSink*          resource    =   nullptr;   ///< 纹理落盘通道(可为空)
    };

    /// <summary>
    /// 场景明文写出器:把节点树、网格、参数化几何体、PBR 材质写成可读的 XML 文本。
    /// 纹理资源会自动落盘到 XML 同级目录的 texture/ 子目录(见 FEXmlResourceSink)。
    /// </summary>
    class   FESceneXmlWriter
    {
    public:
        /// <summary>
        /// 生成整份场景 XML 文本,不落地纹理(向后兼容)
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="roots">根对象列表</param>
        /// <returns>XML 文本</returns>
        static  String  build(FEContext& ctx,const Objects& roots)
        {
            FESceneXmlWriter    writer;
            return  writer.run(roots,nullptr);
        }

        /// <summary>
        /// 生成整份场景 XML 文本并落地纹理到指定目录
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="roots">根对象列表</param>
        /// <param name="xmlPath">XML 文件完整路径(决定纹理落盘的 baseDir),传空则不落地</param>
        /// <returns>XML 文本</returns>
        static  String  build(FEContext& ctx,const Objects& roots,const std::filesystem::path& xmlPath)
        {
            UNUSED(ctx);
            FESceneXmlWriter    writer;
            FEXmlResourceSink   sink(xmlPath);
            return  writer.run(roots,&sink);
        }

    protected:
        /// <summary>
        /// 对象输出顺序:几何体 -> 材质 -> 网格 -> 骨骼数据 -> 轨道 -> 剪辑 -> 组件 -> 其它
        /// </summary>
        enum    Category
        {
            CAT_GEOMETRY    =   0,
            CAT_MATERIAL    ,
            CAT_MESH        ,
            CAT_SKINDATA    ,
            CAT_TRACK       ,
            CAT_ANIMCLIP    ,
            CAT_COMPONENT   ,
            CAT_OTHER       ,
            CAT_MAX         ,
        };
    protected:
        /// <summary>
        /// 收集所有需要写出的对象并生成文本
        /// </summary>
        /// <param name="roots">根对象列表</param>
        /// <param name="resource">纹理落盘通道(可为空)</param>
        /// <returns>XML 文本</returns>
        String  run(const Objects& roots,FEXmlResourceSink* resource)
        {
            _resource   =   resource;

            /// 复用 .fepj 的依赖收集:对象图拓扑与二进制 100% 一致
            ObjectUSet  objectSet;
            Objects     depends;
            for (auto& var : roots)
            {
                if (var == nullptr || !var->supportSerial())
                    continue;
                FEFormatFepjWriter::collectDepends(var,objectSet,depends);

                /// 记录根节点 / 根对象(入口列表 & 节点树段)
                if (auto* node = dynamic_cast<FENode*>(const_cast<FEObject*>(var.get())))
                {
                    if (std::find(_rootNodes.begin(),_rootNodes.end(),node) == _rootNodes.end())
                        _rootNodes.push_back(node);
                }
                else
                {
                    FEObject*   obj =   const_cast<FEObject*>(var.get());
                    if (std::find(_rootOthers.begin(),_rootOthers.end(),obj) == _rootOthers.end())
                        _rootOthers.push_back(obj);
                }
            }

            /// depends 是倒序(最被依赖的在前),反转后按 Category 分类
            for (auto it = depends.rbegin(); it != depends.rend(); ++it)
            {
                auto*   obj =   it->get();
                if (dynamic_cast<FENode*>(obj) != nullptr)
                    continue;                   ///< 节点不进 <objects> 段,只进 <nodes> 段
                if (dynamic_cast<FEFileBuffer*>(obj) != nullptr
                 || dynamic_cast<FEImage*>(obj) != nullptr)
                    continue;                   ///< 纹理:只写 ref,不序列化像素(已由 FEXmlResourceSink 落地)
                if (auto* t = dynamic_cast<FETexture*>(obj))
                {
                    /// FETexture 进 flat 表但跳过 source 像素(source 由 sink 落地)
                    pushFlat(t);
                    continue;
                }
                pushFlat(obj);
            }
            /// 根对象里的非节点也进 flat
            for (auto* obj : _rootOthers)
                pushFlat(obj);

            std::string     out;
            out.reserve(1u << 16);
            out +=  "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n";
            out +=  "<!-- FE plain-text scene: node / mesh / geometry / material / textures -->\n";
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
            if (dynamic_cast<FEKeyFrameTrack*>(obj) != nullptr) return  CAT_TRACK;
            if (dynamic_cast<FEAnimClip*>(obj) != nullptr)      return  CAT_ANIMCLIP;
            if (dynamic_cast<FEComponent*>(obj) != nullptr)     return  CAT_COMPONENT;
            return  CAT_OTHER;
        }
        /// <summary>
        /// 安全地把一个对象登记到扁平列表(去重 + 合法性检查)
        /// </summary>
        /// <param name="obj">对象指针</param>
        void    pushFlat(FEObject* obj)
        {
            if (obj == nullptr || !obj->supportSerial())
                return;
            if (!_flatSeen.insert(obj).second)
                return;
            _flat.push_back(obj);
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
                rapidxml::xml_document<> doc;
                FEContext&  ctx = FEContext::instance();
                FEXMLWriter writer(ctx,doc,true);    ///< asAttr=true:扁平 attribute
                auto*       elem = writer.serializeObject(skin,0,{},
                                                         nullptr,true,true);
                if (elem != nullptr)
                {
                    out += FEXMLWriter::renderElement(elem,depth * 2);
                    return;
                }
                /// 降级:原手写路径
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
            if (auto* anim = dynamic_cast<FEAnimation*>(obj))
            {
                rapidxml::xml_document<> doc;
                FEContext&  ctx = FEContext::instance();
                FEXMLWriter writer(ctx,doc,true);    ///< asAttr=true:扁平 attribute
                auto*       elem = writer.serializeObject(anim,0,{},
                                                         "animation",   ///< elementName:手写用小写
                                                         true,          ///< includeClass
                                                         false);        ///< name 由 serializeTraits 输出(来自 _name)
                if (elem != nullptr)
                {
                    out += FEXMLWriter::renderElement(elem,depth * 2);
                    return;
                }
                /// 降级:原手写路径
                FESceneXmlComponent::writeComponent(out,anim,depth);
                return;
            }
            if (auto* track = dynamic_cast<FEKeyFrameTrack*>(obj))
            {
                FESceneXmlComponent::writeKeyFrameTrack(out,track,depth);
                return;
            }
            if (auto* clip = dynamic_cast<FEAnimClip*>(obj))
            {
                FESceneXmlComponent::writeAnimClip(out,clip,depth);
                return;
            }
            if (auto* com = dynamic_cast<FEComponent*>(obj))
            {
                FESceneXmlComponent::writeComponent(out,com,depth);
                return;
            }
            /// 其它类型: 优先用 serializeTraits Tag 字段输出(attribute 模式),
            ///         serializeTraits 无字段时降级为只写对象头 + note
            {
                rapidxml::xml_document<> doc;
                FEContext&      ctx =   FEContext::instance();
                FEXMLWriter     writer(ctx,doc,true);   ///< asAttr=true:扁平 attribute 格式
                auto*           elem =   writer.serializeObject(obj,0,{},
                                                              nullptr,        ///< elementName 默认类名
                                                              true,           ///< includeClass=true(手写格式)
                                                              true);          ///< includeName=true(手写格式)
                if (elem != nullptr)
                {
                    out +=  FEXMLWriter::renderElement(elem,depth * 2);   ///< depth=层级, 每层 2 空格
                    return;
                }
                /// serializeObject 返回 null, 降级
                FESceneXml::indent(out,depth);
                out +=  "<object";
                writeHeader(out,obj);
                FESceneXml::attr(out,"note","serializeObject failed");
                out +=  "/>\n";
                return;
            }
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

            /// 纹理落地:通过资源通道把 source 写进 texture/ 目录,返回相对路径
            if (_resource != nullptr && _resource->isDirReady())
            {
                String  src =   _resource->saveTexture(source);
                if (!src.empty())
                    FESceneXml::attr(out,"src",src);
            }
            out +=  "/>\n";
        }
        /// <summary>
        /// 写出网格(参数化网格只写几何体引用与属性组合,否则写顶点缓冲与图元)。
        /// 全部通过 FEXMLWriter 标准接口建元素/设属性/加文本,不再手工拼字符串
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="mesh">网格</param>
        /// <param name="depth">缩进层级</param>
        void    writeMesh(std::string& out,FEMesh* mesh,int depth)
        {
            if (mesh == nullptr)
                return;

            rapidxml::xml_document<>    doc;
            FEContext&  ctx =   FEContext::instance();
            FEXMLWriter writer(ctx,doc);        ///< 外部文档: 建完 DOM 后按层级渲染

            writer.beginElement("mesh");
            writer.setAttribute("clsid",mesh->classId().toString().c_str());
            writer.setAttribute("class",mesh->className());
            writer.setAttribute("id",   mesh->objectId().toString().c_str());

            FEGeometry* geometry    =   mesh->geometry();
            if (geometry != nullptr)
            {
                writer.beginElement("geometry");
                writer.setAttribute("ref",geometry->objectId().toString().c_str());
                writer.endElement();

                writer.beginElement("inputs");
                for (auto& attr : mesh->inputs())
                    writeAttribute(writer,attr,nullptr,0);
                writer.endElement();
            }
            else
            {
                const   auto&   buffers =   mesh->buffers();
                if (!buffers.empty())
                {
                    writer.beginElement("buffers");
                    for (auto& var : buffers)
                    {
                        /// 缓冲区可能为空(仅登记属性),此时只写属性描述
                        if (var.buffer() == nullptr)
                        {
                            writeAttribute(writer,var.attr(),nullptr,0);
                            continue;
                        }
                        writeAttribute(writer,var.attr(),var.data(),var.length());
                    }
                    writer.endElement();
                }
                const   auto&   primitives  =   mesh->primitives();
                if (!primitives.empty())
                {
                    writer.beginElement("primitives");
                    for (auto& var : primitives)
                        writePrimitive(writer,const_cast<FEPrimitive*>(var.get()));
                    writer.endElement();
                }
            }

            writer.endElement();
            out +=  FEXMLWriter::renderElement(doc.first_node(),depth * 2);
        }
        /// <summary>
        /// 写出一个顶点属性:只写描述,或带格式编码的顶点数据文本
        /// </summary>
        /// <param name="writer">XML 写入器</param>
        /// <param name="attr">属性标识</param>
        /// <param name="data">数据指针,为空时只写属性描述</param>
        /// <param name="length">数据字节数</param>
        static  void    writeAttribute(FEXMLWriter& writer,const FEAttribute& attr,const uint8* data,uint64 length)
        {
            writer.beginElement("attribute");
            writer.setAttribute("slot",  FEInputSlotHelper::enumOfName(attr.slot()));
            writer.setAttribute("format",FEFormatHelper::enumName(attr.format()));
            if (data == nullptr || length == 0)
            {
                writer.endElement();
                return;
            }
            const   FESceneXml::BufferLayout    layout  =   FESceneXml::bufferLayout(attr.format());
            const   uint64  count   =   layout._stride ? length / layout._stride : length;
            writer.setAttribute("encoding",FESceneXml::encName(layout._enc));
            writer.setAttribute("count",   std::to_string(uint32(count)));
            writer.setAttribute("bytes",   std::to_string(length));

            std::string     text;
            if (FESceneXml::writeBufferText(text,attr.format(),data,length) && !text.empty())
                writer.addText(text);
            writer.endElement();
        }
        /// <summary>
        /// 写出一个图元
        /// </summary>
        /// <param name="writer">XML 写入器</param>
        /// <param name="pri">图元</param>
        static  void    writePrimitive(FEXMLWriter& writer,FEPrimitive* pri)
        {
            if (pri == nullptr)
                return;
            writer.beginElement("primitive");
            writer.setAttribute("clsid",        pri->classId().toString().c_str());
            writer.setAttribute("class",        pri->className());
            writer.setAttribute("topology",     nameOfEnum(pri->primitive()));
            writer.setAttribute("draw",         std::to_string(uint32(pri->type())));
            writer.setAttribute("vertexOffset", std::to_string(pri->vertexOffset()));

            if (auto* array = dynamic_cast<FEDrawArray*>(pri))
            {
                writer.setAttribute("start",std::to_string(array->start()));
                writer.setAttribute("count",std::to_string(array->count()));
            }
            else if (auto* elems = dynamic_cast<FEDrawElementUint8*>(pri))
            {
                writeIndices(writer,elems->index(),elems->indexOffset());
            }
            else if (auto* elems = dynamic_cast<FEDrawElementUint16*>(pri))
            {
                writeIndices(writer,elems->index(),elems->indexOffset());
            }
            else if (auto* elems = dynamic_cast<FEDrawElementUint32*>(pri))
            {
                writeIndices(writer,elems->index(),elems->indexOffset());
            }
            writer.endElement();
        }
        /// <summary>
        /// 写出索引数组:属性记偏移与数量,索引文本放在子元素 &lt;index&gt; 里
        /// </summary>
        /// <typeparam name="T">索引容器类型</typeparam>
        /// <param name="writer">XML 写入器</param>
        /// <param name="indices">索引数组</param>
        /// <param name="indexOffset">索引偏移</param>
        template<class T>
        static  void    writeIndices(FEXMLWriter& writer,const T& indices,uint indexOffset)
        {
            writer.setAttribute("indexOffset",std::to_string(indexOffset));
            writer.setAttribute("count",      std::to_string(uint32(indices.size())));
            if (indices.empty())
                return;

            std::string     text;
            text.reserve(indices.size() * 4);
            for (size_t i = 0; i < indices.size(); ++i)
            {
                if (i)
                    text += ' ';
                text += std::to_string(uint32(indices[i]));
            }
            writer.beginElement("index");
            writer.addText(text);
            writer.endElement();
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
            /// 1. 用 serializeObject(attribute 模式) 写节点元属性 + ref 子元素 (不含 children)
            rapidxml::xml_document<> doc;
            FEContext&  ctx = FEContext::instance();
            FEXMLWriter writer(ctx,doc,true);       ///< asAttr=true:标量 attribute,ref 子元素
            auto*       elem = writer.serializeObject(node,0,{},
                                                     "node",     ///< elementName:手写用小写
                                                     false,      ///< includeClass:writeHeader 已处理
                                                     false);     ///< includeName:serializeTraits 已写

            if (elem == nullptr)
            {
                /// 降级:原手写路径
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
                return;
            }

            /// 2. 对象头(clsid/id/flags)由 FEObject::serialize 按 Tag 统一输出, 这里只渲染
            std::string nodeXml = FEXMLWriter::renderElement(elem,depth * 2);

            /// 3. 追加 <children> 递归子节点 (children 在 serializeTraits 里没有,手动处理)
            if (!node->children().empty())
            {
                std::string childrenXml;
                FESceneXml::indent(childrenXml,depth + 1);
                childrenXml += "<children>\n";
                for (auto& child : node->children())
                {
                    if (child == nullptr) continue;
                    writeNode(childrenXml,child.get(),depth + 2);
                }
                FESceneXml::indent(childrenXml,depth + 1);
                childrenXml += "</children>\n";

                auto closePos = nodeXml.rfind("</node>\n");
                if (closePos != std::string::npos)
                {
                    /// 有 ref 子元素:节点已展开,直接插到闭合标签前
                    nodeXml.insert(closePos,childrenXml);
                }
                else
                {
                    /// 无 ref 子元素:renderElement 输出自闭合 "<node .../>\n",展开后插入
                    auto selfPos = nodeXml.rfind("/>\n");
                    if (selfPos != std::string::npos)
                    {
                        std::string open = nodeXml.substr(0,selfPos);
                        open += ">\n";
                        open += childrenXml;
                        FESceneXml::indent(open,depth);
                        open += "</node>\n";
                        nodeXml = open;
                    }
                }
            }

            out += nodeXml;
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
        /// <summary>
        /// 纹理资源落盘通道;为 nullptr 时不落地像素,仅写 ref id 引用(向后兼容)
        /// </summary>
        FEXmlResourceSink*              _resource   =   nullptr;
    };
}
