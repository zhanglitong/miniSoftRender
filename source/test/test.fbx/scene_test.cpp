/// FBX 正式场景转换的无外部依赖回归测试。
#include    "../../inc/FEContext.hpp"
#include    "../../inc/animation/FEAnimationHelper.hpp"
#include    "../../inc/fileFormat/model/fbx/FEFormatFBXReader.hpp"
#include    "../../inc/fileFormat/model/fbx/FEFormatFBXWriter.hpp"
#include    "../../inc/mesh/FEDrawElementUint8.hpp"
#include    "../../inc/mesh/FEDrawElementUint16.hpp"
#include    "../../inc/mesh/FEDrawElementUint32.hpp"
#include    "../../inc/stream/FEWriterMemrory.hpp"

#include    <algorithm>
#include    <cctype>
#include    <cmath>
#include    <cstdlib>
#include    <cstdio>
#include    <filesystem>
#include    <functional>
#include    <string>
#include    <unordered_set>
#include    <unordered_map>

using   namespace   FE;

namespace
{
    /// <summary>
    /// 已执行的检查数
    /// </summary>
    int     g_checks    =   0;
    /// <summary>
    /// 失败的检查数
    /// </summary>
    int     g_failures  =   0;
    /// <summary>
    /// 节点遍历回调
    /// </summary>
    using   NodeWalk    =   std::function<void(const Node&)>;
    /// <summary>
    /// 无效输入缓冲区指针列表
    /// </summary>
    using   InvalidInputs   =   std::array<const uint8s*,4>;

    /// <summary>
    /// 记录一次布尔断言,失败时输出源码位置
    /// </summary>
    /// <param name="condition">断言条件</param>
    /// <param name="expression">条件表达式文本</param>
    /// <param name="file">源码文件</param>
    /// <param name="line">源码行号</param>
    void    check(bool condition,const char* expression,const char* file,int line)
    {
        ++g_checks;
        if (condition)
            return;
        ++g_failures;
        std::fprintf(stderr,"FAIL %s:%d: %s\n",file,line,expression);
    }

    #define CHECK(expression) check((expression),#expression,__FILE__,__LINE__)

    /// <summary>
    /// 比较两个浮点数是否在绝对误差内相等
    /// </summary>
    /// <param name="actual">实际值</param>
    /// <param name="expected">期望值</param>
    /// <param name="epsilon">允许误差</param>
    /// <returns>true 表示近似相等</returns>
    bool    near(real actual,real expected,real epsilon = real(0.0002))
    {
        return  std::abs(actual - expected) <= epsilon;
    }

    /// <summary>
    /// 把字节包装成 Reader 使用的 Buffer
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    /// <param name="bytes">输入字节</param>
    /// <returns>缓冲区对象</returns>
    Buffer  bufferFromBytes(FEContext& ctx,const uint8s& bytes)
    {
        Buffer  buffer  =   new FEBuffer(ctx);
        buffer->cInfo()._buffer    =   bytes;
        return  buffer;
    }

    /// <summary>
    /// 从正式读取结果中取得唯一模型节点;存在坐标容器时向下查找
    /// </summary>
    /// <param name="roots">读取根对象</param>
    /// <param name="name">期望节点名,空串表示任意网格节点</param>
    /// <returns>匹配节点,未找到或不唯一时为空</returns>
    Node    findNode(const Objects& roots,const String& name = String())
    {
        Node    found;
        int     matches =   0;
        for (const auto& object : roots)
        {
            if (object == nullptr)
                continue;
            Node    root    =   const_cast<FENode*>(object->as<FENode>());
            if (root == nullptr)
                continue;
            Nodes   pending {root};
            while (!pending.empty())
            {
                Node    node    =   pending.back();
                pending.pop_back();
                if (name.empty() ? node->mesh() != nullptr : String(node->name()) == name)
                {
                    found   =   node;
                    ++matches;
                }
                for (const auto& child : node->children())
                    pending.push_back(child);
            }
        }
        return  matches == 1 ? found : Node();
    }

    /// <summary>
    /// 统计网格的三角形数,兼容索引与非索引图元
    /// </summary>
    /// <param name="mesh">目标网格</param>
    /// <returns>三角形数量</returns>
    size_t  triangleCount(const Mesh& mesh)
    {
        size_t  indices =   0;
        for (const auto& primitive : mesh->primitives())
        {
            if (primitive == nullptr || primitive->primitive() != PRI_TRIANGLES)
                continue;
            if (const auto* draw8 = dynamic_cast<const FEDrawElementUint8*>(primitive.get()))
                indices +=  draw8->count();
            else if (const auto* draw32 = dynamic_cast<const FEDrawElementUint32*>(primitive.get()))
                indices +=  draw32->count();
            else if (const auto* draw16 = dynamic_cast<const FEDrawElementUint16*>(primitive.get()))
                indices +=  draw16->count();
            else if (const auto* array = dynamic_cast<const FEDrawArray*>(primitive.get()))
                indices +=  array->count();
        }
        return  indices / 3;
    }

    /// <summary>
    /// 读取网格的位置、关节和权重 CPU 属性
    /// </summary>
    /// <param name="mesh">目标网格</param>
    /// <param name="positions">位置数组输出</param>
    /// <param name="joints">关节向量输出</param>
    /// <param name="weights">权重向量输出</param>
    void    readSkinAttributes( const Mesh& mesh,float3s& positions
                              , ushort4s& joints,float4s& weights)
    {
        positions.clear();
        joints.clear();
        weights.clear();
        for (const auto& buffer : mesh->buffers())
        {
            if (buffer.attr().slot() == IS_VERTEX_POS)
            {
                const auto* data    =   reinterpret_cast<const float3*>(buffer.data());
                positions.assign(data,data + buffer.length() / sizeof(float3));
            }
            else if (buffer.attr().slot() == IS_VERTEX_BONE_INDEX)
            {
                const auto* data    =   reinterpret_cast<const ushort4*>(buffer.data());
                joints.assign(data,data + buffer.length() / sizeof(ushort4));
            }
            else if (buffer.attr().slot() == IS_VERTEX_BONE_WEIGHT)
            {
                const auto* data    =   reinterpret_cast<const float4*>(buffer.data());
                weights.assign(data,data + buffer.length() / sizeof(float4));
            }
        }
    }

    /// <summary>
    /// 创建带位置、法线、UV 和可选蒙皮属性的索引三角形
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    /// <param name="skinned">是否写入四分量关节与权重</param>
    /// <returns>新网格</returns>
    Mesh    makeTriangle(FEContext& ctx,bool skinned = false)
    {
        floats    positions   =
        {
            0.0f,0.0f,0.0f,
            2.0f,0.0f,0.0f,
            0.0f,3.0f,0.0f
        };
        floats    normals     =
        {
            0.0f,0.0f,1.0f,
            0.0f,0.0f,1.0f,
            0.0f,0.0f,1.0f
        };
        floats    uvs         =   {0.0f,0.0f,1.0f,0.0f,0.0f,1.0f};
        uints     indices     =   {0,1,2};
        if (skinned)
        {
            positions.insert(positions.end(),{2.0f,3.0f,0.0f});
            normals.insert(normals.end(),{0.0f,0.0f,1.0f});
            uvs.push_back(1.0f);
            uvs.push_back(1.0f);
            indices  =   {0,1,2,1,3,2};
        }
        const Attrs     attrs       =
        {
            FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_NOR,FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_TEXCOORD0,FMT_R32G32_FLOAT)
        };
        Mesh    mesh    =   FEMeshBuilder::makeMesh(ctx,attrs,positions,normals,{},uvs,indices);
        if (skinned)
        {
            const uint16s   jointData   =
            {
                0,1,0,0,
                0,1,0,0,
                1,0,0,0,
                0,1,0,0
            };
            const floats    weightData  =
            {
                0.25f,0.75f,0.0f,0.0f,
                0.60f,0.40f,0.0f,0.0f,
                0.80f,0.20f,0.0f,0.0f,
                0.10f,0.90f,0.0f,0.0f
            };
            mesh->getOrCreate({IS_VERTEX_BONE_INDEX,FMT_R16G16B16A16_UINT})
                .setBuffer(jointData.data(),jointData.size() * sizeof(uint16));
            mesh->getOrCreate({IS_VERTEX_BONE_WEIGHT,FMT_R32G32B32A32_FLOAT})
                .setBuffer(weightData.data(),weightData.size() * sizeof(float));
        }
        return  mesh;
    }

    /// <summary>
    /// 将场景写入固定容量内存并返回有效字节
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    /// <param name="writer">FBX 写入器</param>
    /// <param name="objects">待写场景</param>
    /// <param name="bytes">输出字节</param>
    /// <returns>true 表示内存写入成功</returns>
    bool    writeToMemory( FEContext& ctx,FEFormatFBXWriter& writer
                         , const Objects& objects,uint8s& bytes)
    {
        Buffer  buffer  =   new FEBuffer(ctx);
        buffer->cInfo()._buffer.resize(8 * 1024 * 1024);
        FEWriterMemory  output(ctx,buffer);
        if (!writer.writeBuffer(objects,output))
            return  false;
        const   uint64  size    =   output.tell();
        bytes.assign(buffer->data(),buffer->data() + size);
        buffer->cInfo()._buffer.resize(size);
        if (std::getenv("MINISOFT_FBX_TEST_DUMP") != nullptr)
        {
            static int dumpIndex = 0;
            const String path = "E:/miniSoftRender/out/scene-test-memory-" + std::to_string(dumpIndex++) + ".fbx";
            FILE*   dump    =   std::fopen(path.c_str(),"wb");
            if (dump != nullptr)
            {
                std::fwrite(bytes.data(),1,bytes.size(),dump);
                std::fclose(dump);
            }
        }
        return  size > 27;
    }

    /// <summary>
    /// 通过正式 Reader 读取字节,并捕获标准异常
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    /// <param name="bytes">FBX 字节</param>
    /// <param name="ok">是否未抛出异常输出</param>
    /// <returns>读取到的对象</returns>
    Objects readBytes(FEContext& ctx,const uint8s& bytes,bool& ok)
    {
        try
        {
            FEFormatFBXReader  reader(ctx);
            const   Objects result  =   reader.readBuffers({bufferFromBytes(ctx,bytes)});
            ok  =   reader.code() >= 0;
            if (!ok)
                for (const auto& warning : reader.warnings())
                    std::fprintf(stderr,"[fbx-test] %s\n",warning.c_str());
            return  result;
        }
        catch (const std::exception& error)
        {
            ok  =   false;
            std::fprintf(stderr,"READ EXCEPTION: %s\n",error.what());
            return  {};
        }
    }

    /// <summary>
    /// 构造两个带明确平移和逆绑定矩阵的骨骼
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    /// <param name="meshNode">蒙皮网格节点</param>
    /// <param name="bones">输出骨骼数据</param>
    /// <returns>骨骼根节点</returns>
    Node    makeBones(FEContext& ctx,const Node& meshNode,Bones& bones)
    {
        Node    root    =   new FENode(ctx);
        root->setName("Armature");
        Node    bone0   =   new FENode(ctx);
        bone0->setName("Bone_A");
        bone0->setLocalTranslation(real3(0.0,0.0,4.0));
        Node    bone1   =   new FENode(ctx);
        bone1->setName("Bone_B");
        bone1->setLocalTranslation(real3(3.0,0.0,0.0));
        root->addChild(bone0);
        root->addChild(bone1);
        const_cast<FENode*>(root.get())->updateTransform(0.0,true);
        const_cast<FENode*>(meshNode.get())->updateTransform(0.0,true);

        FEBone  first;
        first.node          =   bone0;
        first.inverseBind   =   mat4(inverse(bone0->globalTransform()));
        FEBone  second;
        second.node         =   bone1;
        second.inverseBind  =   mat4(inverse(bone1->globalTransform()));
        bones   =   {first,second};
        return  root;
    }

    /// <summary>
    /// 空、短字节、错误魔数及截断文档都必须安全失败
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    void    testInvalidBytes(FEContext& ctx)
    {
        const   uint8s  empty;
        const   uint8s  shortBytes  =   {'K','a','y','d','a','r','a'};
        uint8s  badMagic(128,0);
        uint8s  truncated(64,0);
        const   char    magic[] =   "Kaydara FBX Binary  ";
        std::copy(magic,magic + 21,truncated.begin());
        for (size_t i = 21; i < 27; ++i)
            truncated[i]    =   0x7f;

        const   InvalidInputs invalidInputs =
        {
            &empty,&shortBytes,&badMagic,&truncated
        };
        for (const auto* bytes : invalidInputs)
        {
            bool    ok      =   false;
            const   Objects roots   =   readBytes(ctx,*bytes,ok);
            CHECK(!ok);
            CHECK(roots.empty());
        }

        Buffer  nullBuffer;
        FEFormatFBXReader   reader(ctx);
        bool    threw   =   false;
        Objects roots;
        try
        {
            roots   =   reader.readBuffers({nullBuffer});
        }
        catch (...)
        {
            threw   =   true;
        }
        CHECK(!threw);
        CHECK(roots.empty());
    }

    /// <summary>
    /// 静态三角形经内存 Writer/Reader 后保留名称、拓扑和顶点属性
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    /// <param name="bytes">输出已编码 FBX,供损坏测试复用</param>
    void    testStaticTriangle(FEContext& ctx,uint8s& bytes)
    {
        Node    node    =   new FENode(ctx);
        node->setName("Triangle_Probe");
        Mesh    source  =   makeTriangle(ctx);
        node->setMesh(source.get());
        Objects objects =   {Object(node)};

        FEFormatFBXWriter  writer(ctx);
        CHECK(writeToMemory(ctx,writer,objects,bytes));
        CHECK(bytes.size() > 100);

        bool    ok      =   false;
        Objects roots   =   readBytes(ctx,bytes,ok);
        CHECK(ok);
        Node    imported    =   findNode(roots,"Triangle_Probe");
        if (imported == nullptr)
            imported    =   findNode(roots);
        CHECK(imported != nullptr);
        if (imported == nullptr || imported->mesh() == nullptr)
            return;

        const   Mesh&   mesh    =   imported->mesh();
        CHECK(triangleCount(mesh) == 1);
        CHECK(mesh->primitives().size() == 1);
        size_t  positionBytes   =   0;
        size_t  normalBytes     =   0;
        size_t  uvBytes         =   0;
        for (const auto& buffer : mesh->buffers())
        {
            if (buffer.attr().slot() == IS_VERTEX_POS)
            {
                positionBytes   =   buffer.length();
                CHECK(buffer.attr().format() == FMT_R32G32B32_FLOAT);
            }
            else if (buffer.attr().slot() == IS_VERTEX_NOR)
                normalBytes =   buffer.length();
            else if (buffer.attr().slot() == IS_VERTEX_TEXCOORD0)
                uvBytes =   buffer.length();
        }
        CHECK(positionBytes == 3 * 3 * sizeof(float));
        CHECK(normalBytes == 3 * 3 * sizeof(float));
        CHECK(uvBytes == 3 * 2 * sizeof(float));

        float3s positions;
        ushort4s joints;
        float4s weights;
        readSkinAttributes(mesh,positions,joints,weights);
        CHECK(positions.size() == 3);
        if (positions.size() == 3)
        {
            CHECK(near(positions[0].x,0.0f) && near(positions[0].y,0.0f));
            CHECK(near(positions[1].x,2.0f) && near(positions[1].y,0.0f));
            CHECK(near(positions[2].x,0.0f) && near(positions[2].y,3.0f));
        }
    }

    /// <summary>
    /// 两骨骼、三顶点权重导出后验证索引、归一化及 TransformLink 逆绑定换算
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    void    testSkin(FEContext& ctx)
    {
        Node    meshNode    =   new FENode(ctx);
        meshNode->setName("Skinned_Probe");
        Mesh    sourceMesh  =   makeTriangle(ctx,true);
        meshNode->setMesh(sourceMesh.get());
        SkeletonPtr skinData    =   new FESkeleton(ctx);
        FESkin*     skin        =   new FESkin(ctx);
        skin->setData(skinData);
        meshNode->addComponent(skin);
        Bones   bones;
        Node    boneRoot    =   makeBones(ctx,meshNode,bones);
        skinData->setBones(bones);
        Objects objects =   {Object(meshNode),Object(boneRoot)};

        FEFormatFBXWriter  writer(ctx);
        uint8s  bytes;
        CHECK(writeToMemory(ctx,writer,objects,bytes));
        bool    ok      =   false;
        Objects roots   =   readBytes(ctx,bytes,ok);
        CHECK(ok);
        Node    imported    =   findNode(roots,"Skinned_Probe");
        CHECK(imported != nullptr);
        if (imported == nullptr)
            return;
        CHECK(imported->mesh() != nullptr);
        if (imported->mesh() == nullptr)
            return;
        Skin    importedSkin    =   skinOf(imported.get());
        CHECK(importedSkin != nullptr);
        if (importedSkin == nullptr || importedSkin->data() == nullptr)
            return;

        const   SkeletonPtr&    data    =   importedSkin->data();
        CHECK(data->jointCount() == 2);
        const   Bones&  importedBones   =   data->bones();
        if (importedBones.size() != 2)
            return;
        CHECK(importedBones[0].node != nullptr);
        CHECK(importedBones[1].node != nullptr);
        if (!importedBones[0].node || !importedBones[1].node)
            return;
        {
            Strings names;
            for (const auto& bone : importedBones)
                names.push_back(bone.node->name());
            std::sort(names.begin(),names.end());
            CHECK(names[0] == "Bone_A");
            CHECK(names[1] == "Bone_B");
        }

        for (size_t i = 0; i < importedBones.size(); ++i)
        {
            const   String  name    =   importedBones[i].node->name();
            const   size_t  source  =   name == "Bone_A" ? 0 : (name == "Bone_B" ? 1 : 2);
            CHECK(source < 2);
            if (source >= 2)
                continue;
            const   mat4r&  expected    =   bones[source].inverseBind;
            for (int c = 0; c < 4; ++c)
                for (int r = 0; r < 4; ++r)
                    CHECK(near(importedBones[i].inverseBind[c][r],expected[c][r],0.001f));
        }

        float3s positions;
        ushort4s joints;
        float4s weights;
        readSkinAttributes(imported->mesh(),positions,joints,weights);
        CHECK(joints.size() == 4);
        CHECK(weights.size() == 4);
        for (size_t vi = 0; vi < weights.size(); ++vi)
        {
            const   float4& w   =   weights[vi];
            const   float   sum =   w.x + w.y + w.z + w.w;
            CHECK(near(sum,1.0f,0.0001f));
            CHECK(w.x >= 0.0f && w.y >= 0.0f && w.z >= 0.0f && w.w >= 0.0f);
            CHECK(vi < joints.size());
            if (vi < joints.size())
                for (int k = 0; k < 4; ++k)
                    CHECK(joints[vi][k] < 2);
        }
        if (joints.size() == 4 && weights.size() == 4)
        {
            const   float   sourceWeights[4][2] =
            {
                {0.25f,0.75f},
                {0.60f,0.40f},
                {0.20f,0.80f},
                {0.10f,0.90f}
            };
            for (size_t vi = 0; vi < 4; ++vi)
            {
                for (int k = 0; k < 2; ++k)
                {
                    const   uint16  joint   =   joints[vi][k];
                    CHECK(joint < importedBones.size());
                    if (joint >= importedBones.size())
                        continue;
                    const   String  name    =   importedBones[joint].node->name();
                    const   size_t  source  =   name == "Bone_A" ? 0 : 1;
                    CHECK(near(weights[vi][k],sourceWeights[vi][source]));
                }
                CHECK(weights[vi].z == 0.0f && weights[vi].w == 0.0f);
            }
        }
    }

    /// <summary>
    /// 三帧平移动画导出后验证时间范围、轨道值和中间采样
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    void    testAnimation(FEContext& ctx)
    {
        Node    node    =   new FENode(ctx);
        node->setName("Animated_Probe");
        Animation   source  =   FEAnimationHelper::createNodeAnimtion(ctx,NP_TRANSFORM_XYZ);
        source->setName("TranslationClip");
        source->clip()->addKeyFrame(0.0,real3(0.0,0.0,0.0));
        source->clip()->addKeyFrame(1.0,real3(1.0,2.0,3.0));
        source->clip()->addKeyFrame(2.0,real3(2.0,4.0,6.0));
        node->addComponent(Component(source.get()));
        Objects objects =   {Object(node)};

        FEFormatFBXWriter  writer(ctx);
        uint8s  bytes;
        CHECK(writeToMemory(ctx,writer,objects,bytes));
        bool    ok      =   false;
        Objects roots   =   readBytes(ctx,bytes,ok);
        CHECK(ok);
        Node    imported    =   findNode(roots,"Animated_Probe");
        CHECK(imported != nullptr);
        if (imported == nullptr)
            return;

        FEAnimation*   animation    =   nullptr;
        for (const auto& component : imported->components())
            if (component != nullptr && component->classId() == UUIDOF(FEAnimation))
                animation   =   const_cast<FEAnimation*>(component->as<FEAnimation>());
        CHECK(animation != nullptr);
        if (animation == nullptr || animation->clip() == nullptr)
            return;
        CHECK(near(animation->clip()->range().x,0.0f,0.001f));
        CHECK(near(animation->clip()->range().y,2.0f,0.001f));

        KeyFrameTrack   positionTrack;
        for (const auto& track : animation->clip()->tracks())
            if (track != nullptr && track->propertyIndex() == PROP_TRANSFORM_XYZ)
                positionTrack   =   track;
        CHECK(positionTrack != nullptr);
        if (positionTrack == nullptr)
            return;
        const   auto&   values  =   positionTrack->values();
        const   auto*   object  =   std::get_if<Real3sObject>(&values);
        CHECK(object != nullptr && *object != nullptr);
        if (object == nullptr || *object == nullptr)
            return;
        const   real3s& positions   =   (*object)->values();
        CHECK(positions.size() == 3);
        if (positions.size() == 3)
        {
            CHECK(near(positions[0].x,0.0f) && near(positions[0].y,0.0f) && near(positions[0].z,0.0f));
            CHECK(near(positions[1].x,1.0f) && near(positions[1].y,2.0f) && near(positions[1].z,3.0f));
            CHECK(near(positions[2].x,2.0f) && near(positions[2].y,4.0f) && near(positions[2].z,6.0f));
        }
    }

    /// <summary>
    /// 校验 avatar1 指定骨骼模型及全部动作的结构和采样规模
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    /// <param name="directory">avatar1 根目录</param>
    void    testAvatar1(FEContext& ctx,const std::filesystem::path& directory)
    {
        const   auto    models  =   directory / "models";
        std::filesystem::path   modelPath;
        std::error_code error;
        if (std::filesystem::is_directory(models,error))
        {
            for (const auto& entry : std::filesystem::directory_iterator(models,error))
            {
                if (!entry.is_regular_file(error) || entry.path().extension() != ".fbx")
                    continue;
                modelPath   =   entry.path();
                break;
            }
        }
        if (modelPath.empty())
            return;
        FEFormatFBXReader   reader(ctx);
        const   Objects roots   =   reader.readFiles({modelPath.string()});
        CHECK(reader.statistics()._nodes == 42);
        CHECK(reader.statistics()._meshes == 4);
        CHECK(reader.statistics()._vertices == 6172);
        CHECK(reader.statistics()._triangles == 8855);
        CHECK(reader.statistics()._clusters == 53);
        CHECK(reader.warnings().empty());

        size_t  meshNodes   =   0;
        size_t  skins       =   0;
        size_t  bones       =   0;
        NodeWalk    walk    =   [&](const Node& node)
        {
            if (node == nullptr)
                return;
            if (node->mesh() != nullptr)
                ++meshNodes;
            for (const auto& component : node->components())
            {
                if (component == nullptr || component->classId() != UUIDOF(FESkin))
                    continue;
                const   auto*   skin    =   static_cast<const FESkin*>(component.get());
                if (skin != nullptr && skin->data() != nullptr)
                {
                    ++skins;
                    bones   +=  skin->data()->jointCount();
                }
            }
            for (const auto& child : node->children())
                walk(child);
        };
        for (const auto& object : roots)
            if (const auto* node = object->as<FENode>())
                walk(Node(const_cast<FENode*>(node)));
        CHECK(meshNodes == 4);
        CHECK(skins == 4);
        CHECK(bones == 53);

        const   auto    actions =   directory / "actions";
        size_t  actionFiles =   0;
        for (const auto& entry : std::filesystem::directory_iterator(actions))
        {
            if (!entry.is_regular_file() || entry.path().extension() != ".fbx")
                continue;
            ++actionFiles;
            FEFormatFBXReader   actionReader(ctx);
            const   Objects actionRoots =   actionReader.readFiles({modelPath.string(),entry.path().string()});
            CHECK(!actionRoots.empty());
            CHECK(findNode(actionRoots,"body") != nullptr);
            size_t  animations  =   0;
            size_t  tracks      =   0;
            size_t  samples     =   0;
            float   lastTime    =   0.0f;
            NodeWalk    walkAction  =   [&](const Node& node)
            {
                if (node == nullptr)
                    return;
                for (const auto& component : node->components())
                {
                    if (component == nullptr || component->classId() != UUIDOF(FEAnimation))
                        continue;
                    const   auto*   animation   =   static_cast<const FEAnimation*>(component.get());
                    if (animation == nullptr || animation->clip() == nullptr)
                        continue;
                    ++animations;
                    for (const auto& track : animation->clip()->tracks())
                    {
                        if (track == nullptr || track->times() == nullptr)
                            continue;
                        ++tracks;
                        samples +=  track->times()->values().size();
                        if (!track->times()->values().empty())
                            lastTime    =   (std::max)(lastTime,float(track->times()->values().back()));
                    }
                }
                for (const auto& child : node->children())
                    walkAction(child);
            };
            for (const auto& object : actionRoots)
                if (const auto* node = object->as<FENode>())
                    walkAction(Node(const_cast<FENode*>(node)));
            CHECK(animations >= 30);
            CHECK(tracks == animations * 3);
            CHECK(samples > 1000);
            CHECK(lastTime > 0.3f);
            CHECK(actionReader.warnings().empty());
        }
        CHECK(actionFiles == 8);
    }

    /// <summary>
    /// 仅在 MINISOFT_FBX_MODELS 指定目录时运行真实文件冒烟断言
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    void    testOptionalRealModels(FEContext& ctx)
    {
        const   char*   directory   =   std::getenv("MINISOFT_FBX_MODELS");
        if (directory == nullptr || *directory == '\0')
        {
            std::printf("SKIP real models: MINISOFT_FBX_MODELS is not set\n");
            return;
        }
        std::error_code error;
        const   std::filesystem::path   path(directory);
        CHECK(std::filesystem::is_directory(path,error));
        if (error || !std::filesystem::is_directory(path,error))
            return;

        testAvatar1(ctx,path);

        size_t  files   =   0;
        for (const auto& entry : std::filesystem::directory_iterator(path,error))
        {
            if (!entry.is_regular_file(error))
                continue;
            String  extension   =   entry.path().extension().string();
            std::transform(extension.begin(),extension.end(),extension.begin(),
                            [](unsigned char c) { return char(std::tolower(c)); });
            if (extension != ".fbx")
                continue;
            ++files;
            FEFormatFBXReader   reader(ctx);
            Objects roots;
            bool    threw   =   false;
            try
            {
                roots   =   reader.readFiles({entry.path().string()});
            }
            catch (const std::exception&)
            {
                threw   =   true;
            }
            CHECK(!threw);
            CHECK(!roots.empty());
            CHECK(reader.statistics()._nodes > 0);
            std::printf("MODEL %s roots=%zu nodes=%zu meshes=%zu triangles=%zu warnings=%zu\n",
                        entry.path().filename().string().c_str(),roots.size(),
                        reader.statistics()._nodes,reader.statistics()._meshes,
                        reader.statistics()._triangles,reader.warnings().size());
        }
        std::printf("REAL_MODELS scanned=%zu\n",files);
    }
}

/// <summary>
/// 执行 FBX 无效输入、静态网格、蒙皮、动画及可选真实模型回归测试
/// </summary>
/// <returns>全部断言通过返回 0,否则返回 1</returns>
int     main()
{
    std::setvbuf(stdout,nullptr,_IONBF,0);
    FEContext&  ctx =   FEContext::instance();
    uint8s      validBytes;
    testInvalidBytes(ctx);
    testStaticTriangle(ctx,validBytes);

    if (!validBytes.empty())
    {
        uint8s  corrupted   =   validBytes;
        corrupted.resize(corrupted.size() / 2);
        bool    ok      =   false;
        Objects roots   =   readBytes(ctx,corrupted,ok);
        CHECK(!ok);
        CHECK(roots.empty());

        corrupted   =   validBytes;
        std::fill(corrupted.begin() + 21,corrupted.begin() + 25,uint8(0));
        ok      =   false;
        roots   =   readBytes(ctx,corrupted,ok);
        CHECK(!ok);
        CHECK(roots.empty());
    }

    testSkin(ctx);
    testAnimation(ctx);
    testOptionalRealModels(ctx);

    std::printf("FBX_SCENE_TESTS checks=%d failures=%d\n",g_checks,g_failures);
    return  g_failures == 0 ? 0 : 1;
}
