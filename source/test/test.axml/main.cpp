/// test.axml
/// 节点属性 XML(.axml)读写往返与健壮性测试:
///   1. 校验格式注册(扩展名 .axml、资源类型 DT_Attribute、文件/内存双模式)
///   2. 构建三层节点树,每个节点挂接覆盖全部值类型的 FEProperty,导出为平铺 .axml
///   3. 校验产物为平铺明文(节点数与层级无关、层级由 parent 属性承载)
///   4. 文件与内存两条路径回读,校验 UUID、名称、父子层级、组件属性键/类型/值完全一致
///   5. 负向用例:非法 XML、缺失根、版本不符、缺失 id、重复 UUID、非法 UUID、
///      未知类型、父节点缺失、父子成环、跨文件父引用

#include    <cmath>
#include    <cstdio>
#include    <cstring>
#include    <filesystem>
#include    <fstream>
#include    <string>
#include    <unordered_map>
#include    <vector>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/FEFileFormatHelper.hpp"
#include    "../../inc/FEFileFormatRegistry.hpp"
#include    "../../inc/FEBuffer.hpp"
#include    "../../inc/FEColor.hpp"
#include    "../../inc/FEProperty.hpp"
#include    "../../inc/node/FENode.hpp"
#include    "../../inc/stream/FEWriterMemrory.hpp"
#include    "../../inc/fileFormat/attribute/axml/FEFormatAXMLReader.hpp"

using   namespace   FE;

namespace
{
    int     g_pass  =   0;
    int     g_fail  =   0;

    /// <summary>
    /// 断言并计数
    /// </summary>
    void    check(bool ok,const char* label)
    {
        if (ok)     {   ++  g_pass;     printf("[PASS] %s\n",label);    }
        else        {   ++  g_fail;     printf("[FAIL] %s\n",label);    }
        fflush(stdout);
    }
    /// <summary>
    /// 与注册表一致的 .axml 格式描述
    /// </summary>
    FEFileFormat    axmlFormat()
    {
        return  FEFileFormat(".axml","1.0.0.0","FE Node Attribute XML!");
    }
    bool    contains(const std::string& text,const char* key)
    {
        return  text.find(key) != std::string::npos;
    }
    size_t  countOf(const std::string& text,const char* key)
    {
        size_t  count   =   0;
        for (size_t pos = text.find(key); pos != std::string::npos; pos = text.find(key,pos + 1))
            ++  count;
        return  count;
    }
    std::string     readAll(const std::filesystem::path& path)
    {
        std::ifstream   stream(path,std::ios::binary);
        return  std::string(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());
    }
    Node    asNode(const Object& object)
    {
        if (object == nullptr)
            return  nullptr;
        return  Node(const_cast<FENode*>(object->cast<FENode>()));
    }
    FEProperty*     findProperty(const Node& node,const char* code)
    {
        if (node == nullptr)
            return  nullptr;
        auto    props   =   node->objects<FEProperty>();
        for (auto* prop : props)
        {
            if (prop != nullptr && prop->code() == code)
                return  prop;
        }
        return  nullptr;
    }
    const   FEProperty::Value*  propValue(FEProperty* prop,const char* name)
    {
        if (prop == nullptr)
            return  nullptr;
        const   auto*   obj =   prop->values().isExist(String(name));
        if (obj == nullptr || !obj->isValid())
            return  nullptr;
        return  &obj->value();
    }
};

/// ==================== 场景构建 ====================
struct  Scene
{
    Node    _root;
    Node    _childA;
    Node    _childB;
    Node    _grand;
};

/// <summary>
/// 给节点挂接一个覆盖全部值类型的属性组件
/// </summary>
static  void    fillProperty(FEContext& ctx,Node node,const String& code,const FEUuid& link)
{
    FEProperty* prop    =   new FEProperty(ctx);
    prop->setCode(code);
    prop->setValue("int_key",   int64(1234567890123LL));
    prop->setValue("real_key",  real(3.5));
    prop->setValue("string_key",String("hello & <world>"));
    prop->setValue("strings_key",Strings{"alpha","beta & gamma","<tag>"});
    prop->setValue("uint8s_key",uint8s{0,1,127,255});
    prop->setValue("reals_key", reals{0.5,-2.25,8.125});
    prop->setValue("rgba8_key", Rgba8(12,34,56,78));
    prop->setValue("uuid_key",  link);
    Component   com =   prop;
    node->addComponent(com);
}

static  Scene   makeScene(FEContext& ctx)
{
    Scene   scene;
    scene._root     =   new FENode(ctx);
    scene._childA   =   new FENode(ctx);
    scene._childB   =   new FENode(ctx);
    scene._grand    =   new FENode(ctx);

    scene._root->setName("root & \"main\"");
    scene._childA->setName("child_a");
    scene._childB->setName("child_b");
    scene._grand->setName("grandchild");

    scene._root->addChild(scene._childA);
    scene._root->addChild(scene._childB);
    scene._childA->addChild(scene._grand);

    fillProperty(ctx,scene._root,  "root_prop",  scene._grand->objectId());
    fillProperty(ctx,scene._childA,"child_prop", scene._root->objectId());
    fillProperty(ctx,scene._childB,"child_prop", scene._root->objectId());
    fillProperty(ctx,scene._grand, "grand_prop", scene._childA->objectId());
    return  scene;
}

/// ==================== 校验 ====================
static  Node    childById(const Node& node,const FEUuid& id)
{
    for (auto& child : node->children())
    {
        if (child != nullptr && child->objectId() == id)
            return  child;
    }
    return  nullptr;
}

static  void    verifyProperties(const Node& node,const char* code,const FEUuid& link,const char* tag)
{
    char    label[192]  =   {0};
    FEProperty* prop    =   findProperty(node,code);
    sprintf_s(label,sizeof(label),"%s: property '%s' present",tag,code);
    check(prop != nullptr,label);
    if (prop == nullptr)
        return;

    const   auto*   intVal  =   propValue(prop,"int_key");
    sprintf_s(label,sizeof(label),"%s: int value",tag);
    check(intVal != nullptr && std::holds_alternative<int64>(*intVal)
        &&std::get<int64>(*intVal) == 1234567890123LL,label);

    const   auto*   realVal =   propValue(prop,"real_key");
    sprintf_s(label,sizeof(label),"%s: real value",tag);
    check(realVal != nullptr && std::holds_alternative<real>(*realVal)
        &&std::get<real>(*realVal) == real(3.5),label);

    const   auto*   strVal  =   propValue(prop,"string_key");
    sprintf_s(label,sizeof(label),"%s: string value(转义往返)",tag);
    check(strVal != nullptr && std::holds_alternative<String>(*strVal)
        &&std::get<String>(*strVal) == String("hello & <world>"),label);

    const   auto*   strsVal =   propValue(prop,"strings_key");
    bool    strsOk  =   strsVal != nullptr && std::holds_alternative<Strings>(*strsVal);
    if (strsOk)
    {
        const   auto&   arr =   std::get<Strings>(*strsVal);
        strsOk  =   arr.size() == 3
                &&  arr[0] == String("alpha")
                &&  arr[1] == String("beta & gamma")
                &&  arr[2] == String("<tag>");
    }
    sprintf_s(label,sizeof(label),"%s: strings value",tag);
    check(strsOk,label);

    const   auto*   bytesVal    =   propValue(prop,"uint8s_key");
    bool    bytesOk =   bytesVal != nullptr && std::holds_alternative<uint8s>(*bytesVal);
    if (bytesOk)
    {
        const   auto&   arr =   std::get<uint8s>(*bytesVal);
        bytesOk =   arr.size() == 4 && arr[0] == 0 && arr[1] == 1 && arr[2] == 127 && arr[3] == 255;
    }
    sprintf_s(label,sizeof(label),"%s: uint8s value",tag);
    check(bytesOk,label);

    const   auto*   realsVal    =   propValue(prop,"reals_key");
    bool    realsOk =   realsVal != nullptr && std::holds_alternative<reals>(*realsVal);
    if (realsOk)
    {
        const   auto&   arr =   std::get<reals>(*realsVal);
        realsOk =   arr.size() == 3 && arr[0] == 0.5 && arr[1] == -2.25 && arr[2] == 8.125;
    }
    sprintf_s(label,sizeof(label),"%s: reals value",tag);
    check(realsOk,label);

    const   auto*   rgbaVal =   propValue(prop,"rgba8_key");
    sprintf_s(label,sizeof(label),"%s: rgba8 value",tag);
    check(rgbaVal != nullptr && std::holds_alternative<Rgba8>(*rgbaVal)
        &&std::get<Rgba8>(*rgbaVal) == Rgba8(12,34,56,78),label);

    const   auto*   uuidVal =   propValue(prop,"uuid_key");
    sprintf_s(label,sizeof(label),"%s: uuid value",tag);
    check(uuidVal != nullptr && std::holds_alternative<FEUuid>(*uuidVal)
        &&std::get<FEUuid>(*uuidVal) == link,label);
}

static  void    verifyTree(const Node& root,const Scene& src,const char* tag)
{
    char    label[192]  =   {0};
    sprintf_s(label,sizeof(label),"%s: root node",tag);
    check(root != nullptr && root->objectId() == src._root->objectId(),label);
    if (root == nullptr)
        return;

    sprintf_s(label,sizeof(label),"%s: root name(转义往返)",tag);
    check(std::strcmp(root->name(),src._root->name()) == 0,label);

    sprintf_s(label,sizeof(label),"%s: root has no parent",tag);
    check(root->parent() == nullptr,label);

    sprintf_s(label,sizeof(label),"%s: root child count",tag);
    check(root->children().size() == 2,label);

    Node    a   =   childById(root,src._childA->objectId());
    Node    b   =   childById(root,src._childB->objectId());
    sprintf_s(label,sizeof(label),"%s: child_a restored",tag);
    check(a != nullptr && std::strcmp(a->name(),"child_a") == 0,label);
    sprintf_s(label,sizeof(label),"%s: child_b restored",tag);
    check(b != nullptr && std::strcmp(b->name(),"child_b") == 0,label);
    if (a == nullptr)
        return;

    sprintf_s(label,sizeof(label),"%s: child_a child count",tag);
    check(a->children().size() == 1,label);
    if (a->children().empty())
        return;
    Node    grand   =   a->children()[0];
    sprintf_s(label,sizeof(label),"%s: grandchild restored",tag);
    check(grand != nullptr && grand->objectId() == src._grand->objectId(),label);
    if (grand == nullptr)
        return;
    sprintf_s(label,sizeof(label),"%s: grandchild parent",tag);
    check(grand->parent() != nullptr && grand->parent()->objectId() == src._childA->objectId(),label);

    verifyProperties(root,   "root_prop", src._grand->objectId(), tag);
    verifyProperties(a,      "child_prop",src._root->objectId(),  tag);
    verifyProperties(b,      "child_prop",src._root->objectId(),  tag);
    verifyProperties(grand,  "grand_prop",src._childA->objectId(),tag);
}

/// ==================== 文件往返 ====================
static  void    testFileRoundTrip(FEContext& ctx)
{
    namespace   fs  =   std::filesystem;
    const   fs::path    path    =   fs::temp_directory_path() / "fe_test_nodes.axml";

    Scene   src =   makeScene(ctx);

    FEFileFormat    fmt =   axmlFormat();
    auto    writer  =   FEFileFormatHelper::queryWriter(ctx,fmt);
    check(writer != nullptr,"file: query axml writer");
    if (writer == nullptr)
        return;
    check(writer->writeFile({src._root.get()},path.string()),"file: write axml");
    check(fs::exists(path),"file: axml exists");
    if (!fs::exists(path))
        return;

    /// 产物校验:标准 XML + 平铺节点 + parent 承载层级
    const   std::string text    =   readAll(path);
    check(contains(text,"<?xml version=\"1.0\""),"text: xml declaration");
    check(contains(text,"<axml version=\"1\">"),"text: axml root element");
    check(contains(text,"<nodes>"),"text: nodes section");
    check(countOf(text,"<node ") == 4,"text: flat node count(4)");
    check(!contains(text,"<children>"),"text: flat layout (no nested children)");
    check(countOf(text,"parent=\"\"") == 1,"text: only root has empty parent");
    check(contains(text,"root &amp; &quot;main&quot;"),"text: node name escaped");
    check(contains(text,"<property code=\"root_prop\">"),"text: property code");
    check(contains(text,"<item>beta &amp; gamma</item>"),"text: strings item escaped");
    check(contains(text,"<item>&lt;tag&gt;</item>"),"text: strings item '<' escaped");
    check(contains(text,"type=\"rgba8\""),"text: rgba8 type tag");
    check(contains(text,"type=\"uuid\""),"text: uuid type tag");

    auto    reader  =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(reader != nullptr,"file: query axml reader");
    if (reader == nullptr)
        return;
    Objects loaded  =   reader->readFiles({path.string()});
    check(loaded.size() == 1,"file: single root object");
    if (loaded.size() != 1)
        return;
    verifyTree(asNode(loaded[0]),src,"file");

    /// 不存在的文件:返回空,不崩溃
    Objects missing =   reader->readFiles({(fs::temp_directory_path() / "fe_missing_axml.axml").string()});
    check(missing.empty(),"file: missing file yields no objects");
}

/// ==================== 内存往返 ====================
static  void    testMemoryRoundTrip(FEContext& ctx)
{
    Scene   src =   makeScene(ctx);

    Buffer  buffer  =   new FEBuffer(ctx);
    buffer->cInfo()._buffer.resize(1u << 20);

    FEWriterMemory  writer(ctx,buffer);
    FEFileFormat    fmt =   axmlFormat();
    auto    writerFmt   =   FEFileFormatHelper::queryWriter(ctx,fmt);
    check(writerFmt != nullptr,"memory: query writer");
    if (writerFmt == nullptr)
        return;
    check(writerFmt->writeBuffer({src._root.get()},writer),"memory: write buffer");
    const   uint64  bytes   =   writer.tell();
    check(bytes > 0 && bytes < (1u << 20),"memory: buffer size");
    buffer->cInfo()._buffer.resize(size_t(bytes));

    auto    readerFmt   =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(readerFmt != nullptr,"memory: query reader");
    if (readerFmt == nullptr)
        return;
    Objects loaded  =   readerFmt->readBuffers({buffer});
    check(loaded.size() == 1,"memory: single root object");
    if (loaded.size() != 1)
        return;
    verifyTree(asNode(loaded[0]),src,"memory");
}

/// ==================== 注册表校验 ====================
static  void    testFormatRegistry(FEContext& ctx)
{
    FEFileFormatRegistry    registry(ctx);
    const   FEFileFormat*   writer  =   registry.writer(".axml");
    const   FEFileFormat*   reader  =   registry.reader(".axml");
    check(writer != nullptr && reader != nullptr,"registry: .axml registered");
    check(writer != nullptr && writer->_type == FEFileFormat::DT_Attribute,
          "registry: writer type is Attribute");
    check(reader != nullptr && reader->_type == FEFileFormat::DT_Attribute,
          "registry: reader type is Attribute");
    check(writer != nullptr
        &&writer->_mode.containFlag(FEFileFormat::SM_FILE)
        &&writer->_mode.containFlag(FEFileFormat::SM_MEMORY),
        "registry: writer supports file+memory");
}

/// ==================== 负向用例 ====================
static  const   char*   kIdA    =   "{11111111-1111-1111-1111-111111111111}";
static  const   char*   kIdB    =   "{22222222-2222-2222-2222-222222222222}";

static  void    testInvalidInputs(FEContext& ctx)
{
    /// 1. 非法 XML:未闭合标签
    {
        std::unordered_map<FEUuid,Node> nodes;
        auto    objs    =   FEFormatAXMLReader::parse(ctx,"<axml version=\"1\">",nodes);
        check(objs.empty(),"invalid: broken xml yields no objects");
    }
    /// 2. 缺失 <axml> 根
    {
        std::unordered_map<FEUuid,Node> nodes;
        auto    objs    =   FEFormatAXMLReader::parse(ctx,"<foo/>",nodes);
        check(objs.empty(),"invalid: missing axml root yields no objects");
    }
    /// 3. 版本不符
    {
        std::unordered_map<FEUuid,Node> nodes;
        auto    objs    =   FEFormatAXMLReader::parse(ctx,"<axml version=\"2\"><nodes/></axml>",nodes);
        check(objs.empty(),"invalid: unsupported version rejected");
    }
    /// 4. 缺失 <nodes>
    {
        std::unordered_map<FEUuid,Node> nodes;
        auto    objs    =   FEFormatAXMLReader::parse(ctx,"<axml version=\"1\"></axml>",nodes);
        check(objs.empty(),"invalid: missing nodes element rejected");
    }
    /// 5. 缺失 id 的节点被跳过
    {
        std::unordered_map<FEUuid,Node> nodes;
        auto    objs    =   FEFormatAXMLReader::parse(ctx,
            "<axml version=\"1\"><nodes><node name=\"no_id\"/></nodes></axml>",nodes);
        check(objs.empty(),"invalid: node without id skipped");
    }
    /// 6. 非法 UUID 文本:不崩溃,节点被跳过
    {
        std::unordered_map<FEUuid,Node> nodes;
        auto    objs    =   FEFormatAXMLReader::parse(ctx,
            "<axml version=\"1\"><nodes><node id=\"{not-a-uuid}\" name=\"bad\"/></nodes></axml>",nodes);
        check(objs.empty(),"invalid: malformed uuid skipped without crash");
    }
    /// 7. 重复 UUID:只保留首次
    {
        std::unordered_map<FEUuid,Node> nodes;
        std::string doc =   "<axml version=\"1\"><nodes>"
                            "<node id=\"" + std::string(kIdA) + "\" name=\"a\"/>"
                            "<node id=\"" + std::string(kIdA) + "\" name=\"b\"/>"
                            "</nodes></axml>";
        auto    objs    =   FEFormatAXMLReader::parse(ctx,doc,nodes);
        check(objs.size() == 1 && std::strcmp(objs[0]->cast<FENode>()->name(),"a") == 0,
              "invalid: duplicate uuid keeps first");
    }
    /// 8. 未知属性类型:节点保留,该值跳过
    {
        std::unordered_map<FEUuid,Node> nodes;
        std::string doc =   "<axml version=\"1\"><nodes><node id=\"" + std::string(kIdA) + "\">"
                            "<property code=\"p\">"
                            "<value name=\"good\" type=\"int\">7</value>"
                            "<value name=\"bad\" type=\"mystery\">1</value>"
                            "</property></node></nodes></axml>";
        auto    objs    =   FEFormatAXMLReader::parse(ctx,doc,nodes);
        check(objs.size() == 1,"invalid: unknown type keeps node");
        if (objs.size() == 1)
        {
            FEProperty* prop    =   findProperty(asNode(objs[0]),"p");
            check(prop != nullptr,"invalid: property still attached");
            check(propValue(prop,"good") != nullptr,"invalid: known value kept");
            check(propValue(prop,"bad") == nullptr,"invalid: unknown value skipped");
        }
    }
    /// 9. 非法 uuid 属性值:跳过该值
    {
        std::unordered_map<FEUuid,Node> nodes;
        std::string doc =   "<axml version=\"1\"><nodes><node id=\"" + std::string(kIdA) + "\">"
                            "<property code=\"p\"><value name=\"u\" type=\"uuid\">{oops}</value>"
                            "</property></node></nodes></axml>";
        auto    objs    =   FEFormatAXMLReader::parse(ctx,doc,nodes);
        check(objs.size() == 1 && findProperty(asNode(objs[0]),"p") != nullptr,
              "invalid: malformed uuid value keeps node");
        if (objs.size() == 1)
            check(propValue(findProperty(asNode(objs[0]),"p"),"u") == nullptr,
                  "invalid: malformed uuid value skipped");
    }
    /// 10. 父节点缺失:降级为根节点
    {
        std::unordered_map<FEUuid,Node> nodes;
        std::string doc =   "<axml version=\"1\"><nodes>"
                            "<node id=\"" + std::string(kIdA) + "\" parent=\"" + std::string(kIdB) + "\"/>"
                            "</nodes></axml>";
        auto    objs    =   FEFormatAXMLReader::parse(ctx,doc,nodes);
        check(objs.size() == 1 && objs[0]->cast<FENode>()->objectId() == FEUuid::from(kIdA),
              "invalid: missing parent treated as root");
    }
    /// 11. 父子成环:有限收敛,不崩溃
    {
        std::unordered_map<FEUuid,Node> nodes;
        std::string doc =   "<axml version=\"1\"><nodes>"
                            "<node id=\"" + std::string(kIdA) + "\" parent=\"" + std::string(kIdB) + "\"/>"
                            "<node id=\"" + std::string(kIdB) + "\" parent=\"" + std::string(kIdA) + "\"/>"
                            "</nodes></axml>";
        auto    objs    =   FEFormatAXMLReader::parse(ctx,doc,nodes);
        check(objs.size() == 1 && objs[0]->cast<FENode>()->children().size() == 1,
              "invalid: parent cycle converged without crash");
    }
    /// 12. 跨文件父引用:第二份文档的子节点挂到第一份文档的父节点
    {
        std::unordered_map<FEUuid,Node> nodes;
        std::string first   =   "<axml version=\"1\"><nodes>"
                                "<node id=\"" + std::string(kIdA) + "\" name=\"p\"/>"
                                "</nodes></axml>";
        auto    firstObjs   =   FEFormatAXMLReader::parse(ctx,first,nodes);
        check(firstObjs.size() == 1,"cross: first document has one root");

        std::string second  =   "<axml version=\"1\"><nodes>"
                                "<node id=\"" + std::string(kIdB) + "\" parent=\"" + std::string(kIdA) + "\" name=\"q\"/>"
                                "</nodes></axml>";
        auto    secondObjs  =   FEFormatAXMLReader::parse(ctx,second,nodes);
        check(secondObjs.empty(),"cross: child-only document has no root");
        auto    itr =   nodes.find(FEUuid::from(kIdA));
        check(itr != nodes.end() && itr->second->children().size() == 1,
              "cross: parent linked across documents");
    }
}

int     main(int argc,char** argv)
{
    UNUSED(argc,argv);
    setvbuf(stdout,nullptr,_IONBF,0);

    FEContext&  ctx =   FEContext::instance();

    printf("=== test.axml: node attribute xml round-trip ===\n");
    testFormatRegistry(ctx);
    testFileRoundTrip(ctx);
    testMemoryRoundTrip(ctx);
    testInvalidInputs(ctx);
    printf("=== %d passed, %d failed ===\n",g_pass,g_fail);

    return  g_fail == 0 ? 0 : 1;
}
