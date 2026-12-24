#include    <cmath>
#include    <cstdio>
#include    <cstring>
#include    <filesystem>
#include    <fstream>
#include    <string>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/FEFileFormatHelper.hpp"
#include    "../../inc/FENodeHelper.hpp"
#include    "../../inc/FEProperty.hpp"
#include    "../../inc/FEChunkInf.hpp"
#include    "../../inc/mesh/FEMeshBuilder.hpp"
#include    "../../inc/mesh/FEMesh.hpp"
#include    "../../inc/mesh/FEDrawElementUint16.hpp"
#include    "../../inc/material/FEMaterial.hpp"
#include    "../../inc/stream/FEWriterMemrory.hpp"
#include    "../../inc/stream/FEReaderMemory.hpp"
#include    "../../inc/fileFormat/model/fepj/FEFormatFepj.hpp"

using   namespace   FE;

namespace
{
    int     g_pass  =   0;
    int     g_fail  =   0;

    void    check(bool ok,const char* label)
    {
        if (ok)     {   ++  g_pass;     printf("[PASS] %s\n",label);    }
        else        {   ++  g_fail;     printf("[FAIL] %s\n",label);    }
        fflush(stdout);
    }
    template<typename T>
    bool    valueIs(const FEProperty& prop,const char* key,const T& expected)
    {
        const   auto*   obj =   prop.values().isExist(key);
        if (obj == nullptr)
            return  false;
        if (!std::holds_alternative<T>(obj->value()))
            return  false;
        return  std::get<T>(obj->value()) == expected;
    }
};

/// ==================== FEProperty 各类型往返 ====================
static  void    testPropertyRoundTrip(FEContext& ctx)
{
    FEProperty  src(ctx);
    src.setValue("int",     int64(-9876543210LL));
    src.setValue("real",    real(3.25));
    src.setValue("str",     String("hello fepj"));
    src.setValue("empty",   String());
    src.setValue("strs",    Strings{"a","bb","ccc"});
    src.setValue("u8s",     uint8s{1,2,3,255});
    src.setValue("reals",   reals{1.5,-2.5,3.0,1000000.0});
    src.setValue("uuid",    UUIDOF(FENode));

    Buffer          buf =   new FEBuffer(ctx);
    buf->cInfo()._buffer.resize(4096);
    FEWriterMemory  writer(ctx,buf);
    FESerializeCtx  xsCtx;
    uint            version =   0;
    src.serialize(writer,version,xsCtx);
    const   uint64  written =   writer.tell();
    check(written > 0 && written < 4096,"property: serialize bytes");
    /// 收缩到实际写入长度,读取越界会直接断言
    buf->cInfo()._buffer.resize(size_t(written));

    FEProperty      dst(ctx);
    FEReaderMemory  reader(ctx,buf);
    dst.deserialize(reader,version,xsCtx);

    check(dst.values().data().size() == src.values().data().size(),"property: value count");
    check(valueIs<int64>(dst,"int",     int64(-9876543210LL)),      "property: int64");
    check(valueIs<real>(dst,"real",     real(3.25)),                "property: real");
    check(valueIs<String>(dst,"str",    String("hello fepj")),      "property: string");
    check(valueIs<String>(dst,"empty",  String()),                  "property: empty string");
    check(valueIs<Strings>(dst,"strs",  Strings{"a","bb","ccc"}),   "property: string array");
    check(valueIs<uint8s>(dst,"u8s",    uint8s{1,2,3,255}),         "property: uint8 array");
    check(valueIs<reals>(dst,"reals",   reals{1.5,-2.5,3.0,1000000.0}),"property: real array");
    check(valueIs<FEUuid>(dst,"uuid",   UUIDOF(FENode)),            "property: uuid");
    check(reader.tell() == written,"property: stream consumed exactly");
}

/// ==================== 节点树构造与校验 ====================
static  Node    makeTree(FEContext& ctx,const char* rootName,size_t childCount)
{
    Node    root = new FENode(ctx);
    root->setName(rootName);
    root->setLocalTranslation(real3(real(1),real(2),real(3)));
    for (size_t i = 0; i < childCount; ++ i)
    {
        Node    child = new FENode(ctx);
        child->setName("child_" + std::to_string(i));
        child->setLocalTranslation(real3(real(i),real(i) * 2,real(i) * 3));
        child->setLocalScaling(real3(real(i) + 1,real(i) + 1,real(i) + 1));
        root->addChild(child);
    }
    return  root;
}
static  bool    verifyTree(const Node& root,const char* rootName,size_t childCount)
{
    if (root == nullptr)
    {   printf("       verify: root is null\n");    return  false;    }
    if (root->children().size() != childCount)
    {   printf("       verify: child count %zu != %zu\n",root->children().size(),childCount);  return  false;  }
    if (strcmp(root->name(),rootName) != 0)
    {   printf("       verify: root name '%s' != '%s'\n",root->name(),rootName);   return  false;  }
    const   auto    rootTrans =   root->localTranslation();
    if (rootTrans.x != 1.0 || rootTrans.y != 2.0 || rootTrans.z != 3.0)
    {
        printf("       verify: root pos (%f,%f,%f) != (1,2,3)\n",
            double(rootTrans.x),double(rootTrans.y),double(rootTrans.z));
        return  false;
    }
    for (size_t i = 0; i < childCount; ++ i)
    {
        const   auto&   child =   root->children()[i];
        if (child == nullptr)
        {   printf("       verify: child[%zu] is null\n",i);    return  false;    }
        const   String  expectedName =   "child_" + std::to_string(i);
        if (strcmp(child->name(),expectedName.c_str()) != 0)
        {
            printf("       verify: child[%zu] name '%s' != '%s'\n",i,child->name(),expectedName.c_str());
            return  false;
        }
        const   auto    pos =   child->localTranslation();
        if (pos.x != real(i) || pos.y != real(i) * 2 || pos.z != real(i) * 3)
        {
            printf("       verify: child[%zu] pos (%f,%f,%f) != (%f,%f,%f)\n",i,
                double(pos.x),double(pos.y),double(pos.z),
                double(real(i)),double(real(i) * 2),double(real(i) * 3));
            return  false;
        }
        if (child->localScaling().x != real(i) + 1)
        {
            printf("       verify: child[%zu] scale %f != %f\n",i,
                double(child->localScaling().x),double(real(i) + 1));
            return  false;
        }
    }
    return  true;
}
static  FEFileFormat   makeFormat()
{
    FEFileFormat    fmt(".fepj","1.0.0.0","FE Buildin Format!");
    fmt._type   =   FEFileFormat::DT_Model;
    fmt._mode   =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;
    return  fmt;
}

/// ==================== 节点树内存往返 ====================
static  void    testNodeMemoryRoundTrip(FEContext& ctx)
{
    Node    root = makeTree(ctx,"root_mem",100);
    Buffer  buf  =   new FEBuffer(ctx);
    buf->cInfo()._buffer.resize(1024 * 1024);
    FEWriterMemory  writer(ctx,buf);
    FESerializeCtx  xsCtx;

    FEFileFormat    fmt         =   makeFormat();
    auto            writerFmt   =   FEFileFormatHelper::queryWriter(ctx,fmt);
    check(writerFmt != nullptr,"memory: query writer");
    if (writerFmt == nullptr)
        return;
    check(writerFmt->writeBuffer({root.get()},writer),"memory: write buffer");
    const   uint64  written =   writer.tell();
    check(written > 0,"memory: buffer bytes");
    buf->cInfo()._buffer.resize(size_t(written));

    auto    readerFmt =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(readerFmt != nullptr,"memory: query reader");
    if (readerFmt == nullptr)
        return;
    Objects objects =   readerFmt->readBuffers({buf});
    check(objects.size() == 1,"memory: object count");
    if (objects.size() != 1)
        return;
    Node    loaded =   objects[0]->cast<FENode>();
    check(loaded != nullptr,"memory: root is node");
    if (loaded == nullptr)
        return;
    check(loaded->objectId() == root->objectId(),"memory: object id preserved");
    check(verifyTree(loaded,"root_mem",100),"memory: tree content");
}

/// ==================== 节点树文件往返 ====================
static  void    testNodeFileRoundTrip(FEContext& ctx)
{
    namespace   fs  =   std::filesystem;
    const   fs::path    path =   fs::temp_directory_path() / "fe_test_fepj_node.fepj";
    Node    root = makeTree(ctx,"root_file",64);

    FEFileFormat    fmt         =   makeFormat();
    auto            writerFmt   =   FEFileFormatHelper::queryWriter(ctx,fmt);
    check(writerFmt != nullptr,"file: query writer");
    if (writerFmt == nullptr)
        return;
    check(writerFmt->writeFile({root.get()},path.string()),"file: write");
    check(fs::exists(path),"file: exists");
    if (!fs::exists(path))
        return;
    const   uint64  fileSize    =   uint64(fs::file_size(path));
    check(fileSize > 0,"file: size");
    printf("       file size = %llu bytes\n",(unsigned long long)fileSize);

    auto    readerFmt =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(readerFmt != nullptr,"file: query reader");
    if (readerFmt != nullptr)
    {
        Objects objects =   readerFmt->readFiles({path.string()});
        check(objects.size() == 1,"file: object count");
        if (objects.size() == 1)
        {
            Node    loaded =   objects[0]->cast<FENode>();
            check(loaded != nullptr,"file: root is node");
            if (loaded != nullptr)
            {
                check(loaded->objectId() == root->objectId(),"file: object id preserved");
                check(verifyTree(loaded,"root_file",64),"file: tree content");
            }
        }
    }
    fs::remove(path);
}

/// ==================== 节点累计欧拉角账本往返 ====================
/// 旋转朝向由四元数表示,圈数由账本(_eulerDeg)携带;序列化必须一起保存,
/// 否则重开工程后多圈旋转会退回 ±180°
static  void    testNodeEulerLedgerRoundTrip(FEContext& ctx)
{
    Node    root =   new FENode(ctx);
    root->setName("ledger_root");
    root->setLocalEuler(real3(0.0,0.0,720.0));
    Node    child =   new FENode(ctx);
    child->setName("ledger_child");
    child->setLocalEuler(real3(30.0,0.0,720.0));
    root->addChild(child);
    Node    plain =   new FENode(ctx);
    plain->setName("plain_child");
    root->addChild(plain);

    Buffer  buf  =   new FEBuffer(ctx);
    buf->cInfo()._buffer.resize(1024 * 1024);
    FEWriterMemory  writer(ctx,buf);
    FESerializeCtx  xsCtx;
    FEFileFormat    fmt =   makeFormat();
    auto    writerFmt   =   FEFileFormatHelper::queryWriter(ctx,fmt);
    check(writerFmt != nullptr,"ledger: query writer");
    if (writerFmt == nullptr)
        return;
    check(writerFmt->writeBuffer({root.get()},writer),"ledger: write buffer");
    uint64  written =   writer.tell();
    check(written > 0,"ledger: buffer bytes");
    buf->cInfo()._buffer.resize(size_t(written));

    auto    readerFmt =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(readerFmt != nullptr,"ledger: query reader");
    if (readerFmt == nullptr)
        return;
    Objects objects =   readerFmt->readBuffers({buf});
    check(objects.size() == 1,"ledger: object count");
    if (objects.size() != 1)
        return;
    Node    loaded =   objects[0]->cast<FENode>();
    check(loaded != nullptr,"ledger: root is node");
    if (loaded == nullptr)
        return;
    check(loaded->localEulerValid(),"ledger: root valid");
    check(std::abs(loaded->localEuler().z - 720.0) <= 1e-3,"ledger: root Z 720");
    check(loaded->children().size() == 2,"ledger: child count");
    if (loaded->children().size() != 2)
        return;
    const   auto&   childL  =   loaded->children()[0];
    check(childL->localEulerValid(),"ledger: child valid");
    check(std::abs(childL->localEuler().z - 720.0) <= 1e-3,"ledger: child Z 720");
    check(std::abs(childL->localEuler().x - 30.0) <= 1e-3,"ledger: child X 30");
    quatr   expected    =   quatr(glm::radians(real3(30.0,0.0,0.0)));
    check(std::abs((real)glm::dot(quatr(childL->localRotation()),expected)) >= 1.0 - 1e-6,
        "ledger: child orientation 30deg");
    /// 未设置账本的节点应保持"无效",回退四元数换算(±180° 语义)
    const   auto&   plainL  =   loaded->children()[1];
    check(!plainL->localEulerValid(),"ledger: plain invalid");
    check(std::abs(plainL->localEuler().z) <= 1e-3,"ledger: plain Z 0");
}

/// ==================== 节点引用往返:网格/材质走对象映射表索引 ====================
static  void    testNodeRefRoundTrip(FEContext& ctx)
{
    /// 基础 FEMaterial 默认没有创建器,补一个纯 CPU 实现,避免用例依赖渲染设备
    static  bool    s_matRegistered =   false;
    if (!s_matRegistered)
    {
        systemRegCreator(UUIDOF(FEMaterial),[](FEContext& context,const FEAllocator&){ return  new FEMaterial(context); });
        s_matRegistered =   true;
    }
    /// 共享一份网格与材质,引用越多越能体现映射表压缩
    Attrs   attrs   =   {   FEAttribute(IS_VERTEX_POS   ,FMT_R32G32B32_FLOAT ),
                            FEAttribute(IS_VERTEX_COLOR0,FMT_R8G8B8A8_UNORM) };
    const   floats  poss    =   { 0,0,0,  1,0,0,  1,1,0,  0,1,0 };
    const   Rgba8s  colors  =   { Rgba8(255,255,255,255),Rgba8(255,255,255,255),
                                  Rgba8(255,255,255,255),Rgba8(255,255,255,255) };
    const   uints   indices =   { 0,1,2, 0,2,3 };
    Mesh            mesh    =   FEMeshBuilder::makeMesh(ctx,attrs,poss,floats(),colors,floats(),indices);
    Material        mat     =   new FEMaterial(ctx);
    check(mesh != nullptr,"ref: mesh built");
    if (mesh == nullptr)
        return;

    Node    root    =   new FENode(ctx);
    root->setName("ref_root");
    for (int i = 0; i < 4; ++i)
    {
        Node    child   =   new FENode(ctx);
        child->setName(String("ref_child_") + std::to_string(i));
        child->setMesh(mesh.get());
        child->setMaterial(mat.get());
        root->addChild(child);
    }

    Buffer  buf     =   new FEBuffer(ctx);
    buf->cInfo()._buffer.resize(1024 * 1024);
    FEWriterMemory  writer(ctx,buf);
    FEFileFormat    fmt =   makeFormat();
    auto            writerFmt   =   FEFileFormatHelper::queryWriter(ctx,fmt);
    check(writerFmt != nullptr,"ref: query writer");
    if (writerFmt == nullptr)
        return;
    check(writerFmt->writeBuffer({root.get()},writer),"ref: write buffer");
    const   uint64  written =   writer.tell();
    buf->cInfo()._buffer.resize(size_t(written));
    check(written > 0,"ref: buffer bytes");

    auto    readerFmt   =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(readerFmt != nullptr,"ref: query reader");
    if (readerFmt == nullptr)
        return;
    Objects objects =   readerFmt->readBuffers({buf});
    check(objects.size() == 1,"ref: object count");
    if (objects.size() != 1)
        return;
    Node    loaded  =   objects[0]->cast<FENode>();
    check(loaded != nullptr,"ref: root is node");
    if (loaded == nullptr)
        return;
    check(loaded->children().size() == 4,"ref: child count");
    for (auto& var : loaded->children())
    {
        check(var->mesh() != nullptr && var->mesh()->objectId() == mesh->objectId(),
              "ref: mesh reference restored");
        check(var->material() != nullptr && var->material()->objectId() == mat->objectId(),
              "ref: material reference restored");
    }
    if (loaded->children().size() == 4)
    {
        check(loaded->children()[0]->mesh() == loaded->children()[3]->mesh(),
              "ref: shared mesh resolved to one instance");
        check(loaded->children()[0]->material() == loaded->children()[3]->material(),
              "ref: shared material resolved to one instance");
    }
}

/// ==================== FEMesh 序列化往返(直接走 serializeTraits) ====================
static  void    testMeshSerializeRoundTrip(FEContext& ctx)
{
    /// 显式网格:位置 + 法线两个顶点缓冲,一个 uint16 索引三角形图元
    FEMesh  src(ctx);
    const   floats  positions   =   { 0,0,0,  1,0,0,  0,1,0 };
    const   floats  normals     =   { 0,0,1,  0,0,1,  0,0,1 };
    src.setAttribute(FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT),positions);
    src.setAttribute(FEAttribute(IS_VERTEX_NOR,FMT_R32G32B32_FLOAT),normals);

    auto    tri     =   new FEDrawElementUint16(ctx);
    tri->setPrimitive(PRI_TRIANGLES);
    tri->index()    =   { 0,1,2 };
    Primitives  primitives;
    primitives.push_back(Primitive(tri));
    src.setPrimitives(primitives);
    src.updateAabb();

    char    srcMd5[36]  =   {};
    src.fingerprint().toString2(srcMd5);

    /// ---- 序列化:直接调用 FEMesh::serialize(内部走 serializeTraits) ----
    Buffer          buf =   new FEBuffer(ctx);
    buf->cInfo()._buffer.resize(64 * 1024);
    FEWriterMemory  writer(ctx,buf);
    FESerializeCtx  xsCtx;
    uint            version =   0;
    src.serialize(writer,version,xsCtx);
    const   uint64  written =   writer.tell();
    check(written > 0 && written < (64u << 10),"mesh traits: serialize bytes");
    buf->cInfo()._buffer.resize(size_t(written));

    /// ---- 反序列化:直接调用 FEMesh::deserialize(内部走 deserializeTraits) ----
    FEMesh          dst(ctx);
    FEReaderMemory  reader(ctx,buf);
    uint            rversion =   0;
    dst.deserialize(reader,rversion,xsCtx);
    check(reader.tell() == written,"mesh traits: stream consumed exactly");

    check(dst.geometry() == nullptr,"mesh traits: no geometry");
    check(dst.buffers().size() == 2,"mesh traits: buffer count");
    check(dst.primitives().size() == 1,"mesh traits: primitive count");

    /// 顶点缓冲按槽位比对属性、长度与原始字节
    auto    compareBuffer   =   [&](const char* label,FEAttribute attr,const floats& expect)
    {
        auto*   got =   dst.get(attr);
        const   bool    ok  =   got != nullptr
                            &&  got->length() == expect.size() * sizeof(float)
                            &&  memcmp(got->data(),expect.data(),size_t(got->length())) == 0;
        check(ok,label);
    };
    compareBuffer("mesh traits: position buffer",FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT),positions);
    compareBuffer("mesh traits: normal buffer",  FEAttribute(IS_VERTEX_NOR,FMT_R32G32B32_FLOAT),normals);

    /// 图元类型、拓扑与索引值
    if (!dst.primitives().empty())
    {
        auto*   elems   =   dynamic_cast<FEDrawElementUint16*>(
                                const_cast<FEPrimitive*>(dst.primitives()[0].get()));
        check(elems != nullptr,"mesh traits: primitive type");
        if (elems != nullptr)
        {
            check(elems->primitive() == PRI_TRIANGLES,"mesh traits: topology");
            check(elems->index().size() == 3,"mesh traits: index count");
            check(elems->index().size() == 3
                &&elems->index()[0] == 0 && elems->index()[1] == 1 && elems->index()[2] == 2,
                "mesh traits: index values");
        }
    }

    /// 内容指纹随块末尾一起还原,必须与源网格一致
    char    dstMd5[36]  =   {};
    dst.fingerprint().toString2(dstMd5);
    check(dst.hasFingerprint(),"mesh traits: has fingerprint");
    check(strcmp(srcMd5,dstMd5) == 0,"mesh traits: fingerprint");
}

/// ==================== 缺失 classId 的异常块 ====================
/// 日志探针:接管引擎日志通知,统计各级别条目数并记录跳过块的警告文本,
/// 析构时还原原回调,保证不干扰其他用例
class   LogProbe
{
public:
    /// <summary>
    /// 绑定上下文并接管日志通知
    /// </summary>
    /// <param name="ctx">引擎上下文</param>
    explicit    LogProbe(FEContext& ctx)
        :_ctx(ctx)
        ,_prev(ctx.log().notify())
    {
        ctx.log().notify()  =   [this](const char* module,const char* type,
                                       const char* text,const FEDateTime&)
        {
            UNUSED(module);
            if (strcmp(type,FELog::nameOfEnum(FELog::LEVEL_ERROR)) == 0
                || strcmp(type,FELog::nameOfEnum(FELog::LEVEL_EXCEPTION)) == 0)
                ++ _errors;
            else if (strcmp(type,FELog::nameOfEnum(FELog::LEVEL_WARNING)) == 0)
            {
                ++ _warnings;
                _lastWarning    =   text ? text : "";
            }
        };
    }
    /// <summary>
    /// 还原原日志通知回调
    /// </summary>
    ~LogProbe()
    {
        _ctx.log().notify() =   _prev;
    }
    /// <summary>
    /// 捕获到的错误 / 异常日志条数
    /// </summary>
    /// <returns>条数,0 表示整个流程没有错误日志</returns>
    int     errorCount() const
    {
        return  _errors;
    }
    /// <summary>
    /// 捕获到的警告日志条数
    /// </summary>
    /// <returns>条数</returns>
    int     warningCount() const
    {
        return  _warnings;
    }
    /// <summary>
    /// 最后一条警告的文本内容
    /// </summary>
    /// <returns>警告文本,没有警告时为空串</returns>
    const   std::string&    lastWarning() const
    {
        return  _lastWarning;
    }
private:
    /// 所属引擎上下文
    FEContext&          _ctx;
    /// 原有日志通知回调
    FELog::NotifyEvent  _prev;
    /// 已捕获的错误 / 异常日志条数
    int                 _errors     =   0;
    /// 已捕获的警告日志条数
    int                 _warnings   =   0;
    /// 最后一条警告文本
    std::string         _lastWarning;
};

/// <summary>
/// 把一个 classId 缺失的块追加到字节流末尾:块头声明按 uint8 类索引存类 id,
/// 索引值指向类映射表之外,读取端应判定 classId 无效后按块长整块跳过
/// </summary>
/// <param name="bytes">追加目标的字节流</param>
static  void    appendBrokenClassChunk(uint8s& bytes)
{
    const   uint64      payload =   8;
    FEChunkInf          infor(uint8(0),0xFFFF,sizeof(FEChunkInf) + sizeof(uint8) + payload);
    infor._isClassIndex =   1;
    const   uint8*      head    =   reinterpret_cast<const uint8*>(&infor);
    bytes.insert(bytes.end(),head,head + sizeof(infor));
    /// 类索引越界(0xFF 远超实际类映射表长度)
    bytes.push_back(uint8(0xFF));
    /// 块内负载:跳过时必须按块长越过,不能被当成下一个块头解析
    bytes.insert(bytes.end(),size_t(payload),uint8(0x5A));
}

/// <summary>
/// 序列化一棵节点树并取回完整字节流
/// </summary>
/// <param name="ctx">引擎上下文</param>
/// <param name="root">待序列化的节点树根</param>
/// <param name="bytes">输出的字节流</param>
/// <returns>true 表示序列化成功</returns>
static  bool    serializeBytes(FEContext& ctx,Node root,uint8s& bytes)
{
    Buffer  buf =   new FEBuffer(ctx);
    buf->cInfo()._buffer.resize(1024 * 1024);
    FEWriterMemory  writer(ctx,buf);
    FEFileFormat    fmt =   makeFormat();
    auto            writerFmt   =   FEFileFormatHelper::queryWriter(ctx,fmt);
    if (writerFmt == nullptr || !writerFmt->writeBuffer({root.get()},writer))
        return  false;
    const   uint64  written =   writer.tell();
    if (written == 0)
        return  false;
    buf->cInfo()._buffer.resize(size_t(written));
    bytes.assign(buf->cInfo()._buffer.begin(),buf->cInfo()._buffer.end());
    return  true;
}

/// <summary>
/// 计算对象流起点(文件头与两张映射表之后的偏移)
/// </summary>
/// <param name="ctx">引擎上下文</param>
/// <param name="bytes">完整 fepj 字节流</param>
/// <returns>对象流起点的字节偏移,0 表示解析失败</returns>
static  uint64  objectStreamOffset(FEContext& ctx,const uint8s& bytes)
{
    Buffer          buf =   new FEBuffer(ctx);
    buf->cInfo()._buffer    =   bytes;
    FEReaderMemory  reader(ctx,buf);
    FEFepjHeader    header(false);
    if (header.read(reader) != sizeof(FEFepjHeader::Header))
        return  0;
    FESerializeCtx  xsCtx;
    if (!xsCtx.readTables(reader))
        return  0;
    return  reader.tell();
}

/// <summary>
/// 把字节流写入临时文件
/// </summary>
/// <param name="path">目标文件路径</param>
/// <param name="bytes">待写入的字节流</param>
/// <returns>true 表示写入成功</returns>
static  bool    writeBytes(const std::filesystem::path& path,const uint8s& bytes)
{
    std::ofstream   out(path,std::ios::binary|std::ios::trunc);
    if (!out.is_open())
        return  false;
    out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
    return  out.good();
}

/// ==================== 缺失 classId 块与正常块混合的文件 ====================
/// <summary>
/// 异常块跳过之后,后续合法块必须完整读回,且整个过程不抛异常、不产生错误日志
/// </summary>
/// <param name="ctx">引擎上下文</param>
static  void    testBrokenClassChunkMixed(FEContext& ctx)
{
    namespace   fs  =   std::filesystem;
    const   size_t  childCount  =   16;
    Node            root        =   makeTree(ctx,"broken_mixed",childCount);
    uint8s          bytes;
    check(serializeBytes(ctx,root,bytes),"broken mixed: serialize valid tree");
    if (bytes.empty())
        return;
    const   uint64  offset  =   objectStreamOffset(ctx,bytes);
    check(offset > 0 && offset < bytes.size(),"broken mixed: object stream offset");
    if (offset == 0 || offset >= bytes.size())
        return;
    /// 正常对象流之前插入一个 classId 缺失的块
    uint8s  mixed;
    mixed.reserve(bytes.size() + 64);
    mixed.insert(mixed.end(),bytes.begin(),bytes.begin() + size_t(offset));
    appendBrokenClassChunk(mixed);
    mixed.insert(mixed.end(),bytes.begin() + size_t(offset),bytes.end());

    const   fs::path    path    =   fs::temp_directory_path() / "fe_test_fepj_broken_mixed.fepj";
    check(writeBytes(path,mixed),"broken mixed: write file");
    auto    readerFmt   =   FEFileFormatHelper::queryReader(ctx,makeFormat());
    check(readerFmt != nullptr,"broken mixed: query reader");
    if (readerFmt == nullptr)
    {
        fs::remove(path);
        return;
    }

    Objects     objects;
    int         errorLogs   =   -1;
    int         warnLogs    =   -1;
    std::string skipLog;
    bool        thrown      =   false;
    try
    {
        LogProbe    probe(ctx);
        objects =   readerFmt->readFiles({path.string()});
        errorLogs   =   probe.errorCount();
        warnLogs    =   probe.warningCount();
        skipLog     =   probe.lastWarning();
    }
    catch (...)
    {
        thrown  =   true;
    }
    check(!thrown,"broken mixed: no exception thrown");
    check(errorLogs == 0,"broken mixed: no error log");
    /// 警告条数证明异常块确实走了"跳过整块"分支,而不是靠截断提前结束
    check(warnLogs == 1,"broken mixed: invalid chunk skipped once");
    check(skipLog.find("skip chunk") != std::string::npos,"broken mixed: skip warning recorded");
    check(objects.size() == 1,"broken mixed: object count");
    if (objects.size() == 1)
    {
        Node    loaded  =   objects[0]->cast<FENode>();
        check(loaded != nullptr,"broken mixed: root is node");
        if (loaded != nullptr)
        {
            check(loaded->objectId() == root->objectId(),"broken mixed: object id preserved");
            check(verifyTree(loaded,"broken_mixed",childCount),"broken mixed: tree content");
        }
    }
    fs::remove(path);
}

/// ==================== 仅包含缺失 classId 块的文件 ====================
/// 整份对象流只有一个异常块:必须安静地读完并返回空结果,不崩溃、不抛异常、无错误日志
static  void    testBrokenClassChunkOnly(FEContext& ctx)
{
    namespace   fs  =   std::filesystem;
    Node            source  =   makeTree(ctx,"broken_only_source",2);
    uint8s          bytes;
    check(serializeBytes(ctx,source,bytes),"broken only: serialize source");
    if (bytes.empty())
        return;
    const   uint64  offset  =   objectStreamOffset(ctx,bytes);
    check(offset > 0 && offset < bytes.size(),"broken only: object stream offset");
    if (offset == 0 || offset >= bytes.size())
        return;
    /// 文件头与映射表保留,对象流只留一个 classId 缺失的块
    uint8s  only;
    only.reserve(size_t(offset) + 64);
    only.insert(only.end(),bytes.begin(),bytes.begin() + size_t(offset));
    appendBrokenClassChunk(only);

    const   fs::path    path    =   fs::temp_directory_path() / "fe_test_fepj_broken_only.fepj";
    check(writeBytes(path,only),"broken only: write file");
    auto    readerFmt   =   FEFileFormatHelper::queryReader(ctx,makeFormat());
    check(readerFmt != nullptr,"broken only: query reader");
    if (readerFmt == nullptr)
    {
        fs::remove(path);
        return;
    }

    Objects     objects;
    int         errorLogs   =   -1;
    int         warnLogs    =   -1;
    bool        thrown      =   false;
    try
    {
        LogProbe    probe(ctx);
        objects =   readerFmt->readFiles({path.string()});
        errorLogs   =   probe.errorCount();
        warnLogs    =   probe.warningCount();
    }
    catch (...)
    {
        thrown  =   true;
    }
    check(!thrown,"broken only: no exception thrown");
    check(errorLogs == 0,"broken only: no error log");
    check(warnLogs == 1,"broken only: invalid chunk skipped once");
    check(objects.empty(),"broken only: empty result");
    fs::remove(path);
}

int     main(int argc,char** argv)
{
    UNUSED(argc,argv);
    setvbuf(stdout,nullptr,_IONBF,0);
    FEContext&      ctx =   FEContext::instance();

    printf("=== test.fepj: serialization round-trip ===\n");
    testPropertyRoundTrip(ctx);
    testMeshSerializeRoundTrip(ctx);
    testNodeMemoryRoundTrip(ctx);
    testNodeFileRoundTrip(ctx);
    testNodeEulerLedgerRoundTrip(ctx);
    testNodeRefRoundTrip(ctx);
    testBrokenClassChunkMixed(ctx);
    testBrokenClassChunkOnly(ctx);
    printf("=== %d passed, %d failed ===\n",g_pass,g_fail);

    return  g_fail == 0 ? 0 : 1;
}
