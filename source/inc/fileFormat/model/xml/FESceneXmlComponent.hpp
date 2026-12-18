#pragma     once

#include    <algorithm>
#include    <string>
#include    <utility>
#include    <vector>

#include    "../../../FEObjectHelper.hpp"
#include    "../../../FEProperty.hpp"
#include    "../../../FEComponent.hpp"
#include    "../../../FEMath.hpp"
#include    "../../../FEXML.hpp"
#include    "../../../stream/FEXMLWriter.hpp"
#include    "../../../animation/FEAnimation.hpp"
#include    "../../../animation/FEAnimClip.hpp"
#include    "../../../animation/FEKeyFrameTrack.hpp"
#include    "../../../component/FESkyComponent.hpp"

namespace   FE
{
    /// <summary>
    /// 组件明文 XML 读写:面向组件(FEComponent 子类)及其依赖的完整序列化/反序列化。
    /// 支持 FEComponent 基类、FEAnimation(含 AnimClip + KeyFrameTrack + 关键帧)、
    /// FEProperty、FESkyComponent 等已知类型的完整属性导出,其余组件写出基类字段。
    /// 依赖被引用对象(AnimClip / KeyFrameTrack)以 ref id 引用,实际对象由场景层统一管理。
    /// </summary>
    class   FESceneXmlComponent
    {
    public:
        // ==================== 组件导出 ====================

        /// <summary>
        /// 写出一个组件的完整 XML 片段:分发到各已知组件类型的专用 writer。
        /// 组件依赖的可独立对象(AnimClip / KeyFrameTrack)作为扁平对象先被收集写出,
        /// 组件自身只保留对它们的 id 引用。
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="com">待导出的组件</param>
        /// <param name="depth">缩进层级</param>
        /// <param name="writeHeader">写出 clsid/class/id 的头信息</param>
        /// <param name="writeBase">写出组件基类字段(flags/enabled/priority/order)</param>
        /// <param name="writeTail">写出元素闭合(内部已含子节点时传 false)</param>
        static  void    writeComponent(std::string& out,
                                       FEComponent* com,
                                       int depth,
                                       bool writeHeader = true,
                                       bool writeBase = true,
                                       bool writeTail = true)
        {
            if (com == nullptr)
                return;

            std::string     tag     =   componentTag(com);
            FESceneXml::indent(out,depth);
            out +=  '<';
            out +=  tag;
            if (writeHeader)
            {
                FESceneXml::attr(out,"clsid",com->classId().toString());
                FESceneXml::attr(out,"class",com->className());
                FESceneXml::attr(out,"id",com->objectId().toString());
            }

            /// 写出基类字段(flags + enabled + priority)
            if (writeBase)
                writeBaseAttrs(out,com);

            const   bool    hasBody =   writeComponentBody(out,com,depth);
            if (writeTail)
            {
                if (hasBody)
                {
                    FESceneXml::indent(out,depth);
                    out +=  "</";
                    out +=  tag;
                    out +=  ">\n";
                }
                else
                {
                    out +=  "/>\n";
                }
            }
        }

        /// <summary>
        /// 收集一个组件依赖的扁平对象(写入 objects 段):
        /// FEAnimation 会把 AnimClip 及其 KeyFrameTrack 一并收集。
        /// </summary>
        /// <param name="com">组件</param>
        /// <param name="flat">扁平对象收集容器(指针,去重由调用方保证)</param>
        static  void    collectFlat(FEComponent* com,std::vector<FEObject*>& flat)
        {
            if (com == nullptr)
                return;
            if (auto* anim = dynamic_cast<FEAnimation*>(com))
            {
                auto    clip    =   anim->clip();
                if (clip != nullptr)
                {
                    flat.push_back(const_cast<FEAnimClip*>(clip.get()));
                    for (auto& track : clip->tracks())
                    {
                        if (track != nullptr)
                            flat.push_back(const_cast<FEKeyFrameTrack*>(track.get()));
                    }
                }
            }
        }

        // ==================== 组件导入 ====================

        /// <summary>
        /// 创建一个组件对象(按 clsid 动态分发),并设置 objectId。
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="node">XML 元素</param>
        /// <returns>创建出的组件,失败返回空</returns>
        static  Component   createComponent(FEContext& ctx,XMLNode* node)
        {
            const   char*   clsIdText   =   FESceneXml::attrOf(node,"clsid");
            if (clsIdText == nullptr)
            {
                ctx.log().error("xml: component element without clsid, skipped");
                return  nullptr;
            }
            bool    ok      =   false;
            FEUuid  clsId   =   FEUuid::from(clsIdText,&ok);
            if (!ok)
            {
                ctx.log().error("xml: invalid component clsid %s, skipped",clsIdText);
                return  nullptr;
            }
            Object  obj =   FEObjectHelper::createObject(ctx,clsId);
            if (obj == nullptr)
            {
                ctx.log().error("xml: cannot create component of class %s",clsIdText);
                return  nullptr;
            }
            auto    comRaw  =   obj->cast<FEComponent>();
            if (comRaw == nullptr)
            {
                ctx.log().error("xml: object %s is not a component, skipped",clsIdText);
                return  nullptr;
            }
            Component   com     =   comRaw;
            FEUuid  id  =   FESceneXml::attrUuid(node,"id");
            if (id == FEUuid::zero())
                id  =   FEUuid::create();
            com->setObjectId(id);
            return  com;
        }

        /// <summary>
        /// 回填一个组件的全部属性:基类字段 + 已知组件的专用字段。
        /// 依赖引用(clip / track / 属性值中的对象 id)按对象登记表解析。
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="node">XML 元素</param>
        /// <param name="com">目标组件</param>
        /// <param name="objects">跨文件对象登记表</param>
        /// <returns>true 表示成功回填</returns>
        static  bool    fillComponent(FEContext& ctx,XMLNode* node,FEComponent* com,
                                      FESceneXml::ObjectMap& objects)
        {
            if (node == nullptr || com == nullptr)
                return  false;

            fillBaseAttrs(node,com);

            if (auto* anim = dynamic_cast<FEAnimation*>(com))
                return  fillAnimation(ctx,node,anim,objects);
            if (auto* prop = dynamic_cast<FEProperty*>(com))
                return  fillProperty(node,prop);
            if (auto* sky = dynamic_cast<FESkyComponent*>(com))
                return  fillSky(node,sky);

            /// 其它组件无专用字段,基类属性已回填即算成功
            UNUSED(ctx);
            UNUSED(objects);
            return  true;
        }

        // ==================== AnimClip / KeyFrameTrack 独立读写 ====================
        // 这两个对象也是 FEObject(非 FEComponent),可独立于组件被场景层管理

        /// <summary>
        /// 写出一个 AnimClip 的完整 XML(轨道 + 关键帧)。
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="clip">动画剪辑</param>
        /// <param name="depth">缩进层级</param>
        static  void    writeAnimClip(std::string& out,FEAnimClip* clip,int depth)
        {
            if (clip == nullptr)
                return;
            FESceneXml::indent(out,depth);
            out +=  "<animClip";
            FESceneXml::attr(out,"clsid",clip->classId().toString());
            FESceneXml::attr(out,"class",clip->className());
            FESceneXml::attr(out,"id",clip->objectId().toString());
            out +=  ">\n";

            for (auto& track : clip->tracks())
            {
                if (track == nullptr)
                    continue;
                writeKeyFrameTrack(out,track.get(),depth + 1);
            }
            FESceneXml::indent(out,depth);
            out +=  "</animClip>\n";
        }

        /// <summary>
        /// 写出一个 KeyFrameTrack 的完整 XML(时间 + 值数组 + 插值元信息)。
        /// </summary>
        /// <param name="out">输出文本</param>
        /// <param name="track">关键帧轨道</param>
        /// <param name="depth">缩进层级</param>
        static  void    writeKeyFrameTrack(std::string& out,const FEKeyFrameTrack* track,int depth)
        {
            if (track == nullptr)
                return;

            /// 1. 用 serializeObject(attribute 模式) 写元属性 (prop/tension/interp/valueKind/times ref)
            rapidxml::xml_document<> doc;
            FEContext&  ctx = FEContext::instance();
            FEXMLWriter writer(ctx,doc,true);      ///< asAttr=true:扁平 attribute
            auto*       elem = writer.serializeObject(
                                 const_cast<FEKeyFrameTrack*>(track),
                                 0,{},
                                 "track",    ///< elementName:手写用小写
                                 true,       ///< includeClass
                                 true);      ///< includeName

            if (elem == nullptr)
            {
                /// 降级:原手写路径
                FESceneXml::indent(out,depth);
                out +=  "<track";
                FESceneXml::attr(out,"clsid",track->classId().toString());
                FESceneXml::attr(out,"class",track->className());
                FESceneXml::attr(out,"id",track->objectId().toString());
                FESceneXml::attr(out,"name",track->name());
                FESceneXml::attrValue(out,"prop",int(track->propertyIndex()));
                FESceneXml::attrValue(out,"interp",int(track->_type));
                FESceneXml::attrValue(out,"tension",track->_tension);
                out +=  "/>\n";
                return;
            }

            /// 2. 手动追加 <key> 子元素 (times/values 明文展开,serializeTraits 里是二进制)
            auto    times   =   track->times();
            auto&   values  =   track->values();
            size_t  count   =   (times != nullptr)
                                ? (std::min)(times->values().size(),valueCount(values))
                                : 0;
            for (size_t i = 0; i < count; ++i)
            {
                std::string elemText;
                if (!elemTextFromValueObject(values,i,elemText))
                    continue;
                auto*   keyNode =   doc.allocate_node(rapidxml::node_element,
                                                       doc.allocate_string("key"));
                keyNode->append_attribute(doc.allocate_attribute("t",
                    doc.allocate_string(std::to_string(times->values()[i]).c_str())));
                auto*   dataNode =   doc.allocate_node(rapidxml::node_data);
                auto*   allocStr =   doc.allocate_string(elemText.c_str());
                dataNode->value(allocStr,elemText.size());
                keyNode->append_node(dataNode);
                elem->append_node(keyNode);
            }

            out += FEXMLWriter::renderElement(elem,depth * 2);
        }

        /// <summary>
        /// 回填一个 AnimClip(只负责其内部轨道,轨道由 fillObject 外部分发)。
        /// 优先从全局 objects 登记表按 id 查找轨道;未登记时内嵌创建并回填。
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="node">XML 元素</param>
        /// <param name="clip">目标 AnimClip</param>
        /// <param name="objects">对象登记表(轨道按 clsid/id 创建后登记)</param>
        static  void    fillAnimClip(FEContext& ctx,XMLNode* node,FEAnimClip* clip,
                                     FESceneXml::ObjectMap& objects)
        {
            if (node == nullptr || clip == nullptr)
                return;
            for (XMLNode* c = node->first_node("track"); c != nullptr; c = c->next_sibling("track"))
            {
                if (c->type() != rapidxml::node_element)
                    continue;

                /// 先按 id 查全局登记表(clip 扁平写出的 track 已在 objects 段创建并回填)
                KeyFrameTrack   kt  =   resolve<FEKeyFrameTrack>(
                                        objects,FESceneXml::attrUuid(c,"id"));
                if (kt == nullptr)
                {
                    /// clip 直接内嵌 track 的场景:此处 fallback 创建并回填,
                    /// 使 AnimClip 可以作为独立 XML 被导入而不依赖全局 objects
                    kt  =   createKeyFrameTrack(ctx,c);
                    if (kt != nullptr && !(kt->objectId() == FEUuid::zero()))
                        objects[kt->objectId()]   =   kt;
                }
                if (kt != nullptr)
                    clip->addTrack(kt);
            }
        }

        /// <summary>
        /// 创建并回填一个 KeyFrameTrack(不依赖全局登记表)。
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="node">XML 元素</param>
        /// <returns>新建的轨道,失败返回空</returns>
        static  KeyFrameTrack   createKeyFrameTrack(FEContext& ctx,XMLNode* node)
        {
            int     propIdx =   int(FESceneXml::attrInt(node,"prop",-1));
            auto    track   =   new FEKeyFrameTrack(ctx,propIdx);
            if (auto idOk = FESceneXml::attrUuid(node,"id"); !(idOk == FEUuid::zero()))
                track->setObjectId(idOk);
            track->setName(FESceneXml::attrOf(node,"name"));
            track->_type        =   FEKeyFrameTrack::InterpolateType(uint(FESceneXml::attrUint(node,"interp",uint(FEKeyFrameTrack::IT_Linear))));
            track->_tension     =   real(FESceneXml::attrFloat(node,"tension",FE::MD_EASE));

            RealsObject times   =   new FERealsObject(ctx);
            ValueObject values  =   {};
            bool        first   =   true;

            for (XMLNode* key = node->first_node("key"); key != nullptr; key = key->next_sibling("key"))
            {
                if (key->type() != rapidxml::node_element)
                    continue;
                real    t   =   real(FESceneXml::attrFloat(key,"t",0.0));
                times->values().push_back(t);

                std::string text    =   FESceneXml::nodeText(key);
                if (first)
                {
                    first =   false;
                    values =   buildValueObjectFromText(ctx,text);
                }
                else
                {
                    appendValueObjectFromText(values,text);
                }
            }

            if (!first)
            {
                track->setTimeObject(times);
                track->setValueObject(values);
            }
            return  KeyFrameTrack(track);
        }

        /// <summary>
        /// 回填一个已存在的 FEKeyFrameTrack(由 createObject 创建),
        /// 填充 propIndex / interp / tension + times + values。
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="node">XML track 元素</param>
        /// <param name="track">待回填的轨道</param>
        static  void    fillKeyFrameTrack(FEContext& ctx,XMLNode* node,FEKeyFrameTrack* track)
        {
            if (node == nullptr || track == nullptr)
                return;
            if (const char* name = FESceneXml::attrOf(node,"name"))
                track->setName(name);
            track->setPropertyIndex(int(FESceneXml::attrInt(node,"prop",track->propertyIndex())));
            track->_type        =   FEKeyFrameTrack::InterpolateType(uint(FESceneXml::attrUint(node,"interp",uint(FEKeyFrameTrack::IT_Linear))));
            track->_tension     =   real(FESceneXml::attrFloat(node,"tension",real(FE::MD_EASE)));

            RealsObject times   =   new FERealsObject(ctx);
            ValueObject values  =   {};
            bool        first   =   true;
            int         keyCount =   0;

            for (XMLNode* key = node->first_node("key"); key != nullptr; key = key->next_sibling("key"))
            {
                if (key->type() != rapidxml::node_element)
                    continue;
                keyCount++;
                real    t   =   real(FESceneXml::attrFloat(key,"t",0.0));
                times->values().push_back(t);

                std::string text    =   FESceneXml::nodeText(key);
                if (first)
                {
                    first =   false;
                    values =   buildValueObjectFromText(ctx,text);
                }
                else
                {
                    appendValueObjectFromText(values,text);
                }
            }

            if (!first)
            {
                track->setTimeObject(times);
                track->setValueObject(values);
            }
        }

        // ==================== 内部工具 ====================

        /// <summary>
        /// 从全局对象登记表按 id 查找并做静态类型转换(仿 FESceneXmlReader::resolve)。
        /// </summary>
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
        /// 决定组件的 XML 元素标签名(便于不同组件使用可读标签)
        /// </summary>
        static  const   char*   componentTag(FEComponent* com)
        {
            if (dynamic_cast<FEAnimation*>(com) != nullptr)     return  "animation";
            if (dynamic_cast<FEProperty*>(com)  != nullptr)     return  "property";
            if (dynamic_cast<FESkyComponent*>(com) != nullptr)   return  "sky";
            return  "component";
        }

        /// <summary>
        /// 写出组件基类的共用属性(flags / enabled / priority / order)
        /// </summary>
        static  void    writeBaseAttrs(std::string& out,FEComponent* com)
        {
            FESceneXml::attrValue(out,"flags",uint32(com->flags().data()));
            FESceneXml::attrValue(out,"enabled",com->isEnable());
            FESceneXml::attrValue(out,"priority",int32(com->priority().priority()));
            FESceneXml::attrValue(out,"order",int32(com->priority().order()));
        }

        /// <summary>
        /// 回填组件基类属性(flags / enabled / priority / order)
        /// </summary>
        static  void    fillBaseAttrs(XMLNode* node,FEComponent* com)
        {
            if (const char* flags = FESceneXml::attrOf(node,"flags"))
            {
                using   Flags   =   std::remove_reference_t<decltype(com->flags())>;
                com->flags()    =   Flags(uint32(FESceneXml::attrUint(node,"flags",com->flags().data())));
                UNUSED(flags);
            }
            com->setEnable(FESceneXml::attrBool(node,"enabled",com->isEnable()));
            auto    p   =   com->priority();
            p.setPriority(EPriority(int(FESceneXml::attrInt(node,"priority",p.priority()))));
            p.setOrder(int16(FESceneXml::attrInt(node,"order",p.order())));
            com->priority() =   p;
        }

        /// <summary>
        /// 写出组件的主体(各已知组件类型分发)
        /// </summary>
        /// <returns>true 表示写出了子节点(调用方需要写闭合标签)</returns>
        static  bool    writeComponentBody(std::string& out,FEComponent* com,int depth)
        {
            if (auto* anim = dynamic_cast<FEAnimation*>(com))
                return  writeAnimationBody(out,anim,depth);
            if (auto* prop = dynamic_cast<FEProperty*>(com))
                return  writePropertyBody(out,prop,depth);
            if (auto* sky = dynamic_cast<FESkyComponent*>(com))
                return  writeSkyBody(out,sky,depth);
            return  false;
        }

        // ==================== FEAnimation ====================

        /// <summary>
        /// 写出 FEAnimation 主体(name + offset + clip ref)。
        /// AnimClip 与 KeyFrameTrack 作为独立扁平对象在 objects 段写,这里只保留引用。
        /// </summary>
        static  bool    writeAnimationBody(std::string& out,FEAnimation* anim,int depth)
        {
            FESceneXml::attr(out,"name",anim->name());
            FESceneXml::attrValue(out,"offset",anim->offset());

            auto    clip    =   anim->clip();
            if (clip == nullptr)
                return  false;

            out +=  ">\n";
            FESceneXml::indent(out,depth + 1);
            out +=  "<clip";
            FESceneXml::attr(out,"ref",clip->objectId().toString());
            out +=  "/>\n";
            return  true;
        }

        /// <summary>
        /// 回填 FEAnimation 主体(按 id 关联 AnimClip)。
        /// </summary>
        static  bool    fillAnimation(FEContext& ctx,XMLNode* node,FEAnimation* anim,
                                      FESceneXml::ObjectMap& objects)
        {
            if (const char* name = FESceneXml::attrOf(node,"name"))
                anim->setName(name);
            if (const char* offset = FESceneXml::attrOf(node,"offset"))
            {
                real    v   =   0.0;
                if (FESceneXml::value(offset,v))
                    anim->setOffset(v);
            }

            /// 先尝试 clip attribute (serializeObject 输出的 attribute 格式)
            if (const char* clipAttr = FESceneXml::attrOf(node,"clip"))
            {
                auto    clipObj =   resolve<FEAnimClip>(objects,FEUuid::from(clipAttr));
                if (clipObj != nullptr)
                {
                    anim->setClip(clipObj);
                    return  true;
                }
            }
            /// 再尝试 <clip ref="..."/> 子元素 (原手写格式)
            XMLNode*    clipRef =   FESceneXml::child(node,"clip");
            if (clipRef != nullptr)
            {
                /// 先查登记表中是否已有该 clip(已在 objects 段创建并回填)
                AnimClip    clipObj =   resolve<FEAnimClip>(objects,
                                        FESceneXml::attrUuid(clipRef,"ref"));
                if (clipObj != nullptr)
                {
                    anim->setClip(clipObj);
                    return  true;
                }
                /// clip 直接内嵌 track 的 fallback:自行创建 clip + track
                auto    clip    =   new FEAnimClip(ctx);
                if (auto idOk = FESceneXml::attrUuid(clipRef,"ref"); !(idOk == FEUuid::zero()))
                    clip->setObjectId(idOk);
                fillAnimClip(ctx,clipRef,clip,objects);
                anim->setClip(AnimClip(clip));
                objects[clip->objectId()]   =   clip;
            }
            return  true;
        }

        // ==================== FEProperty ====================

        /// <summary>
        /// 写出 FEProperty 主体(code + 键值表)。
        /// </summary>
        static  bool    writePropertyBody(std::string& out,FEProperty* prop,int depth)
        {
            FESceneXml::attr(out,"code",prop->code());
            const auto& kv  =   prop->values().data();
            if (kv.empty())
                return  false;
            out +=  ">\n";
            for (auto& var : kv)
            {
                FESceneXml::indent(out,depth + 1);
                out +=  "<entry";
                FESceneXml::attr(out,"name",var.first);
                out +=  ">\n";
                FESceneXml::indent(out,depth + 2);
                out +=  "<value";
                writePropertyValue(out,var.second.value());
                out +=  "/>\n";
                FESceneXml::indent(out,depth + 1);
                out +=  "</entry>\n";
            }
            return  true;
        }

        /// <summary>
        /// 写出单个 FEProperty::Value 的文本表示:
        /// variant 索引标记类型,值按类型各自文本化。
        /// </summary>
        static  void    writePropertyValue(std::string& out,const FEProperty::Value& v)
        {
            switch (v.index())
            {
            case 0: /// monostate
                FESceneXml::attr(out,"type","none");
                return;
            case 1: /// int64
                FESceneXml::attr(out,"type","int64");
                {
                    std::string s;
                    FESceneXml::number(s,std::get<int64>(v));
                    FESceneXml::attr(out,"v",s);
                }
                return;
            case 2: /// real
                FESceneXml::attr(out,"type","real");
                {
                    std::string s;
                    FESceneXml::number(s,std::get<real>(v));
                    FESceneXml::attr(out,"v",s);
                }
                return;
            case 3: /// String
                FESceneXml::attr(out,"type","string");
                FESceneXml::attr(out,"v",std::get<String>(v));
                return;
            case 4: /// Strings
                FESceneXml::attr(out,"type","strings");
                {
                    std::string s;
                    bool first = true;
                    for (auto& str : std::get<Strings>(v))
                    {
                        if (!first) s += ';';
                        s += str;
                        first = false;
                    }
                    FESceneXml::attr(out,"v",s);
                }
                return;
            case 5: /// uint8s
                FESceneXml::attr(out,"type","uint8s");
                {
                    std::string s;
                    bool first = true;
                    for (auto u : std::get<uint8s>(v))
                    {
                        if (!first) s += ' ';
                        FESceneXml::number(s,uint32(u));
                        first = false;
                    }
                    FESceneXml::attr(out,"v",s);
                }
                return;
            case 6: /// reals
                FESceneXml::attr(out,"type","reals");
                {
                    std::string s;
                    bool first = true;
                    for (auto r : std::get<reals>(v))
                    {
                        if (!first) s += ' ';
                        FESceneXml::number(s,r);
                        first = false;
                    }
                    FESceneXml::attr(out,"v",s);
                }
                return;
            case 7: /// Rgba8
                FESceneXml::attr(out,"type","rgba8");
                FESceneXml::attrValue(out,"v",std::get<Rgba8>(v));
                return;
            case 8: /// FEUuid
                FESceneXml::attr(out,"type","uuid");
                FESceneXml::attr(out,"v",std::get<FEUuid>(v).toString());
                return;
            }
            FESceneXml::attr(out,"type","unknown");
        }

        /// <summary>
        /// 回填 FEProperty 主体(键值表)。
        /// </summary>
        static  bool    fillProperty(XMLNode* node,FEProperty* prop)
        {
            if (const char* code = FESceneXml::attrOf(node,"code"))
                prop->setCode(code);

            for (XMLNode* e = node->first_node("entry"); e != nullptr; e = e->next_sibling("entry"))
            {
                if (e->type() != rapidxml::node_element)
                    continue;
                const char* name = FESceneXml::attrOf(e,"name");
                if (name == nullptr)
                    continue;
                XMLNode*    vNode = FESceneXml::child(e,"value");
                if (vNode == nullptr)
                    continue;
                auto    val =   readPropertyValue(vNode);
                prop->setValue(name,val);
            }
            return  true;
        }

        /// <summary>
        /// 从 XML 解析一个 FEProperty::Value。
        /// </summary>
        static  FEProperty::Value   readPropertyValue(XMLNode* vNode)
        {
            const   char*   type    =   FESceneXml::attrOf(vNode,"type","none");
            const   char*   text    =   FESceneXml::attrOf(vNode,"v");
            if (text == nullptr)
                return  FEProperty::Value();
            if (strcmp(type,"int64") == 0)
            {
                int64   v   =   0;
                FESceneXml::value(text,v);
                return  v;
            }
            if (strcmp(type,"real") == 0)
            {
                real    v   =   0.0;
                FESceneXml::value(text,v);
                return  v;
            }
            if (strcmp(type,"string") == 0)
                return  String(text);
            if (strcmp(type,"strings") == 0)
            {
                Strings list;
                std::string s = text;
                size_t b = 0;
                while (b <= s.size())
                {
                    size_t e = s.find(';',b);
                    if (e == std::string::npos) e = s.size();
                    list.push_back(s.substr(b,e - b));
                    if (e == s.size()) break;
                    b = e + 1;
                }
                return  list;
            }
            if (strcmp(type,"uint8s") == 0)
            {
                uint8s  list;
                auto*   pos = text;
                uint64  v   =   0;
                while (FESceneXml::readUint64(pos,v))
                    list.push_back(uint8(v));
                return  list;
            }
            if (strcmp(type,"reals") == 0)
            {
                reals   list;
                auto*   pos = text;
                real    v   =   0.0;
                while (FESceneXml::value(pos,v))
                    list.push_back(v);
                return  list;
            }
            if (strcmp(type,"rgba8") == 0)
            {
                Rgba8   c;
                if (FESceneXml::value(text,c))
                    return  c;
            }
            if (strcmp(type,"uuid") == 0)
            {
                bool    ok  =   false;
                FEUuid  id  =   FEUuid::from(text,&ok);
                if (ok) return  id;
            }
            return  FEProperty::Value();
        }

        // ==================== FESkyComponent ====================

        /// <summary>
        /// 写出 FESkyComponent 主体(所有天空参数)。
        /// GPU / 光照指针(UBO / _sunLight)不序列化,按设备重新绑定。
        /// </summary>
        static  bool    writeSkyBody(std::string& out,FESkyComponent* sky,int depth)
        {
            const auto& s   =   sky->sky();
            FESceneXml::indent(out,depth + 1);
            out +=  "<params";
            FESceneXml::attrValue(out,"sunDirection",   float3(s._sunDirection.x,s._sunDirection.y,s._sunDirection.z));
            FESceneXml::attrValue(out,"luminance",      s._sunDirection.w);
            FESceneXml::attrValue(out,"atmosphere",     float4(s._params));
            FESceneXml::attrValue(out,"up",             float3(s._up.x,s._up.y,s._up.z));
            FESceneXml::attrValue(out,"cloud",          float3(s._cloud));
            FESceneXml::attrValue(out,"anim",           float4(s._anim));
            FESceneXml::attrValue(out,"env",            float4(s._env));
            out +=  "/>\n";

            FESceneXml::indent(out,depth + 1);
            out +=  "<controls";
            FESceneXml::attrValue(out,"autoSun",        sky->isAutoSun());
            FESceneXml::attrValue(out,"elevation",      sky->elevation());
            FESceneXml::attrValue(out,"azimuth",        sky->azimuth());
            FESceneXml::attrValue(out,"elevSpeed",      sky->elevationSpeed());
            FESceneXml::attrValue(out,"syncSunLight",   sky->isSunAsLight());
            FESceneXml::attrValue(out,"sunLightIntensity",sky->sunLightIntensity());
            FESceneXml::attrValue(out,"sunLightColor",  sky->sunLightColor());
            FESceneXml::attrValue(out,"darkWhenSunHidden",sky->darkWhenSunHidden());
            FESceneXml::attrValue(out,"panelVisible",   sky->panelVisible());
            FESceneXml::attrValue(out,"skyVisible",     sky->skyVisible());
            out +=  "/>\n";
            return  true;
        }

        /// <summary>
        /// 回填 FESkyComponent 主体:参数直接设置,内部会写 UBO。
        /// </summary>
        static  bool    fillSky(XMLNode* node,FESkyComponent* sky)
        {
            UNUSED(node);
            auto*   params =   FESceneXml::child(node,"params");
            if (params != nullptr)
            {
                const char* dir     =   FESceneXml::attrOf(params,"sunDirection");
                if (dir != nullptr)
                {
                    float3  v(0);
                    if (FESceneXml::value(dir,v))
                        sky->setSunDirection(v);
                }
                const char* lum     =   FESceneXml::attrOf(params,"luminance");
                if (lum != nullptr)
                {
                    double  v   =   0.0;
                    if (FESceneXml::value(lum,v))
                        sky->setLuminance(float(v));
                }
                const char* atm     =   FESceneXml::attrOf(params,"atmosphere");
                if (atm != nullptr)
                {
                    float4  v(0);
                    if (FESceneXml::value(atm,v))
                    {
                        sky->setTurbidity(v.x);
                        sky->setRayleigh(v.y);
                        sky->setMieCoefficient(v.z);
                        sky->setMieDirectionalG(v.w);
                    }
                }
                const char* up      =   FESceneXml::attrOf(params,"up");
                if (up != nullptr)
                {
                    float3  v(0,0,1);
                    if (FESceneXml::value(up,v))
                        sky->setUp(v);
                }
                const char* cloud   =   FESceneXml::attrOf(params,"cloud");
                if (cloud != nullptr)
                {
                    float3  v(0);
                    if (FESceneXml::value(cloud,v))
                    {
                        sky->setCloudCoverage(v.x);
                        sky->setCloudDensity(v.y);
                        sky->setCloudElevation(v.z);
                    }
                }
            }

            auto*   ctrl =   FESceneXml::child(node,"controls");
            if (ctrl != nullptr)
            {
                const bool  hasAutoSun      =   FESceneXml::attrOf(ctrl,"autoSun") != nullptr;
                const float elev            =   float(FESceneXml::attrFloat(ctrl,"elevation",sky->elevation()));
                const float azim            =   float(FESceneXml::attrFloat(ctrl,"azimuth",sky->azimuth()));
                const float elevSpeed       =   float(FESceneXml::attrFloat(ctrl,"elevSpeed",sky->elevationSpeed()));

                if (hasAutoSun)
                {
                    sky->setAutoSun(FESceneXml::attrBool(ctrl,"autoSun",false),
                                    elev,elevSpeed);
                }
                else
                {
                    sky->setSunElevationAzimuth(elev,azim);
                    sky->setElevationSpeed(elevSpeed);
                }
                if (FESceneXml::attrOf(ctrl,"syncSunLight") != nullptr)
                    sky->setSunAsLight(FESceneXml::attrBool(ctrl,"syncSunLight",true));
                if (FESceneXml::attrOf(ctrl,"sunLightIntensity") != nullptr)
                    sky->setSunLightIntensity(float(FESceneXml::attrFloat(ctrl,"sunLightIntensity",1.0)));
                if (const char* c = FESceneXml::attrOf(ctrl,"sunLightColor"))
                {
                    float3  v(1);
                    if (FESceneXml::value(c,v))
                        sky->setSunLightColor(v);
                }
                if (FESceneXml::attrOf(ctrl,"darkWhenSunHidden") != nullptr)
                    sky->setDarkWhenSunHidden(FESceneXml::attrBool(ctrl,"darkWhenSunHidden",true));
                if (FESceneXml::attrOf(ctrl,"panelVisible") != nullptr)
                    sky->setPanelVisible(FESceneXml::attrBool(ctrl,"panelVisible",true));
                if (FESceneXml::attrOf(ctrl,"skyVisible") != nullptr)
                    sky->setSkyVisible(FESceneXml::attrBool(ctrl,"skyVisible",true));
            }
            return  true;
        }

        // ==================== ValueObject 文本编解码 ====================

        /// <summary>
        /// 统计一个 ValueObject 中值的数量(与 times 对齐)。
        /// </summary>
        static  size_t  valueCount(const ValueObject& v)
        {
            size_t  total   =   0;
            std::visit([&total](auto&& p)
            {
                using   P   =   std::decay_t<decltype(p)>;
                if constexpr (!std::is_same_v<P,std::monostate>)
                    total   +=  valueCountImpl(std::forward<decltype(p)>(p));
            }, v);
            return  total;
        }
        template<class P>
        static  size_t  valueCountImpl(P&& p)
        {
            if (p == nullptr)   return  0;
            return  p->values().size();
        }

        /// <summary>
        /// 把 ValueObject 第 idx 个元素序列化为紧凑的空格/逗号分隔文本。
        /// SharedPtr 对象需要先做 template arg 推导,避免 monostate 分支触发 operator-> 错误。
        /// </summary>
        static  bool    elemTextFromValueObject(const ValueObject& v,size_t idx,std::string& out)
        {
            bool    ok  =   false;
            std::visit([idx,&out,&ok](auto&& p)
            {
                using   P   =   std::decay_t<decltype(p)>;
                if constexpr (!std::is_same_v<P,std::monostate>)
                    elemTextFromValueObjectImpl(std::forward<decltype(p)>(p),idx,out,ok);
            }, v);
            return  ok;
        }

        /// <summary>
        /// 对具体值数组类型追加第 idx 个元素的文本化结果。
        /// 分离成独立模板避免 MSVC 在 visit lambda 内对所有 variant alternative 做语法求值。
        /// </summary>
        template<class P>
        static  void    elemTextFromValueObjectImpl(P&& p,size_t idx,std::string& out,bool& ok)
        {
            if (p == nullptr || idx >= p->values().size())
                return;
            const   auto&   elem    =   p->values()[idx];
            elemToText(elem,out);
            ok  =   true;
        }

        /// <summary>
        /// 把单个关键帧值序列化为 "x,y,z" 紧凑文本。
        /// 整数直接 to_string,浮点 %.17g,向量/四元数逐分量。
        /// </summary>
        template<class T>
        static  void    elemToText(const T& v,std::string& out)
        {
            if constexpr (std::is_integral_v<T>)
            {
                if constexpr (std::is_signed_v<T>)
                    out +=  std::to_string(static_cast<long long>(v));
                else
                    out +=  std::to_string(static_cast<unsigned long long>(v));
            }
            else if constexpr (std::is_floating_point_v<T>)
            {
                char    buf[64] =   {0};
                std::snprintf(buf,sizeof(buf),"%.17g",double(v));
                out +=  buf;
            }
            else
            {
                constexpr int   compN   =   int(sizeof(T) / sizeof(typename T::value_type));
                const typename T::value_type* p   =   &v.x;
                for (int i = 0; i < compN; ++i)
                {
                    if (i)  out +=  ',';
                    if constexpr (std::is_integral_v<typename T::value_type>)
                    {
                        if constexpr (std::is_signed_v<typename T::value_type>)
                            out +=  std::to_string(static_cast<long long>(p[i]));
                        else
                            out +=  std::to_string(static_cast<unsigned long long>(p[i]));
                    }
                    else
                    {
                        char    buf[64] =   {0};
                        std::snprintf(buf,sizeof(buf),"%.17g",double(p[i]));
                        out +=  buf;
                    }
                }
            }
        }

        /// <summary>
        /// 根据一段文本(首个关键帧)推断值类型并构建 ValueObject。
        /// 整数序列 → RealsObject 优先,浮点 → RealsObject, "x,y,z" 向量匹配 → 对应向量对象,
        /// "x,y,z,w" 匹配 → quatf / quatr 等;未知格式回退 RealsObject。
        /// 注意:只做启发式推断,需配合 type 属性或约定保持稳定。
        /// </summary>
        static  ValueObject buildValueObjectFromText(FEContext& ctx,const std::string& text)
        {
            /// 先按逗号拆分分量,再统计分量数量与类型
            std::vector<std::string>    parts   =   splitCsv(text);
            if (parts.empty())
                return  ValueObject{};

            auto    d0  =   [&parts](size_t i) -> double
            {
                if (i >= parts.size())  return  0.0;
                try { return std::stod(parts[i]); } catch (...) { return 0.0; }
            };

            /// 启发式:尝试匹配常见浮点数量 → 类型映射
            auto    vec3f = [&]()
            {
                auto*   o   =   new FEFloat3sObject(ctx);
                o->values().push_back(float3(float(d0(0)),float(d0(1)),float(d0(2))));
                return  ValueObject(FloatsObject());   // placeholder
            };
            UNUSED(vec3f);

            /// 简单策略:所有浮点 → RealsObject(单列);
            /// 多分量文本:按数量匹配 float3 / float4 / quat
            if (parts.size() == 1)
            {
                auto*   o   =   new FERealsObject(ctx);
                o->values().push_back(real(d0(0)));
                return  RealsObject(o);
            }
            if (parts.size() == 2)
            {
                auto*   o   =   new FEReal2sObject(ctx);
                o->values().push_back(real2(real(d0(0)),real(d0(1))));
                return  Real2sObject(o);
            }
            if (parts.size() == 3)
            {
                auto*   o   =   new FEReal3sObject(ctx);
                o->values().push_back(real3(real(d0(0)),real(d0(1)),real(d0(2))));
                return  Real3sObject(o);
            }
            if (parts.size() == 4)
            {
                auto*   o   =   new FEQuatrsObject(ctx);
                quatr   q;
                q.x = real(d0(0)); q.y = real(d0(1)); q.z = real(d0(2)); q.w = real(d0(3));
                o->values().push_back(q);
                return  QuatrsObject(o);
            }
            /// 无法判断,默认 real 向量(单分量)
            auto*   o   =   new FERealsObject(ctx);
            for (auto& p : parts)
                o->values().push_back(real(d0(&p - &parts[0])));
            return  RealsObject(o);
        }

        /// <summary>
        /// 向已有的 ValueObject 尾部追加一个关键帧值(文本解析)。
        /// </summary>
        static  void    appendValueObjectFromText(ValueObject& v,const std::string& text)
        {
            std::vector<std::string>    parts   =   splitCsv(text);
            auto    d0  =   [&parts](size_t i) -> double
            {
                if (i >= parts.size())  return  0.0;
                try { return std::stod(parts[i]); } catch (...) { return 0.0; }
            };
            std::visit([&](auto&& p)
            {
                using   P   =   std::decay_t<decltype(p)>;
                if constexpr (!std::is_same_v<P,std::monostate>)
                    appendValueObjectImpl(std::forward<decltype(p)>(p),d0);
            }, v);
        }

        /// <summary>
        /// 对具体值数组类型追加一个关键帧值(文本解析)。
        /// </summary>
        template<class P,class F>
        static  void    appendValueObjectImpl(P&& p,F& d0)
        {
            if (p == nullptr)
                return;
            appendImpl(*p,d0);
        }

        /// <summary>
        /// 按容器元素类型追加一个关键帧值(文本解析)。
        /// </summary>
        template<class C,class F>
        static  void    appendImpl(C& container,F& d0)
        {
            using   E   =   std::decay_t<decltype(container.values().front())>;
            appendElem<E>(container,d0);
        }
        template<class E,class C,class F>
        static  void    appendElem(C& container,F& d0)
        {
            container.values().push_back(makeElem<E>(d0));
        }
        template<class E,class F>
        static  E       makeElem(F& d0)
        {
            if constexpr (std::is_same_v<E,real>)      return  real(d0(0));
            if constexpr (std::is_same_v<E,real2>)     return  real2(real(d0(0)),real(d0(1)));
            if constexpr (std::is_same_v<E,real3>)     return  real3(real(d0(0)),real(d0(1)),real(d0(2)));
            if constexpr (std::is_same_v<E,real4>)     return  real4(real(d0(0)),real(d0(1)),real(d0(2)),real(d0(3)));
            if constexpr (std::is_same_v<E,quatr>)
            {   quatr q; q.x = real(d0(0)); q.y = real(d0(1)); q.z = real(d0(2)); q.w = real(d0(3)); return q; }
            if constexpr (std::is_same_v<E,float>)     return  float(d0(0));
            if constexpr (std::is_same_v<E,float2>)    return  float2(float(d0(0)),float(d0(1)));
            if constexpr (std::is_same_v<E,float3>)    return  float3(float(d0(0)),float(d0(1)),float(d0(2)));
            if constexpr (std::is_same_v<E,float4>)    return  float4(float(d0(0)),float(d0(1)),float(d0(2)),float(d0(3)));
            if constexpr (std::is_same_v<E,quatf>)
            {   quatf q; q.x = float(d0(0)); q.y = float(d0(1)); q.z = float(d0(2)); q.w = float(d0(3)); return q; }
            if constexpr (std::is_same_v<E,uint8>)     return  uint8(std::clamp(int(d0(0)),0,255));
            if constexpr (std::is_same_v<E,uint8x4>)   return  uint8x4(
                        uint8(std::clamp(int(d0(0)),0,255)),
                        uint8(std::clamp(int(d0(1)),0,255)),
                        uint8(std::clamp(int(d0(2)),0,255)),
                        uint8(std::clamp(int(d0(3)),0,255)));
            if constexpr (std::is_same_v<E,int>)        return  int(d0(0));
            if constexpr (std::is_same_v<E,int2>)       return  int2(int(d0(0)),int(d0(1)));
            if constexpr (std::is_same_v<E,int3>)       return  int3(int(d0(0)),int(d0(1)),int(d0(2)));
            if constexpr (std::is_same_v<E,int4>)       return  int4(int(d0(0)),int(d0(1)),int(d0(2)),int(d0(3)));
            if constexpr (std::is_same_v<E,uint>)       return  uint(d0(0));
            if constexpr (std::is_same_v<E,uint2>)      return  uint2(uint(d0(0)),uint(d0(1)));
            if constexpr (std::is_same_v<E,uint3>)      return  uint3(uint(d0(0)),uint(d0(1)),uint(d0(2)));
            if constexpr (std::is_same_v<E,uint4>)      return  uint4(uint(d0(0)),uint(d0(1)),uint(d0(2)),uint(d0(3)));
            return  E{};
        }

        /// <summary>
        /// 逗号分隔拆分工具(去除首尾空白)
        /// </summary>
        static  std::vector<std::string>    splitCsv(const std::string& text)
        {
            std::vector<std::string>    result;
            size_t  begin   =   0;
            while (begin <= text.size())
            {
                size_t  comma   =   text.find(',',begin);
                size_t  end     =   (comma == std::string::npos) ? text.size() : comma;
                size_t  b       =   begin;
                size_t  e       =   end;
                while (b < e && std::isspace((unsigned char)text[b])) ++b;
                while (e > b && std::isspace((unsigned char)text[e - 1])) --e;
                if (e > b)
                    result.push_back(text.substr(b,e - b));
                if (comma == std::string::npos)
                    break;
                begin   =   comma + 1;
            }
            return  result;
        }
    };
}
