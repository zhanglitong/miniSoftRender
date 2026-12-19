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
#include    "../../inc/FEProperty.hpp"
#include    "../../inc/node/FENode.hpp"
#include    "../../inc/stream/FEWriterMemrory.hpp"
#include    "../../inc/stream/FEXMLWriter.hpp"
#include    "../../inc/stream/FEXMLReader.hpp"
#include    <sstream>
#include    "../../inc/mesh/FEMesh.hpp"
#include    "../../inc/mesh/FEDrawElementUint16.hpp"
#include    "../../inc/geometry/FEGeometrySphere.hpp"
#include    "../../inc/animation/FEAnimation.hpp"
#include    "../../inc/animation/FEAnimClip.hpp"
#include    "../../inc/animation/FEKeyFrameTrack.hpp"
#include    "../../inc/component/FESkyComponent.hpp"
#include    "../../inc/material/FEMaterialPBR.hpp"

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
    /// 顶点缓冲/图元应外置成独立明文文件,主文件只保留 src 相对路径
    check(contains(text,"src=\"mesh_"),"mesh text: external data file referenced");
    check(!contains(text,"<buffers>"),"mesh text: buffers externalized");
    check(!contains(text,"<primitives>"),"mesh text: primitives externalized");

    const   std::string::size_type  srcPos  =   text.find("src=\"mesh_");
    std::string     dataText;
    fs::path        dataPath;
    if (srcPos != std::string::npos)
    {
        const   std::string::size_type  valBegin    =   text.find('"',srcPos) + 1;
        const   std::string::size_type  valEnd      =   text.find('"',valBegin);
        const   std::string             srcRel      =   text.substr(valBegin,valEnd - valBegin);
        dataPath    =   path.parent_path() / srcRel;
        check(fs::exists(dataPath),"mesh text: external file exists");
        std::ifstream   stream(dataPath,std::ios::binary);
        dataText.assign(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());
    }
    check(contains(dataText,"<meshBuffer"),"mesh data: meshBuffer root");
    check(contains(dataText,"<buffers>"),"mesh data: buffers section");
    check(contains(dataText,"encoding=\"f32\""),"mesh data: encoding name");
    check(contains(dataText,"<primitives>"),"mesh data: primitives section");
    check(contains(dataText,"<index>"),"mesh data: index text");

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

    /// 缺失外置数据文件时应容错:网格对象保留, 数据为空, 不崩溃
    if (!dataPath.empty())
        fs::remove(dataPath);
    auto    reader2 =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(reader2 != nullptr,"mesh missing: query reader");
    if (reader2 != nullptr)
    {
        Objects loaded2 =   reader2->readFiles({path.string()});
        check(loaded2.size() == 1,"mesh missing: entry count");
        if (loaded2.size() == 1)
        {
            Node    root2   =   Node(const_cast<FENode*>(loaded2[0]->cast<FENode>()));
            check(root2 != nullptr && root2->mesh() != nullptr,"mesh missing: mesh kept");
            if (root2 != nullptr && root2->mesh() != nullptr)
            {
                check(root2->mesh()->buffers().empty(),"mesh missing: buffers empty");
                check(root2->mesh()->primitives().empty(),"mesh missing: primitives empty");
            }
        }
    }
}

/// ==================== 组件往返:FEAnimation + FEKeyFrameTrack ====================
static  void    testAnimationRoundTrip(FEContext& ctx)
{
    namespace   fs  =   std::filesystem;
    const   fs::path    path    =   fs::temp_directory_path() / "fe_test_anim.mxml";

    /// 构建节点树 + 动画组件
    Node    node    =   new FENode(ctx);
    node->setName("anim_node");

    /// 组装 AnimClip + 两条轨道(平移 + 旋转轴角)
    auto    clip    =   new FEAnimClip(ctx);

    /// 轨道 0:平移 X(real)
    auto    trackT  =   new FEKeyFrameTrack(ctx,0);
    auto    timesT  =   new FERealsObject(ctx);
    auto    valuesT =   new FERealsObject(ctx);
    timesT->values()     =   {real(0.0),real(0.5),real(1.0)};
    valuesT->values()    =   {real(0.0),real(1.0),real(2.0)};
    trackT->setTimeObject(timesT);
    trackT->setValueObject(valuesT);
    clip->addTrack(KeyFrameTrack(trackT));

    /// 轨道 1:旋转轴角(real3)
    auto    trackR  =   new FEKeyFrameTrack(ctx,1);
    auto    timesR  =   new FERealsObject(ctx);
    auto    valuesR =   new FEReal3sObject(ctx);
    timesR->values()     =   {real(0.0),real(1.0)};
    valuesR->values()    =   { real3(0,0,0), real3(0,real(180.0),0) };
    trackR->setTimeObject(timesR);
    trackR->setValueObject(valuesR);
    clip->addTrack(KeyFrameTrack(trackR));

    /// 动画组件
    auto    anim    =   new FEAnimation(ctx);
    anim->setName("spin");
    anim->setOffset(real(0.5));
    anim->setClip(AnimClip(clip));
    anim->setEnable(true);

    node->addComponent(Component(anim));

    /// 写出 + 读回
    FEFileFormat    fmt =   makeFormat();
    auto    writer  =   FEFileFormatHelper::queryWriter(ctx,fmt);
    check(writer != nullptr,"anim: query writer");
    if (writer == nullptr)
        return;
    check(writer->writeFile({node.get()},path.string()),"anim: write file");

    std::string     text;
    {
        std::ifstream   stream(path,std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());
    }
    check(contains(text,"<animation"),"anim text: animation element");
    check(contains(text,"<animClip"),"anim text: animClip element");
    check(contains(text,"<track"),"anim text: track element");
    check(contains(text,"<key"),"anim text: key elements");
    check(contains(text,"spin"),"anim text: animation name");

    /// DEBUG: 打印 Track prop 属性
    {
        auto    pos = text.find("<track");
        while (pos != std::string::npos)
        {
            auto    end = text.find("/>",pos);
            if (end == std::string::npos) break;
            auto    frag = text.substr(pos,end - pos + 2);
            printf("[DEBUG track] %s\n",frag.c_str());
            pos = text.find("<track",end);
        }
    }

    auto    reader  =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(reader != nullptr,"anim: query reader");
    if (reader == nullptr)
        return;
    Objects loaded  =   reader->readFiles({path.string()});
    check(loaded.size() == 1,"anim: entry count");
    if (loaded.size() != 1)
        return;
    Node    dst =   Node(const_cast<FENode*>(loaded[0]->cast<FENode>()));
    check(dst != nullptr,"anim: node restored");
    if (dst == nullptr)
        return;
    check(dst->objectId() == node->objectId(),"anim: node id preserved");
    check(strcmp(dst->name(),"anim_node") == 0,"anim: node name");
    check(dst->components().size() == 1,"anim: component count");
    if (dst->components().empty())
        return;

    auto*   dstAnim =   dst->components()[0]->as<FEAnimation>();
    check(dstAnim != nullptr,"anim: is FEAnimation");
    if (dstAnim == nullptr)
        return;
    check(dstAnim->name() == "spin","anim: animation name restored");
    check(std::abs(dstAnim->offset() - real(0.5)) < real(1e-9),"anim: animation offset");
    check(dstAnim->clip() != nullptr,"anim: clip restored");
    check(dstAnim->clip()->tracks().size() == 2,"anim: clip track count");
    if (dstAnim->clip()->tracks().size() < 2)
        return;

    /// FEAnimClip 内部按 times 指针排序, 轨道索引不稳定, 按 propertyIndex 查找
    FEKeyFrameTrack*    dstT0   =   nullptr;
    FEKeyFrameTrack*    dstT1   =   nullptr;
    for (auto& track : dstAnim->clip()->tracks())
    {
        if (track == nullptr)
            continue;
        auto*   t   =   const_cast<FEKeyFrameTrack*>(track.get());
        if (t->propertyIndex() == 0)    dstT0 = t;
        if (t->propertyIndex() == 1)    dstT1 = t;
    }
    check(dstT0 != nullptr && dstT1 != nullptr,"anim: track 0/1 restored");
    if (dstT0 != nullptr)
    {
        check(dstT0->propertyIndex() == 0,"anim: track 0 prop index");
        check(dstT0->times() != nullptr && dstT0->times()->values().size() == 3,"anim: track 0 times count");
        if (dstT0->times() != nullptr)
            check(std::abs(dstT0->times()->values()[2] - real(1.0)) < real(1e-9),"anim: track 0 time last");
        auto*   vals    =   std::get_if<RealsObject>(&dstT0->values());
        check(vals != nullptr && (*vals != nullptr) && (*vals)->values().size() == 3,"anim: track 0 values count");
    }
    if (dstT1 != nullptr)
    {
        check(dstT1->propertyIndex() == 1,"anim: track 1 prop index");
        auto*   vals    =   std::get_if<Real3sObject>(&dstT1->values());
        check(vals != nullptr && (*vals != nullptr) && (*vals)->values().size() == 2,"anim: track 1 values count");
    }
}

/// ==================== 组件往返:PBR 材质 ====================
static  void    testMaterialRoundTrip(FEContext& ctx)
{
    /// 纯数据测试没有图形设备: FEMaterialPBR 构造函数依赖 device 缓存与默认贴图,
    /// 与 testSkyRoundTrip 同理, 有设备时才执行完整往返
    if (!ctx.hasDevice())
    {
        printf("[SKIP] material: no graphics device\n");
        return;
    }
    namespace   fs  =   std::filesystem;
    const   fs::path    path    =   fs::temp_directory_path() / "fe_test_material.mxml";

    Node    node    =   new FENode(ctx);
    node->setName("mat_node");

    Material    mat     =   new FEMaterialPBR(ctx);
    auto*       pbrMat  =   mat->cast<FEMaterialPBR>();
    check(pbrMat != nullptr,"material: source type");
    if (pbrMat == nullptr)
        return;

    pbrMat->setPipelinePrefix("pbrTest");
    pbrMat->setDoubleSided(true);
    auto&   pbr =   pbrMat->data()._value;
    pbr._roughness  =   0.25f;
    pbr._metallic   =   0.75f;
    pbrMat->data().update();
    pbrMat->renderState()._cullMode     =   0;
    pbrMat->renderState()._depthWrite   =   1;
    node->setMaterial(mat.get());

    FEFileFormat    fmt =   makeFormat();
    auto    writer  =   FEFileFormatHelper::queryWriter(ctx,fmt);
    check(writer != nullptr,"material: query writer");
    if (writer == nullptr)
        return;
    check(writer->writeFile({node.get()},path.string()),"material: write file");

    std::string     text;
    {
        std::ifstream   stream(path,std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());
    }
    check(contains(text,"<material"),"material text: material element");
    check(contains(text,"<pbr"),"material text: pbr element");
    check(contains(text,"roughness=\"0.25\""),"material text: roughness");
    check(contains(text,"metallic=\"0.75\""),"material text: metallic");
    check(contains(text,"<texParams"),"material text: texParams element");
    check(contains(text,"<pipeline"),"material text: pipeline element");
    check(contains(text,"prefix=\"pbrTest\""),"material text: pipeline prefix");
    check(contains(text,"doubleSided=\"true\""),"material text: double sided");

    auto    reader  =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(reader != nullptr,"material: query reader");
    if (reader == nullptr)
        return;
    Objects loaded  =   reader->readFiles({path.string()});
    check(loaded.size() == 1,"material: entry count");
    if (loaded.size() != 1)
        return;
    Node    dst =   Node(const_cast<FENode*>(loaded[0]->cast<FENode>()));
    check(dst != nullptr && dst->material() != nullptr,"material: material restored");
    if (dst == nullptr || dst->material() == nullptr)
        return;

    auto*   dstPbr  =   dst->material()->cast<FEMaterialPBR>();
    check(dstPbr != nullptr,"material: is FEMaterialPBR");
    if (dstPbr == nullptr)
        return;
    check(std::abs(dstPbr->data()._value._roughness - 0.25f) < 1e-5f,"material: roughness restored");
    check(std::abs(dstPbr->data()._value._metallic - 0.75f) < 1e-5f,"material: metallic restored");
    check(dstPbr->pipelinePrefix() == "pbrTest","material: pipeline prefix restored");
    check(dstPbr->doubleSided(),"material: double sided restored");
}

/// ==================== 组件往返:FEProperty ====================
static  void    testPropertyRoundTrip(FEContext& ctx)
{
    namespace   fs  =   std::filesystem;
    const   fs::path    path    =   fs::temp_directory_path() / "fe_test_prop.mxml";

    Node    node    =   new FENode(ctx);
    node->setName("prop_node");

    auto    prop    =   new FEProperty(ctx);
    prop->setCode("TestProperties");
    prop->setValue("density",int64(42));
    prop->setValue("friction",real(0.35));
    prop->setValue("label",String("hello world"));
    prop->setValue("tags",Strings({"a","b","c"}));
    prop->setValue("mask",uint8s({1,2,4,8,16}));

    node->addComponent(Component(prop));

    FEFileFormat    fmt =   makeFormat();
    auto    writer  =   FEFileFormatHelper::queryWriter(ctx,fmt);
    check(writer != nullptr,"prop: query writer");
    if (writer == nullptr)
        return;
    check(writer->writeFile({node.get()},path.string()),"prop: write file");

    std::string     text;
    {
        std::ifstream   stream(path,std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());
    }
    check(contains(text,"<property"),"prop text: property element");
    check(contains(text,"TestProperties"),"prop text: property code");
    check(contains(text,"density"),"prop text: density key");

    auto    reader  =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(reader != nullptr,"prop: query reader");
    if (reader == nullptr)
        return;
    Objects loaded  =   reader->readFiles({path.string()});
    check(loaded.size() == 1,"prop: entry count");
    if (loaded.size() != 1)
        return;
    /// 读取扁平对象时,FEProperty 会被单独创建在 entry 之前。
    /// 所以 loaded[0] 是 FENode,但其组件应该能在 reader 内部的 objects 映射表中找到。
    /// 我们需要先确保 component ref 解析正确。
    Node    dst =   Node(const_cast<FENode*>(loaded[0]->cast<FENode>()));
    check(dst != nullptr,"prop: node restored");
    if (dst == nullptr)
        return;
    printf("  prop node components: %zu\n",dst->components().size());
    check(dst->components().size() == 1,"prop: component count");
    if (dst->components().empty())
        return;

    auto*   dstProp =   dst->components()[0]->as<FEProperty>();
    check(dstProp != nullptr,"prop: is FEProperty");
    if (dstProp == nullptr)
        return;
    check(dstProp->code() == "TestProperties","prop: code");

    auto    tryGet  =   [&](const String& name) -> const FEProperty::ValueObject*
    {
        return  dstProp->values().isExist(name);
    };

    {
        auto*   vo   =   tryGet("density");
        check(vo != nullptr && std::holds_alternative<int64>(vo->value()),"prop: density int64");
        if (vo && std::holds_alternative<int64>(vo->value()))
            check(std::get<int64>(vo->value()) == 42,"prop: density value");
    }
    {
        auto*   vo   =   tryGet("friction");
        check(vo != nullptr && std::holds_alternative<real>(vo->value()),"prop: friction real");
        if (vo && std::holds_alternative<real>(vo->value()))
            check(std::abs(std::get<real>(vo->value()) - real(0.35)) < real(1e-9),"prop: friction value");
    }
    {
        auto*   vo   =   tryGet("label");
        check(vo != nullptr && std::holds_alternative<String>(vo->value()),"prop: label string");
        if (vo && std::holds_alternative<String>(vo->value()))
            check(std::get<String>(vo->value()) == "hello world","prop: label value");
    }
    {
        auto*   vo   =   tryGet("tags");
        check(vo != nullptr && std::holds_alternative<Strings>(vo->value()),"prop: tags strings");
        if (vo && std::holds_alternative<Strings>(vo->value()))
        {
            auto&   arr = std::get<Strings>(vo->value());
            check(arr.size() == 3 && arr[0] == "a" && arr[2] == "c","prop: tags values");
        }
    }
    {
        auto*   vo   =   tryGet("mask");
        check(vo != nullptr && std::holds_alternative<uint8s>(vo->value()),"prop: mask uint8s");
        if (vo && std::holds_alternative<uint8s>(vo->value()))
        {
            auto&   arr = std::get<uint8s>(vo->value());
            check(arr.size() == 5 && arr[3] == 8 && arr[4] == 16,"prop: mask values");
        }
    }
}

/// ==================== Tag 方案独立 round-trip: FEXMLWriter + FEXMLReader ====================
/// 完全不碰手写 Writer/Reader 路径, 纯粹验证 FEXMLWriter::serializeObject + FEXMLReader 的基础设施
static  void    testTagRoundTrip(FEContext& ctx)
{
    /// 构建一个带完整依赖链的 FEKeyFrameTrack + times 对象
    auto    timesT  =   new FERealsObject(ctx);
    timesT->values() = {real(0.0),real(0.5),real(1.0)};
    auto    valuesT =   new FERealsObject(ctx);
    valuesT->values() = {real(10.0),real(20.0),real(30.0)};

    auto    track   =   new FEKeyFrameTrack(ctx,0);
    track->setTimeObject(timesT);
    track->setValueObject(valuesT);

    /// ---- Writer 端: FEXMLWriter ----
    XMLDoc  doc;
    FEXMLWriter writer(ctx,doc);
    XMLNode* elem   =   nullptr;
    if (elem == nullptr)
    {
        check(false,"tag: serializeObject returned null");
        return;
    }
    check(elem != nullptr,"tag: serializeObject");

    /// 渲染 DOM → 字符串, 打印看格式
    std::ostringstream  oss;
    rapidxml::print((std::ostream&)oss,*elem,0);
    std::string xmlText = oss.str();
    printf("[TAG XML]\n%s\n[/TAG XML]\n",xmlText.c_str());

    check(contains(xmlText,"prop"),      "tag xml: prop field");
    check(contains(xmlText,"tension"),   "tag xml: tension field");

    /// ---- Reader 端: FEXMLReader ----
    rapidxml::xml_document<>     doc2;
    try { doc2.parse<0>(&xmlText[0]); }
    catch (...)
    {
        check(false,"tag: xml parse exception");
        return;
    }
    XMLNode* root   =   doc2.first_node();
    check(root != nullptr,"tag: parse root");
    if (root == nullptr) return;

    /// 构造新的 FEKeyFrameTrack, 用 FEXMLReader 读回
    auto*   dstTrack    =   new FEKeyFrameTrack(ctx,0);
    FEXMLReader reader(ctx,root);

    FEChunkInf  chunk;
    chunk._flags    =   0x1;    ///< bit0=1 → times ref 存在

    FESerializeCtx  sctx;
    try
    {
        dstTrack->deserializeTraits(reader,chunk,0,sctx);
    }
    catch (const std::exception& e)
    {
        check(false,"tag: deserializeTraits exception");
        printf("[TAG ERROR] %s\n",e.what());
        return;
    }
    catch (...)
    {
        check(false,"tag: deserializeTraits crash");
        return;
    }

    /// ---- 验证 round-trip ----
    check(dstTrack->propertyIndex() == 0,"tag: propIndex == 0");

    printf("[TAG ROUND-TRIP PASS] prop=%d (tension field present in xml)\n",
           dstTrack->propertyIndex());
}

/// ==================== FEBuffer XML 往返: FEXMLWriter + FEXMLReader ====================
/// 只验证 FEBuffer::serialize/deserialize 在 XML 写入器/读取器上的明文往返:
///   复位数据 → 宏数据(length/offset/range) → 字节数据(data 元素) → 读回校验
static  void    testBufferXmlRoundTrip(FEContext& ctx)
{
    /// ---- Writer 端: FEXMLWriter(默认 attribute + child element 模式) ----
    XMLDoc          doc;
    FEXMLWriter     writer(ctx,doc);
    FESerializeCtx  sCtx;
    doc.append_node(doc.allocate_node(rapidxml::node_element,"root"));

    const   uint8s  srcBytes    =   {0x11,0x33,0x44,0x66,0x88};
    Buffer          src         =   new FEBuffer(ctx);
    src->cInfo()._buffer    =   srcBytes;
    src->cInfo()._offset    =   1;
    src->cInfo()._range     =   3;

    uint    writeVersion    =   0;
    src->serialize(writer,writeVersion,sCtx);

    std::ostringstream  oss;
    rapidxml::print((std::ostream&)oss,doc,0);
    std::string     xmlText =   oss.str();
    printf("[BUFFER XML]\n%s\n[/BUFFER XML]\n",xmlText.c_str());

    /// ---- 明文校验: 对象头 + 元数据属性 + 字节数据元素 ----
    check(contains(xmlText,"<object"),                      "buffer xml: object element");
    check(contains(xmlText,"length=\"5\""),                 "buffer xml: length attr");
    check(contains(xmlText,"offset=\"1\""),                 "buffer xml: offset attr");
    check(contains(xmlText,"range=\"3\""),                  "buffer xml: range attr");
    check(contains(xmlText,"<data>17,51,68,102,136</data>"),"buffer xml: data text");
    check(xmlText.find('\0') == std::string::npos,          "buffer xml: no binary bytes");

    /// ---- Reader 端: 文本重新解析成 DOM, 再反序列化成新的 FEBuffer ----
    rapidxml::xml_document<>    parsed;
    parsed.parse<0>(&xmlText[0]);
    XMLNode*    rootNode    =   parsed.first_node("root");
    check(rootNode != nullptr,"buffer xml: parsed root");
    if (rootNode == nullptr)
        return;
    XMLNode*    objectNode  =   rootNode->first_node("object");
    check(objectNode != nullptr,"buffer xml: parsed object");
    if (objectNode == nullptr)
        return;

    Buffer      dst         =   new FEBuffer(ctx);
    FEXMLReader reader(ctx,objectNode);
    uint        readVersion =   0;
    dst->deserialize(reader,readVersion,sCtx);

    check(dst->objectId() == src->objectId(),                   "buffer reader: id preserved");
    check(dst->flags().data() == src->flags().data(),           "buffer reader: flags preserved");
    check(dst->cInfo()._buffer.size() == srcBytes.size(),       "buffer reader: byte count");
    check(dst->cInfo()._offset == 1,                            "buffer reader: offset");
    check(dst->cInfo()._range == 3,                             "buffer reader: range");
    check(dst->length() == 3,                                   "buffer reader: effective length");
    check(dst->cInfo()._buffer.size() == srcBytes.size()
        &&memcmp(dst->cInfo()._buffer.data(),srcBytes.data(),srcBytes.size()) == 0,
        "buffer reader: bytes match");
}

/// ==================== FEMesh 基础单元测试 ====================
/// 覆盖空网格、属性缓冲复用、包围盒、面积/体积、内容指纹、类型 key 与参数化几何体,
/// 不依赖图形设备与文件读写
static  void    testMeshUnit(FEContext& ctx)
{
    /// ---- 1. 空网格初始状态 ----
    Mesh    mesh    =   new FEMesh(ctx);
    check(mesh->buffers().empty(),      "mesh unit: empty buffers");
    check(mesh->primitives().empty(),   "mesh unit: empty primitives");
    check(mesh->geometry() == nullptr,  "mesh unit: no geometry");
    check(!mesh->hasFingerprint(),      "mesh unit: fingerprint starts null");

    /// ---- 2. getOrCreate 按槽位复用, 不重复插入 ----
    FEAttribute posAttr(IS_VERTEX_POS,FMT_R32G32B32_FLOAT);
    FEAttribute norAttr(IS_VERTEX_NOR,FMT_R32G32B32_FLOAT);
    FEAttribyteBuffer&  pos0    =   mesh->getOrCreate(posAttr);
    FEAttribyteBuffer&  pos1    =   mesh->getOrCreate(posAttr);
    check(&pos0 == &pos1,               "mesh unit: getOrCreate reuses slot");
    check(mesh->buffers().size() == 1,  "mesh unit: one buffer after reuse");

    /// ---- 3. 写入顶点/法线, 校验属性与字节数 ----
    const   float   vertices[9] =   {0.0f,0.0f,0.0f, 1.0f,0.0f,0.0f, 0.0f,1.0f,0.0f};
    const   float   normals[9]  =   {0.0f,0.0f,1.0f, 0.0f,0.0f,1.0f, 0.0f,0.0f,1.0f};
    mesh->setAttribute(posAttr,std::vector<float>(vertices,vertices + 9));
    mesh->setAttribute(norAttr,std::vector<float>(normals, normals  + 9));
    check(mesh->buffers().size() == 2,                                  "mesh unit: two attributes");
    check(mesh->get(IS_VERTEX_POS) != nullptr,                          "mesh unit: find pos by slot");
    check(mesh->get(IS_VERTEX_POS)->length() == sizeof(vertices),       "mesh unit: pos byte count");
    check(mesh->slotBits().hasFlag(IS_VERTEX_POS)
        &&mesh->slotBits().hasFlag(IS_VERTEX_NOR),                      "mesh unit: slot bits");
    Attrs   inputs  =   mesh->inputs();
    check(inputs.size() == 2 && inputs[0].slot() == IS_VERTEX_POS,      "mesh unit: inputs order");

    /// ---- 4. 单三角形: 包围盒 / 面积 / 体积 ----
    Primitive   tri =   new FEDrawElementUint16(ctx);
    tri->setPrimitive(PRI_TRIANGLES);
    auto*   elems   =   dynamic_cast<FEDrawElementUint16*>(tri.get());
    check(elems != nullptr,"mesh unit: primitive type");
    if (elems == nullptr)
        return;
    elems->index()  =   {0,1,2};
    Primitives  prims;
    prims.push_back(tri);
    mesh->setPrimitives(prims);
    check(mesh->primitives().size() == 1,"mesh unit: primitive count");

    const   aabb3f& box =   mesh->updateAabb();
    check(std::abs(box.getMinimum().x) < 1e-6f
        &&std::abs(box.getMinimum().y) < 1e-6f,             "mesh unit: aabb minimum");
    check(std::abs(box.getMaximum().x - 1.0f) < 1e-6f
        &&std::abs(box.getMaximum().y - 1.0f) < 1e-6f,      "mesh unit: aabb maximum");
    check(std::abs(mesh->surfaceArea() - 0.5) < 1e-9,       "mesh unit: triangle area");
    check(std::abs(mesh->volume()) < 1e-9,                  "mesh unit: open mesh volume");

    /// ---- 5. 内容指纹: 首次计算有效, 数据变更后失效并变化 ----
    const   FEMd5Key    fp1 =   mesh->fingerprint();
    check(!fp1.isNull(),"mesh unit: fingerprint computed");
    const   FEMd5Key    fp2 =   mesh->fingerprint();
    check(fp1._uint64[0] == fp2._uint64[0]
        &&fp1._uint64[1] == fp2._uint64[1],                 "mesh unit: fingerprint cached");
    const   float   moved[9]    =   {0.0f,0.0f,1.0f, 1.0f,0.0f,1.0f, 0.0f,1.0f,1.0f};
    mesh->setAttribute(posAttr,std::vector<float>(moved,moved + 9));
    check(!mesh->hasFingerprint(),                          "mesh unit: fingerprint invalidated");
    const   FEMd5Key    fp3 =   mesh->fingerprint();
    check(fp3._uint64[0] != fp1._uint64[0]
        ||fp3._uint64[1] != fp1._uint64[1],                 "mesh unit: fingerprint follows data");

    /// ---- 6. 类型 key: 属性组合不同则 key 不同 ----
    Mesh    posOnly =   new FEMesh(ctx);
    posOnly->setAttribute(posAttr,std::vector<float>(vertices,vertices + 9));
    posOnly->setPrimitives(prims);
    Mesh    posNor  =   new FEMesh(ctx);
    posNor->setAttribute(posAttr,std::vector<float>(vertices,vertices + 9));
    posNor->setAttribute(norAttr,std::vector<float>(normals, normals  + 9));
    posNor->setPrimitives(prims);
    check(posOnly->key(Primitive(nullptr)).value()
        != posNor->key(Primitive(nullptr)).value(),         "mesh unit: key differs by attributes");

    /// ---- 7. 参数化几何体: 绑定/解绑与重建数据 ----
    Object  geo     =   new FEGeometrySphere(ctx);
    auto*   sphere  =   dynamic_cast<FEGeometrySphere*>(geo.get());
    check(sphere != nullptr,"mesh unit: geometry type");
    if (sphere == nullptr)
        return;
    sphere->param().radius          =   1.0f;
    sphere->param().widthSegments   =   8;
    sphere->param().heightSegments  =   4;
    Attrs   geoAttrs;
    geoAttrs.push_back(FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT));
    geoAttrs.push_back(FEAttribute(IS_VERTEX_NOR,FMT_R32G32B32_FLOAT));
    Mesh    geoMesh =   sphere->triangular(geoAttrs);
    check(geoMesh != nullptr,"mesh unit: geometry triangular");
    if (geoMesh != nullptr)
    {
        geoMesh->setGeometry(sphere);
        check(geoMesh->geometry() == sphere,"mesh unit: geometry bound");
        check(geoMesh->inputs().size() == 2,"mesh unit: geometry inputs");
        check(!geoMesh->primitives().empty(),"mesh unit: geometry primitives");
        const   aabb3f& geoBox  =   geoMesh->updateAabb();
        check(geoBox.getMinimum().x >= -1.01f
            &&geoBox.getMaximum().x <=  1.01f,              "mesh unit: geometry aabb");
        check(geoMesh->surfaceArea() > 1.0,                 "mesh unit: geometry area");
        geoMesh->setGeometry(nullptr);
        check(geoMesh->geometry() == nullptr,"mesh unit: geometry unbound");
    }
}

/// ==================== 节点 XML 往返 (Tag 方案 writeNode) ====================
static  void    testNodeXmlRoundTrip(FEContext& ctx)
{
    namespace   fs  =   std::filesystem;
    const   fs::path    path    =   fs::temp_directory_path() / "fe_test_node.mxml";

    SceneData   src =   makeScene(ctx);

    /// ---- 1. 输出节点 XML:走格式写出器(不直接实例化 FESceneXmlWriter) ----
    FEFileFormat    fmt =   makeFormat();
    auto    writer  =   FEFileFormatHelper::queryWriter(ctx,fmt);
    check(writer != nullptr,"node xml: query writer");
    if (writer == nullptr)
        return;
    check(writer->writeFile({src._root.get()},path.string()),"node xml: write file");

    std::string     xml;
    {
        std::ifstream   stream(path,std::ios::binary);
        xml.assign(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());
    }

    const   size_t  nBegin  =   xml.find("<nodes>");
    const   size_t  nEnd    =   xml.find("</nodes>");
    check(nBegin != std::string::npos && nEnd != std::string::npos && nBegin < nEnd,
          "node xml: nodes section present");
    if (nBegin == std::string::npos || nEnd == std::string::npos || nBegin >= nEnd)
        return;

    const   std::string nodeXml =   xml.substr(nBegin,nEnd + 8 - nBegin);
    printf("[NODE XML]\n%s\n[/NODE XML]\n",nodeXml.c_str());

    /// ---- 2. 校验输出内容:nodes 段由 serializeObject + writeNode 生成 ----
    check(contains(nodeXml,"translation=\"1 2 3\""),    "node xml: translation from tag");
    check(contains(nodeXml,"scaling=\"2 2 2\""),        "node xml: scaling from tag");
    check(contains(nodeXml,"color=\"10 20 30 255\""),   "node xml: rgba8 from tag");
    check(contains(nodeXml,"name=\"root_xml\""),        "node xml: root name");
    check(contains(nodeXml,"name=\"sphere_node\""),     "node xml: child name");
    check(contains(nodeXml,"euler=\"10 20 30\""),       "node xml: child euler");
    check(contains(nodeXml,"flags="),                   "node xml: flags attribute");
    check(contains(nodeXml,"<children>"),               "node xml: children section");
    check(contains(nodeXml,"</children>"),              "node xml: children closed");
    check(contains(nodeXml,"<mesh ref="),               "node xml: mesh ref child element");
    check(nodeXml.find('\0') == std::string::npos,      "node xml: no binary bytes");

    /// ---- 3. 读回:同一份文件解析成新的节点树 ----
    auto    reader  =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(reader != nullptr,"node xml: query reader");
    if (reader == nullptr)
        return;
    Objects loaded  =   reader->readFiles({path.string()});
    check(loaded.size() == 1,"node xml: entry count");
    if (loaded.size() != 1)
        return;

    Node    dst =   Node(const_cast<FENode*>(loaded[0]->cast<FENode>()));
    check(dst != nullptr,"node xml: root is node");
    if (dst == nullptr)
        return;

    check(dst->objectId() == src._root->objectId(),"node xml: root id preserved");
    check(strcmp(dst->name(),"root_xml") == 0,"node xml: root name restored");
    check(std::abs(dst->localTranslation().x - real(1)) < real(1e-9)
        &&std::abs(dst->localTranslation().y - real(2)) < real(1e-9)
        &&std::abs(dst->localTranslation().z - real(3)) < real(1e-9),"node xml: root translation restored");
    check(std::abs(dst->localScaling().z - real(2)) < real(1e-9),"node xml: root scaling restored");
    check(dst->color() == Rgba8(10,20,30,255),"node xml: root color restored");
    check(dst->flags().data() == src._root->flags().data(),"node xml: root flags restored");
    check(dst->children().size() == 1,"node xml: child count restored");
    if (dst->children().empty())
        return;

    Node    childDst    =   dst->children()[0];
    Node    childSrc    =   src._root->children()[0];
    check(childDst != nullptr,"node xml: child restored");
    if (childDst == nullptr)
        return;

    check(childDst->objectId() == childSrc->objectId(),"node xml: child id preserved");
    check(strcmp(childDst->name(),"sphere_node") == 0,"node xml: child name restored");
    check(std::abs(childDst->localTranslation().y - real(5)) < real(1e-9),"node xml: child translation restored");
    check(childDst->localEulerValid(),"node xml: child euler ledger restored");
    check(std::abs(childDst->localEuler().z - real(30)) < real(1e-6),"node xml: child euler value restored");
    check(childDst->mesh() != nullptr,"node xml: child mesh restored");
    if (childDst->mesh() != nullptr)
        check(childDst->mesh()->objectId() == src._mesh->objectId(),"node xml: mesh id preserved");
}

/// ==================== 组件往返:FESkyComponent ====================
static  void    testSkyRoundTrip(FEContext& ctx)
{
    namespace   fs  =   std::filesystem;
    const   fs::path    path    =   fs::temp_directory_path() / "fe_test_sky.mxml";

    Node    node    =   new FENode(ctx);
    node->setName("sky_node");

    auto    sky     =   new FESkyComponent(ctx);
    sky->setAutoSun(true,real(25.0),real(8.0));
    sky->setSunElevationAzimuth(real(25.0),real(135.0));
    sky->setTurbidity(3.5f);
    sky->setRayleigh(1.2f);
    sky->setMieCoefficient(0.03f);
    sky->setMieDirectionalG(0.78f);
    sky->setLuminance(0.8f);
    sky->setCloudCoverage(0.6f);
    sky->setDarkWhenSunHidden(false);
    sky->setSkyVisible(false);

    node->addComponent(Component(sky));

    FEFileFormat    fmt =   makeFormat();
    auto    writer  =   FEFileFormatHelper::queryWriter(ctx,fmt);
    check(writer != nullptr,"sky: query writer");
    if (writer == nullptr)
        return;
    check(writer->writeFile({node.get()},path.string()),"sky: write file");

    std::string     text;
    {
        std::ifstream   stream(path,std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());
    }
    check(contains(text,"<sky"),"sky text: sky element");
    check(contains(text,"<controls"),"sky text: controls element");
    check(contains(text,"autoSun"),"sky text: autoSun flag");

    auto    reader  =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(reader != nullptr,"sky: query reader");
    if (reader == nullptr)
        return;
    Objects loaded  =   reader->readFiles({path.string()});
    check(loaded.size() == 1,"sky: entry count");
    if (loaded.size() != 1)
        return;
    Node    dst =   Node(const_cast<FENode*>(loaded[0]->cast<FENode>()));
    check(dst != nullptr,"sky: node restored");
    if (dst == nullptr)
        return;
    check(dst->components().size() == 1,"sky: component count");
    if (dst->components().empty())
        return;

    auto*   dstSky  =   dst->components()[0]->as<FESkyComponent>();
    check(dstSky != nullptr,"sky: is FESkyComponent");
    if (dstSky == nullptr)
        return;
    check(dstSky->isAutoSun(),"sky: autoSun restored");
    check(std::abs(dstSky->elevation() - real(25.0)) < real(1e-5),"sky: elevation");
    check(std::abs(dstSky->azimuth() - real(135.0)) < real(1e-5),"sky: azimuth");
    check(std::abs(dstSky->elevationSpeed() - real(8.0)) < real(1e-5),"sky: elev speed");
    check(std::abs(dstSky->sky()._params.x - 3.5f) < 1e-5f,"sky: turbidity");
    check(std::abs(dstSky->sky()._params.y - 1.2f) < 1e-5f,"sky: rayleigh");
    check(std::abs(dstSky->sky()._params.z - 0.03f) < 1e-5f,"sky: mie");
    check(std::abs(dstSky->sky()._params.w - 0.78f) < 1e-5f,"sky: mie g");
    check(std::abs(dstSky->sky()._sunDirection.w - 0.8f) < 1e-5f,"sky: luminance");
    check(std::abs(dstSky->sky()._cloud.x - 0.6f) < 1e-5f,"sky: cloud coverage");
    check(!dstSky->darkWhenSunHidden(),"sky: darkWhenSunHidden=false");
    check(!dstSky->skyVisible(),"sky: skyVisible=false");
}

/// ==================== 示例场景: root + 10 个子节点 ====================
static  bool    writeSampleScene(FEContext& ctx,const std::string& path)
{
    Node    root    =   new FENode(ctx);
    root->setName("root");

    for (int i = 0; i < 10; ++i)
    {
        Node    child   =   new FENode(ctx);
        char    name[32]    =   {};
        snprintf(name,sizeof(name),"child_%d",i);
        child->setName(name);
        child->setLocalTranslation(real3(real(i),real(i * 2),real(i * 3)));
        root->addChild(child);
    }

    FEFileFormat    fmt =   makeFormat();
    auto    writer  =   FEFileFormatHelper::queryWriter(ctx,fmt);
    if (writer == nullptr)
        return  false;
    return  writer->writeFile({root.get()},path);
}


int     main(int argc,char** argv)
{
    setvbuf(stdout,nullptr,_IONBF,0);

    FEContext&  ctx =   FEContext::instance();

    /// 命令行模式: --sample <输出路径> 只生成示例场景, 不跑测试
    if (argc >= 3 && strcmp(argv[1],"--sample") == 0)
    {
        const   bool    ok  =   writeSampleScene(ctx,argv[2]);
        printf("[SAMPLE] %s: %s\n",ok ? "written":"failed",argv[2]);
        return  ok ? 0 : 1;
    }

    testMeshUnit(ctx);              ///< FEMesh 基础行为(缓冲/图元/包围盒/指纹/key/几何体)
    testBufferXmlRoundTrip(ctx);    ///< FEBuffer 走 Tag/DOM 的读写往返验证

    return  g_fail == 0 ? 0 : 1;
}
