/// test.xml.scene
/// 明文场景(.mxml)读写往返测试:
///   1. 构建节点树 + 参数化几何体(球) + 网格,保存为 .mxml
///   2. 校验产物确实是明文(包含节点/几何体/参数文本,不含二进制块)
///   3. 从文件与内存两条路径回读,校验节点属性、网格顶点、几何体参数

#include    <cmath>
#include    <cstdio>
#include    <cstring>
#include    <filesystem>
#include    <fstream>
#include    <string>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/FEFileFormatHelper.hpp"
#include    "../../inc/FEBuffer.hpp"
#include    "../../inc/FEColor.hpp"
#include    "../../inc/node/FENode.hpp"
#include    "../../inc/stream/FEWriterMemrory.hpp"
#include    "../../inc/mesh/FEMesh.hpp"
#include    "../../inc/mesh/FEDrawElementUint16.hpp"
#include    "../../inc/geometry/FEGeometrySphere.hpp"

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
    FEFileFormat    makeFormat()
    {
        FEFileFormat    fmt(".mxml","1.0.0.0","FE XML Format!");
        fmt._type   =   FEFileFormat::DT_Model;
        fmt._mode   =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;
        return  fmt;
    }
    bool    contains(const std::string& text,const char* key)
    {
        return  text.find(key) != std::string::npos;
    }
};

/// ==================== 场景构建 ====================
struct  SceneData
{
    Node    _root;
    Node    _child;
    Mesh    _mesh;
    Object  _geometry;
};

static  SceneData   makeScene(FEContext& ctx)
{
    SceneData   data;

    data._root  =   new FENode(ctx);
    data._root->setName("root_xml");
    data._root->setLocalTranslation(real3(real(1),real(2),real(3)));
    data._root->setLocalScaling(real3(real(2),real(2),real(2)));
    data._root->setColor(Rgba8(10,20,30,255));

    data._geometry  =   new FEGeometrySphere(ctx);
    auto*   sphere  =   dynamic_cast<FEGeometrySphere*>(data._geometry.get());
    sphere->param().radius          =   2.5f;
    sphere->param().widthSegments   =   16;
    sphere->param().heightSegments  =   8;

    Attrs   attrs;
    attrs.push_back(FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT));
    attrs.push_back(FEAttribute(IS_VERTEX_NOR,FMT_R32G32B32_FLOAT));

    FEGeometryParam*    param   =   dynamic_cast<FEGeometryParam*>(data._geometry.get());
    data._mesh  =   param->triangular(attrs);
    data._mesh->setGeometry(param);

    data._child =   new FENode(ctx);
    data._child->setName("sphere_node");
    data._child->setMesh(data._mesh.get());
    data._child->setLocalTranslation(real3(real(4),real(5),real(6)));
    data._child->adoptLocalEuler(real3(real(10),real(20),real(30)),true);


    data._root->addChild(data._child);
    return  data;
}

/// ==================== 文件往返 ====================
static  void    testFileRoundTrip(FEContext& ctx)
{
    namespace   fs  =   std::filesystem;
    const   fs::path    path    =   fs::temp_directory_path() / "fe_test_scene.mxml";

    SceneData   src =   makeScene(ctx);
    const   uint64  srcPosBytes =   src._mesh->buffers().empty() ? 0 : src._mesh->buffers()[0].length();
    check(src._mesh != nullptr && srcPosBytes > 0,"scene: source mesh built");

    FEFileFormat    fmt =   makeFormat();
    auto    writer  =   FEFileFormatHelper::queryWriter(ctx,fmt);
    check(writer != nullptr,"file: query xml writer");
    if (writer == nullptr)
        return;
    check(writer->writeFile({src._root.get()},path.string()),"file: write xml");
    check(fs::exists(path),"file: xml exists");

    /// 明文校验:可读文本 + 关键节点/参数都在
    std::string     text;
    {
        std::ifstream   stream(path,std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());
    }
    check(contains(text,"<feScene"),"text: root element");
    check(contains(text,"<nodes>"),"text: node section");
    check(contains(text,"root_xml"),"text: node name");
    check(contains(text,"FEGeometrySphere"),"text: geometry class");
    check(contains(text,"radius=\"2.5\""),"text: geometry param plain");
    check(contains(text,"<attribute slot=\"IS_VERTEX_POS\""),"text: vertex buffer attribute");
    check(contains(text,"<geometry ref="),"text: parametric mesh geometry ref");
    check(contains(text,"<inputs>"),"text: geometry inputs");
    check(text.find('\0') == std::string::npos,"text: no binary bytes");

    auto    reader  =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(reader != nullptr,"file: query xml reader");
    if (reader == nullptr)
        return;
    Objects loaded  =   reader->readFiles({path.string()});
    check(loaded.size() == 1,"file: entry count");
    if (loaded.size() != 1)
        return;

    Node    root    =   Node(const_cast<FENode*>(loaded[0]->cast<FENode>()));
    check(root != nullptr,"file: root is node");
    if (root == nullptr)
        return;

    check(root->objectId() == src._root->objectId(),"file: root id preserved");
    check(root->children().size() == 1,"file: child count");
    check(strcmp(root->name(),"root_xml") == 0,"file: root name");
    check(std::abs(root->localTranslation().x - real(1)) < real(1e-9)
        &&std::abs(root->localTranslation().z - real(3)) < real(1e-9),"file: root translation");
    check(std::abs(root->localScaling().x - real(2)) < real(1e-9),"file: root scaling");
    check(root->color() == Rgba8(10,20,30,255),"file: root color");

    if (root->children().empty())
        return;
    Node    child   =   root->children()[0];
    check(child != nullptr,"file: child node");
    if (child == nullptr)
        return;
    check(strcmp(child->name(),"sphere_node") == 0,"file: child name");
    check(std::abs(child->localTranslation().y - real(5)) < real(1e-9),"file: child translation");
    check(child->localEulerValid(),"file: child euler ledger");
    check(std::abs(child->localEuler().x - real(10)) < real(1e-6),"file: child euler value");

    Mesh    mesh    =   child->mesh();
    check(mesh != nullptr,"file: child mesh");
    if (mesh == nullptr)
        return;

    FEGeometry* geometry    =   mesh->geometry();
    check(geometry != nullptr,"file: mesh geometry");
    if (geometry != nullptr)
    {
        auto*   sphere  =   dynamic_cast<FEGeometrySphere*>(geometry);
        check(sphere != nullptr,"file: geometry class");
        if (sphere != nullptr)
        {
            check(std::abs(sphere->param().radius - 2.5f) < 1e-6f,"file: geometry radius");
            check(sphere->param().widthSegments == 16,"file: geometry widthSegments");
        }
    }
    check(!mesh->buffers().empty(),"file: mesh rebuilt buffers");
    if (!mesh->buffers().empty())
        check(mesh->buffers()[0].length() == srcPosBytes,"file: vertex bytes match");
    check(mesh->primitives().size() == src._mesh->primitives().size(),"file: primitive count");
}

/// ==================== 内存往返 ====================
static  void    testMemoryRoundTrip(FEContext& ctx)
{
    SceneData   src =   makeScene(ctx);

    Buffer  buffer  =   new FEBuffer(ctx);
    buffer->cInfo()._buffer.resize(4u << 20);

    FEWriterMemory  writer(ctx,buffer);
    FEFileFormat    fmt =   makeFormat();
    auto    writerFmt   =   FEFileFormatHelper::queryWriter(ctx,fmt);
    check(writerFmt != nullptr,"memory: query writer");
    if (writerFmt == nullptr)
        return;
    check(writerFmt->writeBuffer({src._root.get()},writer),"memory: write buffer");
    const   uint64  written =   writer.tell();
    check(written > 0 && written < (4u << 20),"memory: buffer size");
    buffer->cInfo()._buffer.resize(size_t(written));

    auto    readerFmt   =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(readerFmt != nullptr,"memory: query reader");
    if (readerFmt == nullptr)
        return;
    Objects loaded  =   readerFmt->readBuffers({buffer});
    check(loaded.size() == 1,"memory: entry count");
    if (loaded.size() != 1)
        return;
    Node    root    =   Node(const_cast<FENode*>(loaded[0]->cast<FENode>()));
    check(root != nullptr && root->children().size() == 1,"memory: tree rebuilt");
}

/// ==================== 显式顶点缓冲 + 索引图元往返 ====================
static  void    testExplicitMeshRoundTrip(FEContext& ctx)
{
    namespace   fs  =   std::filesystem;
    const   fs::path    path    =   fs::temp_directory_path() / "fe_test_scene_mesh.mxml";

    Node    node    =   new FENode(ctx);
    node->setName("tri_node");

    Mesh    mesh    =   new FEMesh(ctx);
    float   vertices[9] =   {0.0f,0.0f,0.0f, 1.0f,0.0f,0.0f, 0.0f,1.0f,0.0f};
    uint8s  posBytes(sizeof(vertices));
    memcpy(posBytes.data(),vertices,sizeof(vertices));
    mesh->getOrCreate(FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT)).setBuffer(std::move(posBytes));

    Primitive   tri =   new FEDrawElementUint16(ctx);
    tri->setPrimitive(PRI_TRIANGLES);
    auto*   triElems    =   dynamic_cast<FEDrawElementUint16*>(tri.get());
    check(triElems != nullptr,"mesh: source primitive type");
    if (triElems == nullptr)
        return;
    triElems->index()   =   {0,1,2};
    Primitives  primitives;
    primitives.push_back(tri);
    mesh->setPrimitives(primitives);
    node->setMesh(mesh.get());

    FEFileFormat    fmt =   makeFormat();
    auto    writer  =   FEFileFormatHelper::queryWriter(ctx,fmt);
    check(writer != nullptr,"mesh: query writer");
    if (writer == nullptr)
        return;
    check(writer->writeFile({node.get()},path.string()),"mesh: write xml");

    std::string     text;
    {
        std::ifstream   stream(path,std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());
    }
    check(contains(text,"<buffers>"),"mesh text: buffers section");
    check(contains(text,"encoding=\"f32\""),"mesh text: encoding name");
    check(contains(text,"<primitives>"),"mesh text: primitives section");
    check(contains(text,"<index>"),"mesh text: index text");

    auto    reader  =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(reader != nullptr,"mesh: query reader");
    if (reader == nullptr)
        return;
    Objects loaded  =   reader->readFiles({path.string()});
    check(loaded.size() == 1,"mesh: entry count");
    if (loaded.size() != 1)
        return;
    Node    root    =   Node(const_cast<FENode*>(loaded[0]->cast<FENode>()));
    check(root != nullptr && root->mesh() != nullptr,"mesh: mesh restored");
    if (root == nullptr || root->mesh() == nullptr)
        return;

    Mesh    dst =   root->mesh();
    check(dst->geometry() == nullptr,"mesh: no geometry");
    check(dst->buffers().size() == 1,"mesh: buffer count");
    if (!dst->buffers().empty())
        check(dst->buffers()[0].length() == sizeof(vertices),"mesh: buffer bytes");
    check(dst->primitives().size() == 1,"mesh: primitive count");
    if (!dst->primitives().empty())
    {
        auto*   elems   =   dynamic_cast<FEDrawElementUint16*>(const_cast<FEPrimitive*>(dst->primitives()[0].get()));
        check(elems != nullptr,"mesh: primitive type");
        if (elems != nullptr)
        {
            check(elems->index().size() == 3,"mesh: index count");
            check(elems->index().size() == 3
                &&elems->index()[0] == 0 && elems->index()[1] == 1 && elems->index()[2] == 2,
                "mesh: index values");
            check(elems->primitive() == PRI_TRIANGLES,"mesh: topology");
        }
    }
}

int     main(int argc,char** argv)
{
    UNUSED(argc,argv);
    setvbuf(stdout,nullptr,_IONBF,0);

    FEContext&  ctx =   FEContext::instance();

    printf("=== test.xml.scene: plain-text scene round-trip ===\n");
    testFileRoundTrip(ctx);
    testMemoryRoundTrip(ctx);
    testExplicitMeshRoundTrip(ctx);
    printf("=== %d passed, %d failed ===\n",g_pass,g_fail);

    return  g_fail == 0 ? 0 : 1;
}
