#include    <cstdio>
#include    <cstring>
#include    <cmath>
#include    <filesystem>
#include    <functional>
#include    <map>
#include    <string>
#include    <vector>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/FEFileFormatHelper.hpp"
#include    "../../inc/FEAppHelper.hpp"
#include    "../../inc/graphic/FEScene.h"
#include    "../../inc/stream/FEWriterMemrory.hpp"
#include    "../../inc/mesh/FEMesh.hpp"
#include    "../../inc/mesh/FEDrawElementUint16.hpp"
#include    "../../inc/node/FENode.hpp"
#include    "../../inc/node/FESkin.hpp"
#include    "../../inc/animation/FEAnimation.hpp"
#include    "../../inc/material/FEMaterialPBR.hpp"
/// tiny_gltf 的实现由 Reader 头文件开启,必须放在 Writer 之前
#include    "../../inc/fileFormat/model/gltf/FEFormatGLTFReader.hpp"
#include    "../../inc/fileFormat/model/gltf/FEFormatGLTFWriter.hpp"

using   namespace   FE;

/// 注册渲染后端插件,材质创建需要显卡资源
USING_PLUGIN(rs_vulkan);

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
    bool    almostEqual(double a,double b,double eps = 1e-5)
    {
        return  std::fabs(a - b) <= eps;
    }
};

/// ==================== 测试场景 ====================
static  Node    buildScene(FEContext& ctx)
{
    /// 单个三角形网格:位置/法线/UV0 + uint16 索引
    Mesh    mesh    =   new FEMesh(ctx);
    mesh->setAttribute<float>({IS_VERTEX_POS,FMT_R32G32B32_FLOAT},
        {0,0,0, 1,0,0, 0,1,0});
    mesh->setAttribute<float>({IS_VERTEX_NOR,FMT_R32G32B32_FLOAT},
        {0,0,1, 0,0,1, 0,0,1});
    mesh->setAttribute<float>({IS_VERTEX_TEXCOORD0,FMT_R32G32_FLOAT},
        {0,0, 1,0, 0,1});

    auto    pri =   new FEDrawElementUint16(ctx);
    pri->index()    =   uint16s{0,1,2};
    Primitives  primitives;
    primitives.emplace_back(pri);
    mesh->setPrimitives(primitives);
    mesh->updateAabb();

    Node    root    =   new FENode(ctx);
    root->setName("root");
    root->setLocalTranslation(real3(1,2,3));
    root->setLocalScaling(real3(2,2,2));
    /// 绕 Y 轴 90 度,四元数顺序为 (w,x,y,z)
    root->setLocalRotation(quatr(0.7071067811865476,0.0,0.7071067811865476,0.0));

    Node    child   =   new FENode(ctx);
    child->setName("triangle");
    child->setLocalTranslation(real3(4,5,6));
    child->setMesh(mesh.get());
    root->addChild(child);

    return  root;
}
static  FEFileFormat   makeFormat(size_t index)
{
    /// 使用 writer 注册的格式描述符,registry 以 desc[version](ext) 组装 key 查询
    const   auto    formats =   FEFormatGLTFWriter::formatList();
    return  formats[index];
}
/// ==================== 带 PBR 材质的场景(需要引擎) ====================
static  Node    buildMaterialScene(FEContext& ctx)
{
    Mesh    mesh    =   new FEMesh(ctx);
    mesh->setAttribute<float>({IS_VERTEX_POS,FMT_R32G32B32_FLOAT},
        {0,0,0, 1,0,0, 0,1,0});
    mesh->setAttribute<float>({IS_VERTEX_NOR,FMT_R32G32B32_FLOAT},
        {0,0,1, 0,0,1, 0,0,1});
    mesh->setAttribute<float>({IS_VERTEX_TEXCOORD0,FMT_R32G32_FLOAT},
        {0,0, 1,0, 0,1});

    auto    pri =   new FEDrawElementUint16(ctx);
    pri->index()    =   uint16s{0,1,2};
    Primitives  primitives;
    primitives.emplace_back(pri);
    mesh->setPrimitives(primitives);
    mesh->updateAabb();

    /// PBR 材质:基色/金属度/粗糙度 + 4 个 KHR 扩展
    Material    material    =   new FEMaterialPBR(ctx);
    auto&       pbr         =   material->as<FEMaterialPBR>()->data()._value;
    pbr._diffuse    =   float4(0.8f,0.25f,0.1f,1.0f);
    pbr._emissive   =   float4(0.1f,0.2f,0.3f,0.0f);
    pbr._metallic   =   0.4f;
    pbr._roughness  =   0.6f;
    material->as<FEMaterialPBR>()->data().update();

    auto    pbrMat  =   material->as<FEMaterialPBR>();
    pbrMat->setClearcoat(0.5f,0.2f);
    pbrMat->setTransmission(0.75f);
    pbrMat->setVolume(0.3f,float3(0.9f,0.5f,0.4f),2.0f);
    pbrMat->setIridescence(0.6f,1.4f,120.0f,450.0f);

    Node    root    =   new FENode(ctx);
    root->setName("scene_root");
    root->setLocalTranslation(real3(1,2,3));

    Node    child   =   new FENode(ctx);
    child->setName("triangle_mat");
    child->setLocalTranslation(real3(4,5,6));
    child->setLocalScaling(real3(2,2,2));
    child->setMesh(mesh.get());
    child->setMaterial(material.get());
    root->addChild(child);

    return  root;
}
/// ==================== 关键帧动画场景 ====================
static  Node    buildAnimationScene(FEContext& ctx)
{
    Node    root    =   new FENode(ctx);
    root->setName("animation_root");
    root->setLocalTranslation(real3(7,8,9));
    root->setLocalScaling(real3(1.5f,1.6f,1.7f));

    Animation   animation   =   new FEAnimation(ctx);
    animation->setName("ClipA");
    AnimClip    clip        =   new FEAnimClip(ctx);
    animation->setClip(clip);
    root->addComponent(animation.get());

    KeyFrameTrack   translation =   new FEKeyFrameTrack(ctx,PROP_TRANSFORM_XYZ);
    translation->setTimeObject(new FERealsObject(ctx));
    translation->setValueObject(new FEReal3sObject(ctx));
    translation->addKeyFrame(0.0,real3(0,1,2));
    translation->addKeyFrame(1.0,real3(3,4,5));
    translation->addKeyFrame(2.0,real3(6,7,8));
    clip->addTrack(translation);

    KeyFrameTrack   scale   =   new FEKeyFrameTrack(ctx,PROP_SCALE_XYZ);
    scale->setTimeObject(new FERealsObject(ctx));
    scale->setValueObject(new FEReal3sObject(ctx));
    scale->_type    =   FEKeyFrameTrack::IT_Constant;
    scale->addKeyFrame(0.0,real3(1,2,3));
    scale->addKeyFrame(1.0,real3(2,3,4));
    clip->addTrack(scale);

    KeyFrameTrack   rotation    =   new FEKeyFrameTrack(ctx,PROP_ROTATE_XYZ);
    rotation->setTimeObject(new FERealsObject(ctx));
    rotation->setValueObject(new FEReal3sObject(ctx));
    rotation->addKeyFrame(0.0,real3(0,0,0));
    rotation->addKeyFrame(2.0,real3(0,0,720));
    clip->addTrack(rotation);

    /// 第二个同名动画组件:只驱动 X 轴位移,起始于第 3 秒。
    /// 导出时必须与 XYZ 位移合并成一个通道,且 0~2 秒不被该组件拖到末帧。
    Animation   second  =   new FEAnimation(ctx);
    second->setName("ClipA");
    second->setOffset(3.0);
    AnimClip    clipB    =   new FEAnimClip(ctx);
    second->setClip(clipB);
    root->addComponent(second.get());
    KeyFrameTrack   axisX   =   new FEKeyFrameTrack(ctx,PROP_TRANSFORM_X);
    axisX->setTimeObject(new FERealsObject(ctx));
    axisX->setValueObject(new FERealsObject(ctx));
    axisX->addKeyFrame(0.0,real(10));
    axisX->addKeyFrame(1.0,real(20));
    clipB->addTrack(axisX);

    Node    quatNode    =   new FENode(ctx);
    quatNode->setName("quaternion_child");
    quatNode->setLocalTranslation(real3(1,2,3));
    root->addChild(quatNode);
    Animation   quatAnim    =   new FEAnimation(ctx);
    quatAnim->setName("ClipB");
    AnimClip    quatClip    =   new FEAnimClip(ctx);
    quatAnim->setClip(quatClip);
    quatNode->addComponent(quatAnim.get());
    KeyFrameTrack   quatTrack   =   new FEKeyFrameTrack(ctx,PROP_QUAT);
    quatTrack->setTimeObject(new FERealsObject(ctx));
    quatTrack->setValueObject(new FEQuatfsObject(ctx));
    quatTrack->addKeyFrame(0.0,quatf(1,0,0,0));
    quatTrack->addKeyFrame(1.0,quatf(glm::radians(float3(0,0,90))));
    quatClip->addTrack(quatTrack);

    Animation   bezierAnim  =   new FEAnimation(ctx);
    bezierAnim->setName("ClipBezier");
    AnimClip    bezierClip  =   new FEAnimClip(ctx);
    bezierAnim->setClip(bezierClip);
    root->addComponent(bezierAnim.get());
    KeyFrameTrack   bezierTrack =   new FEKeyFrameTrack(ctx,PROP_TRANSFORM_Y);
    bezierTrack->setTimeObject(new FERealsObject(ctx));
    bezierTrack->setValueObject(new FERealsObject(ctx));
    bezierTrack->_type  =   FEKeyFrameTrack::IT_Bezier;
    bezierTrack->addKeyFrame(0.0,real(0));
    bezierTrack->addKeyFrame(1.0,real(10));
    bezierClip->addTrack(bezierTrack);

    return  root;
}
/// ==================== accessor 数据定位 ====================
static  const   uint8*  accessorData(const tinygltf::Model& model,const tinygltf::Accessor& accessor)
{
    const   auto&   view    =   model.bufferViews[size_t(accessor.bufferView)];
    const   auto&   buffer  =   model.buffers[size_t(view.buffer)];
    return  buffer.data.data() + size_t(view.byteOffset) + size_t(accessor.byteOffset);
}
static  bool    loadASCII(tinygltf::Model& model,const String& json)
{
    tinygltf::TinyGLTF  loader;
    std::string         err;
    std::string         warn;
    bool    ok  =   loader.LoadASCIIFromString(&model,&err,&warn,json.c_str(),
                        unsigned(json.size()),"");
    if (!ok)
        printf("       tinygltf error: %s\n",err.c_str());
    return  ok;
}
/// ==================== 内存写出并校验结构 ====================
static  void    testMemory(FEContext& ctx)
{
    Node    root    =   buildScene(ctx);
    Buffer  buffer  =   new FEBuffer(ctx);
    buffer->cInfo()._buffer.resize(1024 * 1024);

    auto    writer  =   FEFileFormatHelper::queryWriter(ctx,makeFormat(0));
    check(writer != nullptr,"memory: query gltf writer");
    if (writer == nullptr)
        return;

    FEWriterMemory  stream(ctx,buffer);
    check(writer->writeBuffer({root.get()},stream),"memory: write buffer");
    const   uint64  written =   stream.tell();
    check(written > 0,"memory: bytes written");
    buffer->cInfo()._buffer.resize(size_t(written));

    const   String  json    =   String((const char*)buffer->data(),size_t(written));
    /// 文本 glTF 应包含节点名与二进制数据内嵌的 data URI
    check(json.find("\"root\"") != String::npos,"memory: node name in json");
    check(json.find("data:application/octet-stream;base64") != String::npos,"memory: embedded binary");

    tinygltf::Model model;
    check(loadASCII(model,json),"memory: parse ascii");
    check(model.nodes.size() == 2,"memory: node count");
    if (model.nodes.size() != 2)
        return;
    check(model.scenes.size() == 1 && model.scenes[0].nodes.size() == 1,"memory: scene roots");
    check(model.defaultScene == 0,"memory: default scene");
    if (model.scenes.empty() || model.scenes[0].nodes.empty())
        return;

    const   auto&   rootNode    =   model.nodes[size_t(model.scenes[0].nodes[0])];
    check(rootNode.name == "root","memory: root name");
    check(rootNode.translation.size() == 3
        && almostEqual(rootNode.translation[0],1) && almostEqual(rootNode.translation[1],2) && almostEqual(rootNode.translation[2],3),
        "memory: root translation");
    check(rootNode.rotation.size() == 4
        && almostEqual(rootNode.rotation[0],0) && almostEqual(rootNode.rotation[1],0.7071067811865476)
        && almostEqual(rootNode.rotation[2],0) && almostEqual(rootNode.rotation[3],0.7071067811865476),
        "memory: root rotation (x,y,z,w)");
    check(rootNode.scale.size() == 3
        && almostEqual(rootNode.scale[0],2) && almostEqual(rootNode.scale[1],2) && almostEqual(rootNode.scale[2],2),
        "memory: root scale");
    check(rootNode.children.size() == 1,"memory: root children");
    check(rootNode.mesh == -1,"memory: root has no mesh");
    if (rootNode.children.size() != 1)
        return;

    const   auto&   childNode   =   model.nodes[size_t(rootNode.children[0])];
    check(childNode.name == "triangle","memory: child name");
    check(childNode.translation.size() == 3
        && almostEqual(childNode.translation[0],4) && almostEqual(childNode.translation[1],5) && almostEqual(childNode.translation[2],6),
        "memory: child translation");
    check(childNode.rotation.empty() && childNode.scale.empty(),"memory: default trs omitted");
    check(childNode.mesh >= 0,"memory: child mesh index");
    if (childNode.mesh < 0)
        return;

    const   auto&   mesh    =   model.meshes[size_t(childNode.mesh)];
    check(mesh.primitives.size() == 1,"memory: primitive count");
    if (mesh.primitives.size() != 1)
        return;
    const   auto&   pri     =   mesh.primitives[0];
    check(pri.attributes.size() == 3,"memory: attribute count");
    check(pri.attributes.count("POSITION") == 1
        && pri.attributes.count("NORMAL") == 1
        && pri.attributes.count("TEXCOORD_0") == 1,"memory: attribute semantics");
    check(pri.mode == TINYGLTF_MODE_TRIANGLES,"memory: primitive mode");
    check(pri.indices >= 0,"memory: indices accessor");
    if (pri.attributes.count("POSITION") == 0 || pri.indices < 0)
        return;

    const   auto&   pos     =   model.accessors[size_t(pri.attributes.at("POSITION"))];
    check(pos.count == 3,"memory: position count");
    check(pos.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT
        && pos.type == TINYGLTF_TYPE_VEC3,"memory: position format");
    check(pos.minValues.size() == 3
        && almostEqual(pos.minValues[0],0) && almostEqual(pos.minValues[1],0) && almostEqual(pos.minValues[2],0),
        "memory: position min");
    check(pos.maxValues.size() == 3
        && almostEqual(pos.maxValues[0],1) && almostEqual(pos.maxValues[1],1) && almostEqual(pos.maxValues[2],0),
        "memory: position max");

    const   float*  posData =   (const float*)accessorData(model,pos);
    check(almostEqual(posData[0],0) && almostEqual(posData[1],0) && almostEqual(posData[2],0)
        && almostEqual(posData[3],1) && almostEqual(posData[4],0) && almostEqual(posData[5],0)
        && almostEqual(posData[6],0) && almostEqual(posData[7],1) && almostEqual(posData[8],0),
        "memory: position data");

    const   auto&   idx     =   model.accessors[size_t(pri.indices)];
    check(idx.count == 3 && idx.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT,
        "memory: index format");
    const   uint16* idxData =   (const uint16*)accessorData(model,idx);
    check(idxData[0] == 0 && idxData[1] == 1 && idxData[2] == 2,"memory: index data");
}
/// ==================== 文件往返 ====================
static  void    testFile(FEContext& ctx)
{
    namespace   fs  =   std::filesystem;
    const   fs::path    textPath    =   fs::temp_directory_path() / "fe_test_scene.gltf";
    const   fs::path    binPath     =   fs::temp_directory_path() / "fe_test_scene.glb";

    Node    root    =   buildScene(ctx);

    /// .gltf 文本
    auto    writer  =   FEFileFormatHelper::queryWriter(ctx,makeFormat(0));
    check(writer != nullptr,"file: query gltf writer");
    if (writer != nullptr)
    {
        check(writer->writeFile({root.get()},textPath.string()),"file: write gltf");
        check(fs::exists(textPath) && fs::file_size(textPath) > 0,"file: gltf exists");
        printf("       .gltf size = %llu bytes\n",(unsigned long long)fs::file_size(textPath));

        tinygltf::Model     model;
        tinygltf::TinyGLTF  loader;
        std::string         err;
        std::string         warn;
        bool    ok  =   loader.LoadASCIIFromFile(&model,&err,&warn,textPath.string());
        if (!ok)
            printf("       tinygltf error: %s\n",err.c_str());
        check(ok,"file: parse gltf");
        check(model.nodes.size() == 2,"file: gltf node count");
        if (model.nodes.size() == 2 && !model.meshes.empty() && !model.meshes[0].primitives.empty())
            check(model.meshes[0].primitives[0].attributes.size() == 3,"file: gltf attributes");
        fs::remove(textPath);
    }

    /// .glb 二进制
    writer  =   FEFileFormatHelper::queryWriter(ctx,makeFormat(1));
    check(writer != nullptr,"file: query glb writer");
    if (writer != nullptr)
    {
        check(writer->writeFile({root.get()},binPath.string()),"file: write glb");
        check(fs::exists(binPath) && fs::file_size(binPath) > 0,"file: glb exists");
        printf("       .glb size = %llu bytes\n",(unsigned long long)fs::file_size(binPath));

        tinygltf::Model     model;
        tinygltf::TinyGLTF  loader;
        std::string         err;
        std::string         warn;
        bool    ok  =   loader.LoadBinaryFromFile(&model,&err,&warn,binPath.string());
        if (!ok)
            printf("       tinygltf error: %s\n",err.c_str());
        check(ok,"file: parse glb");
        check(model.nodes.size() == 2,"file: glb node count");
        check(!model.buffers.empty() && !model.buffers[0].data.empty(),"file: glb binary data");
        fs::remove(binPath);
    }
}

/// ==================== 关键帧动画导出结构 ====================
static  void    collectNodes(const Node& node,Nodes& out);
static  int     animationIndex(const tinygltf::Model& model,const String& name)
{
    for (size_t i = 0; i < model.animations.size(); ++i)
    {
        if (model.animations[i].name == name)
            return  int(i);
    }
    return  -1;
}
static  const tinygltf::AnimationChannel* findChannel(const tinygltf::Animation& animation
                                                     ,int node,const char* path)
{
    for (auto& channel : animation.channels)
    {
        if (channel.target_node == node && channel.target_path == path)
            return  &channel;
    }
    return  nullptr;
}
static  bool    readVec(const tinygltf::Model& model,int accessorIndex,size_t index,double* out)
{
    if (accessorIndex < 0 || size_t(accessorIndex) >= model.accessors.size())
        return  false;
    const   auto&   accessor    =   model.accessors[size_t(accessorIndex)];
    if (index >= accessor.count || accessor.bufferView < 0)
        return  false;
    const   float*  data    =   (const float*)accessorData(model,accessor);
    const   int     components  =   accessor.type == TINYGLTF_TYPE_VEC4 ? 4
                                :   accessor.type == TINYGLTF_TYPE_VEC3 ? 3 : 1;
    for (int c = 0; c < components; ++c)
        out[c]  =   data[index * size_t(components) + size_t(c)];
    return  true;
}
static  void    testAnimation(FEContext& ctx)
{
    Node    root    =   buildAnimationScene(ctx);
    auto    writer  =   FEFileFormatHelper::queryWriter(ctx,makeFormat(0));
    check(writer != nullptr,"anim: query writer");
    if (writer == nullptr)
        return;

    Buffer  memory  =   new FEBuffer(ctx);
    memory->cInfo()._buffer.resize(4 * 1024 * 1024);
    FEWriterMemory  stream(ctx,memory);
    check(writer->writeBuffer({root.get()},stream),"anim: write memory");
    const   uint64  written =   stream.tell();
    memory->cInfo()._buffer.resize(size_t(written));
    const   String  json    =   String((const char*)memory->data(),size_t(written));

    tinygltf::Model model;
    check(loadASCII(model,json),"anim: parse ascii");
    check(model.nodes.size() == 2,"anim: node count");
    check(model.animations.size() == 3,"anim: three clips");
    const   int clipA   =   animationIndex(model,"ClipA");
    const   int clipB   =   animationIndex(model,"ClipB");
    check(clipA >= 0 && clipB >= 0,"anim: clip names");
    if (clipA < 0 || clipB < 0 || model.nodes.size() != 2)
        return;

    const   auto&   a   =   model.animations[size_t(clipA)];
    const   auto&   b   =   model.animations[size_t(clipB)];
    int rootIndex   =   -1;
    int quatIndex   =   -1;
    for (size_t i = 0; i < model.nodes.size(); ++i)
    {
        if (model.nodes[i].name == "animation_root")
            rootIndex   =   int(i);
        else if (model.nodes[i].name == "quaternion_child")
            quatIndex   =   int(i);
    }
    check(rootIndex >= 0 && quatIndex >= 0,"anim: animated node indices");
    if (rootIndex < 0 || quatIndex < 0)
        return;
    check(a.channels.size() == 3 && a.samplers.size() == 3,"anim: ClipA channel count");
    check(b.channels.size() == 1 && b.samplers.size() == 1,"anim: ClipB channel count");
    check(a.channels.size() == 3,"anim: no duplicate node targets");

    const   auto*   translation =   findChannel(a,rootIndex,"translation");
    const   auto*   rotation    =   findChannel(a,rootIndex,"rotation");
    const   auto*   scale       =   findChannel(a,rootIndex,"scale");
    check(translation != nullptr && rotation != nullptr && scale != nullptr,
        "anim: translation rotation scale channels");
    check(findChannel(b,quatIndex,"rotation") != nullptr,"anim: quaternion node channel");
    if (translation == nullptr || rotation == nullptr || scale == nullptr)
        return;

    const   auto&   tSampler    =   a.samplers[size_t(translation->sampler)];
    const   auto&   rSampler    =   a.samplers[size_t(rotation->sampler)];
    const   auto&   sSampler    =   a.samplers[size_t(scale->sampler)];
    check(tSampler.interpolation == "LINEAR","anim: linear translation");
    check(sSampler.interpolation == "STEP","anim: constant scale -> STEP");
    check(rSampler.interpolation == "LINEAR","anim: sampled rotation linear");

    const   auto&   tInput  =   model.accessors[size_t(tSampler.input)];
    const   auto&   tOutput =   model.accessors[size_t(tSampler.output)];
    check(tInput.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT
        && tInput.type == TINYGLTF_TYPE_SCALAR && !tInput.minValues.empty()
        && !tInput.maxValues.empty(),"anim: time accessor format and range");
    check(tInput.minValues[0] == 0.0 && almostEqual(tInput.maxValues[0],4.0),
        "anim: merged timeline includes offset");
    check(tOutput.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT
        && tOutput.type == TINYGLTF_TYPE_VEC3 && tOutput.count == tInput.count,
        "anim: translation output format");
    const   float*  times   =   (const float*)accessorData(model,tInput);
    bool    strictlyIncreasing  =   true;
    bool    nonNegative =   true;
    for (size_t i = 0; i < tInput.count; ++i)
    {
        nonNegative &=  times[i] >= 0.0f;
        if (i > 0)
            strictlyIncreasing  &=  times[i] > times[i - 1];
    }
    check(strictlyIncreasing && nonNegative,"anim: time values valid");

    double  v[4]    =   {};
    check(readVec(model,tSampler.output,0,v)
        && almostEqual(v[0],0) && almostEqual(v[1],1) && almostEqual(v[2],2),
        "anim: translation first frame");
    const   size_t  at3 =   size_t(std::lower_bound(times,times + tInput.count,3.0f) - times);
    check(at3 < tInput.count && times[at3] == 3.0f
        && readVec(model,tSampler.output,at3,v)
        && almostEqual(v[0],10) && almostEqual(v[1],7) && almostEqual(v[2],8),
        "anim: second clip starts at global time 3");
    const   size_t  at4 =   size_t(std::lower_bound(times,times + tInput.count,4.0f) - times);
    const   bool    read4   =   at4 < tInput.count && times[at4] == 4.0f
                            && readVec(model,tSampler.output,at4,v);
    check(read4 && almostEqual(v[0],20),"anim: second clip X at global time 4");

    const   auto&   rInput  =   model.accessors[size_t(rSampler.input)];
    const   auto&   rOutput =   model.accessors[size_t(rSampler.output)];
    check(rOutput.type == TINYGLTF_TYPE_VEC4 && rOutput.count == rInput.count,
        "anim: rotation output vec4");
    check(rInput.count > 24,"anim: multi-turn rotation densely sampled");
    const   float*  rTimes  =   (const float*)accessorData(model,rInput);
    const   float*  rValues =   (const float*)accessorData(model,rOutput);
    size_t  midIndex    =   0;
    for (size_t i = 0; i < rInput.count; ++i)
    {
        if (rTimes[i] <= 1.0f)
            midIndex    =   i;
    }
    const   double  midAngle    =   2.0 * std::acos(std::clamp(double(rValues[midIndex * 4 + 3]),-1.0,1.0))
                                    * 180.0 / 3.14159265358979323846;
    check(almostEqual(midAngle,360.0,3.0),"anim: 720 degree rotation at midpoint");
    check(readVec(model,sSampler.output,0,v)
        && almostEqual(v[0],1) && almostEqual(v[1],2) && almostEqual(v[2],3)
        && readVec(model,sSampler.output,1,v)
        && almostEqual(v[0],2) && almostEqual(v[1],3) && almostEqual(v[2],4),
        "anim: STEP values at keyframes");

    const   auto*   qChannel    =   findChannel(b,quatIndex,"rotation");
    check(qChannel != nullptr,"anim: quaternion channel exists");
    if (qChannel != nullptr)
    {
        const   auto&   qSampler    =   b.samplers[size_t(qChannel->sampler)];
        const   auto&   qOutput     =   model.accessors[size_t(qSampler.output)];
        check(qOutput.type == TINYGLTF_TYPE_VEC4 && qOutput.count == 2,
            "anim: pure quaternion keeps two keys");
        check(readVec(model,qSampler.output,1,v)
            && almostEqual(v[2],0.70710678,1e-4) && almostEqual(v[3],0.70710678,1e-4),
            "anim: quaternion xyzw order");
    }

    const   int bezierIndex =   animationIndex(model,"ClipBezier");
    check(bezierIndex >= 0,"anim: bezier clip name");
    if (bezierIndex >= 0)
    {
        const   auto&   bezierAnimation =   model.animations[size_t(bezierIndex)];
        const   auto*   bezierChannel   =   findChannel(bezierAnimation,rootIndex,"translation");
        check(bezierChannel != nullptr,"anim: bezier translation channel");
        if (bezierChannel != nullptr)
        {
            const   auto&   sampler =   bezierAnimation.samplers[size_t(bezierChannel->sampler)];
            const   auto&   input   =   model.accessors[size_t(sampler.input)];
            check(sampler.interpolation == "LINEAR" && input.count > 2,
                "anim: bezier adaptively sampled");
            const   float*  bezierTimes =   (const float*)accessorData(model,input);
            const   float*  values  =   (const float*)accessorData(model,
                                            model.accessors[size_t(sampler.output)]);
            size_t  middle  =   0;
            for (size_t i = 0; i < input.count; ++i)
            {
                if (bezierTimes[i] <= 0.5f)
                    middle  =   i;
            }
            /// 默认 tension=0.4,t=0.25 时曲线值约为 2.631
            size_t  quarter =   0;
            for (size_t i = 0; i < input.count; ++i)
            {
                if (bezierTimes[i] <= 0.25f)
                    quarter =   i;
            }
            check(middle > 0 && almostEqual(values[middle * 3 + 1],5.0,0.05),
                "anim: bezier midpoint value");
            check(quarter > 0 && almostEqual(values[quarter * 3 + 1],2.631,0.05),
                "anim: bezier curve preserved");
        }
    }

    /// GLB 路径同样必须保留动画 JSON 与二进制 accessor
    namespace   fs  =   std::filesystem;
    const   fs::path    glbPath =   fs::temp_directory_path() / "fe_test_animation.glb";
    auto    glbWriter   =   FEFileFormatHelper::queryWriter(ctx,makeFormat(1));
    check(glbWriter != nullptr && glbWriter->writeFile({root.get()},glbPath.string()),
        "anim: write glb");
    if (const char* dir = std::getenv("FE_GLTF_VALIDATE_DIR"); dir != nullptr && *dir)
    {
        std::error_code ec;
        fs::create_directories(dir,ec);
        fs::copy_file(glbPath,fs::path(dir) / "animation_trs.glb"
                     ,fs::copy_options::overwrite_existing,ec);
    }
    tinygltf::Model glb;
    tinygltf::TinyGLTF  loader;
    std::string err;
    std::string warn;
    check(loader.LoadBinaryFromFile(&glb,&err,&warn,glbPath.string()),"anim: parse glb");
    check(glb.animations.size() == 3,"anim: glb clips");
    check(glb.accessors.size() >= model.accessors.size(),"anim: glb accessors");

    auto    reader  =   FEFileFormatHelper::queryReader(ctx,makeFormat(1));
    check(reader != nullptr,"anim: query glb reader");
    if (reader != nullptr)
    {
        Objects imported    =   reader->readFiles({glbPath.string()});
        Nodes   importedNodes;
        for (auto& object : imported)
        {
            Node    importedRoot    =   object->cast<FENode>();
            if (importedRoot != nullptr)
                collectNodes(importedRoot,importedNodes);
        }
        Node    importedRoot    =   nullptr;
        for (auto& node : importedNodes)
        {
            if (node->name() == String("animation_root"))
                importedRoot    =   node;
        }
        check(importedRoot != nullptr,"anim: engine reimport root");
        if (importedRoot != nullptr)
        {
            auto    animations  =   importedRoot->objects<FEAnimation>();
            size_t  tracks  =   0;
            Animation importedClipA =   nullptr;
            for (auto& animation : animations)
            {
                if (animation->clip() == nullptr)
                    continue;
                const   String& animName    =   animation->name();
                const   bool    isClipA =   animName == "ClipA"
                                        || (animName.size() > 6
                                            && animName.compare(animName.size() - 6,6,"_ClipA") == 0);
                if (isClipA)
                {
                    tracks  +=  animation->clip()->tracks().size();
                    importedClipA   =   animation;
                }
            }
            check(tracks == 3,"anim: engine reimport merged tracks");
            check(importedClipA != nullptr,"anim: engine reimport ClipA");
            if (importedClipA != nullptr)
            {
                check(importedClipA->update(0.0),"anim: engine sample at 0");
                real3   position    =   importedRoot->localTranslation();
                float3  importedScale   =   importedRoot->localScaling();
                check(almostEqual(position.x,0) && almostEqual(position.y,1)
                    && almostEqual(position.z,2),"anim: engine playback translation at 0");
                check(almostEqual(importedScale.x,1) && almostEqual(importedScale.y,2)
                    && almostEqual(importedScale.z,3),"anim: engine playback scale at 0");
                check(importedClipA->update(4.0),"anim: engine sample at 4");
                position    =   importedRoot->localTranslation();
                check(almostEqual(position.x,20) && almostEqual(position.y,7)
                    && almostEqual(position.z,8),"anim: engine playback translation at 4");
            }
        }
    }
    std::error_code ec;
    fs::remove(glbPath,ec);
}

/// ==================== 引擎回读(材质 + 场景) ====================
static  void    testEngineRoundTrip(FEContext& ctx)
{
    namespace   fs  =   std::filesystem;
    const   fs::path    path    =   fs::temp_directory_path() / "fe_test_engine.gltf";

    Node    root    =   buildMaterialScene(ctx);
    auto    writer  =   FEFileFormatHelper::queryWriter(ctx,makeFormat(0));
    check(writer != nullptr,"engine: query gltf writer");
    if (writer == nullptr)
        return;
    check(writer->writeFile({root.get()},path.string()),"engine: write gltf");

    auto    reader  =   FEFileFormatHelper::queryReader(ctx,makeFormat(0));
    check(reader != nullptr,"engine: query gltf reader");
    if (reader == nullptr)
        return;

    Objects objects =   reader->readFiles({path.string()});
    check(objects.size() == 1,"engine: object count");
    Node    loaded  =   objects.size() == 1 ? objects[0]->cast<FENode>() : nullptr;
    check(loaded != nullptr,"engine: root is node");
    if (loaded != nullptr)
    {
        check(strcmp(loaded->name(),"scene_root") == 0,"engine: root name");
        const   auto    pos =   loaded->localTranslation();
        check(almostEqual(double(pos.x),1) && almostEqual(double(pos.y),2) && almostEqual(double(pos.z),3),
            "engine: root translation");
        check(loaded->material() == nullptr,"engine: root has no material");
        check(loaded->children().size() == 1,"engine: child count");

        if (loaded->children().size() == 1)
        {
            const   Node&   child   =   loaded->children()[0];
            check(strcmp(child->name(),"triangle_mat") == 0,"engine: child name");
            const   auto    cpos    =   child->localTranslation();
            check(almostEqual(double(cpos.x),4) && almostEqual(double(cpos.y),5) && almostEqual(double(cpos.z),6),
                "engine: child translation");
            check(almostEqual(double(child->localScaling().x),2),"engine: child scale");
            check(child->mesh() != nullptr,"engine: child mesh");
            if (child->mesh() != nullptr)
            {
                check(child->mesh()->buffers().size() == 3,"engine: child attributes");
                check(child->mesh()->primitives().size() == 1,"engine: child primitives");
                if (child->mesh()->primitives().size() == 1)
                {
                    auto    pri =   child->mesh()->primitives()[0]->cast<FEDrawElementUint16>();
                    check(pri != nullptr,"engine: index primitive");
                    if (pri != nullptr)
                        check(pri->index().size() == 3,"engine: index count");
                }
            }
            check(child->material() != nullptr,"engine: child material");
            if (child->material() != nullptr)
            {
                auto    pbr =   child->material()->cast<FEMaterialPBR>();
                check(pbr != nullptr,"engine: pbr material");
                if (pbr != nullptr)
                {
                    const   auto&   value   =   pbr->data()._value;
                    const   auto&   ext     =   pbr->texParams()._value;
                    check(almostEqual(double(value._diffuse.x),0.8)
                        && almostEqual(double(value._diffuse.y),0.25)
                        && almostEqual(double(value._diffuse.z),0.1),"engine: base color");
                    check(almostEqual(double(value._metallic),0.4),"engine: metallic");
                    check(almostEqual(double(value._roughness),0.6),"engine: roughness");
                    check(almostEqual(double(value._emissive.x),0.1)
                        && almostEqual(double(value._emissive.z),0.3),"engine: emissive");
                    check(almostEqual(double(ext._clearcoatStrength),0.5)
                        && almostEqual(double(ext._clearcoatRoughness),0.2),"engine: clearcoat ext");
                    check(almostEqual(double(ext._transmissionFactor),0.75),"engine: transmission ext");
                    check(almostEqual(double(ext._volume[0]),0.3)
                        && almostEqual(double(ext._volume[1]),0.9)
                        && almostEqual(double(ext._volume[4]),2.0),"engine: volume ext");
                    check(almostEqual(double(ext._iriFactor),0.6)
                        && almostEqual(double(ext._iriIor),1.4),"engine: iridescence ext");
                }
            }
        }
    }
    fs::remove(path);
}

/// ==================== Soldier.glb 蒙皮组件挂载数量 ====================
static  void    collectNodes(const Node& node,Nodes& out)
{
    if (node == nullptr)
        return;
    out.push_back(node);
    for (auto& child : node->children())
        collectNodes(child,out);
}
static  void    testSkinCount(FEContext& ctx)
{
    const   String  glbFile =   ctx.resourcePath() + "/data/model/Soldier.glb";
    FEFileFormat    fmt(".glb","1.0.0.0","GLTF binary Format!");
    auto    reader  =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(reader != nullptr,"skin: query gltf reader");
    if (reader == nullptr)
        return;

    Objects objects =   reader->readFiles({glbFile});
    check(!objects.empty(),"skin: load Soldier.glb");
    if (objects.empty())
        return;

    Nodes   nodes;
    for (auto& var : objects)
    {
        Node    node    =   var->cast<FENode>();
        if (node != nullptr)
            collectNodes(node,nodes);
    }
    check(!nodes.empty(),"skin: nodes loaded");
    if (nodes.empty())
        return;

    size_t  total   =   0;
    size_t  dup     =   0;
    size_t  skinned =   0;
    size_t  animTotal   =   0;
    size_t  animNodes   =   0;
    size_t  animMax     =   0;
    size_t  emptyClip   =   0;
    std::map<String,size_t> animNames;
    for (auto& node : nodes)
    {
        auto    skins   =   node->objects<FESkin>();
        auto    anims   =   node->objects<FEAnimation>();
        animTotal   +=  anims.size();
        if (!anims.empty())
            ++  animNodes;
        if (anims.size() > animMax)
            animMax =   anims.size();
        for (auto& anim : anims)
        {
            ++  animNames[anim->name()];
            /// 非 TRS 通道应在创建组件前被跳过,不应留下没有轨道的空 clip
            if (anim->clip() == nullptr || anim->clip()->tracks().empty())
                ++  emptyClip;
        }
        total   +=  skins.size();
        const   char*   name    =   node->name() == nullptr ? "" : node->name();
        if (skins.size() > 1)
        {
            ++  dup;
            printf("       duplicate skin on node '%s' (%zu)\n",name,skins.size());
        }
        if (!skins.empty() && node->mesh() != nullptr)
            ++  skinned;
        else if (!skins.empty())
            printf("       skin on mesh-less node '%s'\n",name);
    }
    printf("       nodes = %zu, FESkin = %zu, skinned mesh nodes = %zu, duplicated nodes = %zu\n",
           nodes.size(),total,skinned,dup);
    printf("       FEAnimation = %zu, animated nodes = %zu, max per node = %zu, distinct clip names = %zu\n",
           animTotal,animNodes,animMax,animNames.size());
    for (auto& var : animNames)
        printf("         clip '%s' -> %zu components\n",var.first.c_str(),var.second);
    check(total == 2,"skin: exactly 2 components for Soldier.glb");
    check(dup == 0,"skin: no node holds multiple components");
    check(skinned == 2,"skin: two skinned mesh nodes");
    check(!animNames.empty() && animNames.size() == 4,"anim: four distinct clip names");
    check(animTotal == animNodes * animNames.size(),"anim: one component per node per clip");
    check(emptyClip == 0,"anim: no empty clip component");

    /// 将真实皮肤资产重新导出,并按节点名+路径核对原始动画通道是否全部保留
    auto    writer  =   FEFileFormatHelper::queryWriter(ctx,fmt);
    check(writer != nullptr,"anim: soldier query writer");
    if (writer == nullptr)
        return;
    const   fs::path    output  =   fs::temp_directory_path() / "fe_test_soldier_anim.glb";
    const   fs::path    validationDir   =   []()
    {
        const   char*   dir =   std::getenv("FE_GLTF_VALIDATE_DIR");
        return  dir != nullptr && *dir ? fs::path(dir) : fs::path();
    }();
    if (!validationDir.empty())
    {
        std::error_code ec;
        fs::create_directories(validationDir,ec);
    }
    check(writer->writeFile(objects,output.string()),"anim: soldier write glb");
    if (!validationDir.empty())
    {
        std::error_code ec;
        fs::copy_file(output,validationDir / "soldier_roundtrip.glb"
                     ,fs::copy_options::overwrite_existing,ec);
    }
    tinygltf::Model sourceModel;
    tinygltf::Model exportedModel;
    tinygltf::TinyGLTF  loader;
    std::string err;
    std::string warn;
    check(loader.LoadBinaryFromFile(&sourceModel,&err,&warn,glbFile),"anim: soldier parse source glb");
    check(loader.LoadBinaryFromFile(&exportedModel,&err,&warn,output.string()),
        "anim: soldier parse exported glb");
    check(sourceModel.animations.size() == 4 && exportedModel.animations.size() == 4,
        "anim: soldier clip count preserved");
    if (sourceModel.animations.size() == exportedModel.animations.size())
    {
        size_t  expectedChannels    =   0;
        size_t  matchedChannels     =   0;
        for (size_t i = 0; i < sourceModel.animations.size(); ++i)
        {
            const   auto&   src =   sourceModel.animations[i];
            const   auto&   dst =   exportedModel.animations[i];
            expectedChannels    +=  src.channels.size();
            for (const auto& channel : src.channels)
            {
                if (channel.target_node < 0
                    || size_t(channel.target_node) >= sourceModel.nodes.size())
                    continue;
                const   String& nodeName    =   sourceModel.nodes[size_t(channel.target_node)].name;
                int     dstNode =   -1;
                for (size_t n = 0; n < exportedModel.nodes.size(); ++n)
                {
                    if (exportedModel.nodes[n].name == nodeName)
                    {
                        dstNode =   int(n);
                        break;
                    }
                }
                if (dstNode >= 0 && findChannel(dst,dstNode,channel.target_path.c_str()) != nullptr)
                    ++  matchedChannels;
            }
        }
        check(expectedChannels > 0 && matchedChannels == expectedChannels,
            "anim: soldier all node channels preserved");
        printf("       soldier channels = %zu/%zu\n",matchedChannels,expectedChannels);
    }
    std::error_code ec;
    fs::remove(output,ec);
}

int     main(int argc,char** argv)
{
    UNUSED(argc,argv);
    setvbuf(stdout,nullptr,_IONBF,0);
    FEContext&  ctx =   FEContext::instance();

    printf("=== test.gltf: gltf writer round-trip ===\n");
    testMemory(ctx);
    testFile(ctx);
    testAnimation(ctx);

    /// 材质创建需要显卡资源,因此先创建窗口与场景(不进入渲染循环)
    FEScene*    pScene  =   nullptr;
    FEApp::CreateInfo   info    =   {};
    info._width     =   640;
    info._height    =   480;
    info._appInst   =   GetModuleHandle(nullptr);
    info._notify    =   [&](const FEMessage& msg)
    {
        if (pScene)
            pScene->onMessage(msg);
    };
    App app =   FEAppHelper::create(ctx,info);
    check(app != nullptr,"engine: create app");
    if (app != nullptr)
    {
        ctx.setWindow(app.get());
        ctx.setWorkPath(app->path());
        ctx.setResourcePath(app->path() + "/../");

        Scene   scene   =   new FEScene(ctx);
        pScene          =   scene.get();
        const   bool    setupOk =   scene->setup(app,RS_VULKAN);
        check(setupOk,"engine: scene setup");
        if (setupOk)
        {
            printf("--- engine assets initialized ---\n");
            testEngineRoundTrip(ctx);
            testSkinCount(ctx);
        }
        /// 退出前显式卸载场景:静态析构阶段再销毁场景会访问已释放的全局对象
        scene->destroy();
        scene   =   nullptr;
        pScene  =   nullptr;
        app->destroy();
    }
    pScene  =   nullptr;

    printf("=== %d passed, %d failed ===\n",g_pass,g_fail);

    return  g_fail == 0 ? 0 : 1;
}


