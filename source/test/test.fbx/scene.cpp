/// FBX 正式场景读取器验证工具。
#include    "../../inc/FEContext.hpp"
#include    "../../inc/animation/FEAnimation.hpp"
#include    "../../inc/fileFormat/model/fbx/FEFormatFBXReader.hpp"
#include    "../../inc/fileFormat/model/fbx/FEFormatFBXWriter.hpp"
#include    "../../inc/skin/asset/FESkin.hpp"

#include    <cstdio>
#include    <unordered_set>
#include    <unordered_map>
#include    <algorithm>
#include    <crtdbg.h>
#include    <cstdlib>

using   namespace   FE;

namespace
{
    /// <summary>
    /// 骨骼索引集合,用于诊断实际使用的关节范围
    /// </summary>
    using   JointIdSet  =   std::unordered_set<int>;

    /// <summary>
    /// 递归输出节点与渲染数据统计
    /// </summary>
    /// <param name="node">当前节点</param>
    /// <param name="depth">深度</param>
    /// <param name="meshNodes">累计 Mesh 节点数</param>
    /// <param name="skins">累计 Skin 组件数</param>
    /// <param name="animations">累计动画组件数</param>
    /// <param name="netDiagnostics">是否输出骨骼净变换诊断</param>
    void    walk(Node node,int depth,size_t& meshNodes,size_t& skins,size_t& animations,bool netDiagnostics)
    {
        if (node == nullptr)
            return;
        if (node->mesh() != nullptr)
        {
            ++meshNodes;
            size_t  vertices    =   0;
            size_t  indices     =   0;
            for (const auto& attr : node->mesh()->buffers())
            {
                if (attr.attr().slot() == IS_VERTEX_POS)
                    vertices    =   attr.length() / sizeof(float) / 3;
                if (attr.attr().slot() == IS_VERTEX_BONE_INDEX)
                {
                    std::printf("  JOINTS bytes=%llu format=%d",static_cast<unsigned long long>(attr.length()),int(attr.attr().format()));
                    const   auto*   ids =   reinterpret_cast<const uint16*>(attr.data());
                    const   size_t  n   =   attr.length() / sizeof(uint16);
                    JointIdSet  used;
                    for (size_t i = 0; i < n; ++i)
                        used.insert(ids[i]);
                    std::printf(" used=%zu max=",used.size());
                    int maxId = 0;
                    for (int id : used) maxId = std::max(maxId,id);
                    std::printf("%d\n",maxId);
                }
                if (attr.attr().slot() == IS_VERTEX_BONE_WEIGHT)
                    std::printf("  WEIGHTS bytes=%llu format=%d\n",static_cast<unsigned long long>(attr.length()),int(attr.attr().format()));
            }
            for (auto& primitive : node->mesh()->primitives())
            {
                if (primitive != nullptr)
                {
                    if (auto* drawArray = dynamic_cast<FEDrawArray*>(const_cast<FEPrimitive*>(primitive.get())))
                        indices +=  drawArray->count();
                    else if (auto* draw32 = dynamic_cast<FEDrawElementUint32*>(const_cast<FEPrimitive*>(primitive.get())))
                        indices +=  draw32->count();
                    else if (auto* draw16 = dynamic_cast<FEDrawElementUint16*>(const_cast<FEPrimitive*>(primitive.get())))
                        indices +=  draw16->count();
                }
            }
            std::printf("MESH depth=%d name='%s' vertices=%zu indices=%zu primitives=%zu\n",
                        depth,String(node->name()).c_str(),vertices,indices,node->mesh()->primitives().size());
            std::printf("    MESH_GLOBAL T=(%.6g,%.6g,%.6g) scale=(%.6g,%.6g,%.6g)\n",
                        node->globalTransform()[3][0],node->globalTransform()[3][1],node->globalTransform()[3][2],
                        length(real3(node->globalTransform()[0])),
                        length(real3(node->globalTransform()[1])),
                        length(real3(node->globalTransform()[2])));
        }
        for (auto& component : node->components())
        {
            if (component == nullptr)
                continue;
            if (component->classId() == UUIDOF(FESkin))
            {
                auto*   skin    =   static_cast<FESkin*>(const_cast<FEComponent*>(component.get()));
                ++skins;
                float   maxBindError    =   0.0f;
                if (skin->data() != nullptr)
                {
                    node->updateTransform(0.0,true);
                    const   mat4r   invMesh =   inverse(node->globalTransform());
                    for (const auto& bone : skin->data()->bones())
                    {
                        if (bone.node == nullptr)
                            continue;
                        const   mat4r&  jointGlobal =   bone.node->globalTransform();
                        const   mat4r   bind    =   invMesh * jointGlobal * mat4r(bone.inverseBind);
                        if (netDiagnostics)
                        {
                            /// 完整世界净变换 = meshGlobal * invMesh * jointGlobal * inverseBind。
                            /// 去掉 meshGlobal 后是当前骨骼相对 Link 的矫正;不能要求所有 FBX 都为单位阵。
                            const   mat4r   net     =   node->globalTransform() * bind;
                            const   mat4r   correction  =   inverse(node->globalTransform()) * net;
                            real    linearError =   0.0f;
                            for (int c = 0; c < 3; ++c)
                                for (int r = 0; r < 3; ++r)
                                    linearError =   std::max(linearError,real(std::abs(correction[c][r] - (c == r ? 1.0f : 0.0f))));
                            const   real    translationError    =   glm::length(real3(correction[3]));
                            std::printf("    NET %s correctionT=(%.7g,%.7g,%.7g) trans=%.7g linear=%.6g\n",
                                        String(bone.node->name()).c_str(),correction[3][0],correction[3][1],correction[3][2],
                                        translationError,linearError);
                        }
                        real    error   =   0.0f;
                        for (int c = 0; c < 4; ++c)
                            for (int r = 0; r < 4; ++r)
                                error   =   std::max(error,real(std::abs(bind[c][r] - (c == r ? 1.0f : 0.0f))));
                        maxBindError    =   std::max(maxBindError,float(error));
                        if (error > 0.05f)
                        {
                            std::printf("    BADBONE %s err=%.6g\n",
                                        String(bone.node->name()).c_str(),error);
                            if (error > 30.0f)
                            {
                                const   mat4r&  g   =   bone.node->globalTransform();
                                std::printf("      G T=(%.5g,%.5g,%.5g) row0=(%.4g,%.4g,%.4g)\n",
                                            g[3][0],g[3][1],g[3][2],g[0][0],g[1][0],g[2][0]);
                                const   mat4r&  l   =   bone.node->localTransform();
                                std::printf("      L T=(%.5g,%.5g,%.5g) row0=(%.4g,%.4g,%.4g) row1=(%.4g,%.4g,%.4g)\n",
                                            l[3][0],l[3][1],l[3][2],l[0][0],l[1][0],l[2][0],
                                            l[0][1],l[1][1],l[2][1]);
                                std::printf("      B T=(%.5g,%.5g,%.5g) row0=(%.4g,%.4g,%.4g)\n",
                                            bind[3][0],bind[3][1],bind[3][2],bind[0][0],bind[1][0],bind[2][0]);
                            }
                        }
                    }
                }
                std::printf("SKIN name='%s' bones=%zu bindError=%.9g\n",String(node->name()).c_str(),
                            skin->data() ? skin->data()->jointCount() : 0,maxBindError);
                if (skin->data() != nullptr)
                {
                    const   auto&   bones   =   skin->data()->bones();
                    for (size_t bi = 0; bi < bones.size() && bi < 3; ++bi)
                    {
                        const   auto&   bone    =   bones[bi];
                        const   mat4r   expected=   inverse(bone.node->globalTransform()) * node->globalTransform();
                        real    bindError       =   0.0f;
                        for (int c = 0; c < 4; ++c)
                            for (int r = 0; r < 4; ++r)
                                bindError   =   std::max(bindError,real(std::abs(
                                    bone.inverseBind[c][r] - expected[c][r])));
                        std::printf("    BIND_CONTRACT name=%s inverseBindVsCurrent=%.6g\n",
                                    bone.node == nullptr ? "<null>" : String(bone.node->name()).c_str(),bindError);
                        if (bi == 0)
                        {
                            const   mat4r   current =   bone.node->globalTransform();
                            const   mat4r   link    =   node->globalTransform() * mat4r(bone.inverseBind);
                            std::printf("    BIND_SPACE currentT=(%.6g,%.6g,%.6g) meshT=(%.6g,%.6g,%.6g)\n",
                                        current[3][0],current[3][1],current[3][2],
                                        node->globalTransform()[3][0],node->globalTransform()[3][1],node->globalTransform()[3][2]);
                            std::printf("    BIND_SPACE bindWorldT=(%.6g,%.6g,%.6g) inverseBindT=(%.6g,%.6g,%.6g)\n",
                                        link[3][0],link[3][1],link[3][2],
                                        bone.inverseBind[3][0],bone.inverseBind[3][1],bone.inverseBind[3][2]);
                        }
                    }
                }
                if (skin->data() != nullptr && !skin->data()->bones().empty())
                {
                    /// 取第一个骨骼,验证绑定姿态下 skin * vertex 的平移行为。
                    const   auto&   bone    =   skin->data()->bones().front();
                    if (bone.node != nullptr)
                    {
                        const   mat4r   m   =   inverse(node->globalTransform())
                                                * bone.node->globalTransform()
                                                * mat4r(bone.inverseBind);
                        const   real4   origin  =   m * real4(0,0,0,1);
                        std::printf("    SKIN0 name=%s skinT=(%.5g,%.5g,%.5g) meshT=(%.5g,%.5g,%.5g)\n",
                                    String(bone.node->name()).c_str(),origin.x,origin.y,origin.z,
                                    node->globalTransform()[3][0],node->globalTransform()[3][1],
                                    node->globalTransform()[3][2]);
                    }
                }
            }
            if (component->classId() == UUIDOF(FEAnimation))
            {
                auto*   animation   =   static_cast<FEAnimation*>(const_cast<FEComponent*>(component.get()));
                ++animations;
                size_t  keyCount    =   0;
                real    firstTime   =   0.0f;
                real    lastTime    =   0.0f;
                if (animation->clip() != nullptr)
                {
                    for (const auto& track : animation->clip()->tracks())
                    {
                        if (track == nullptr || track->times() == nullptr)
                            continue;
                        const   auto&   times   =   track->times()->values();
                        keyCount    +=  times.size();
                        if (!times.empty())
                        {
                            firstTime   =   times.front();
                            lastTime    =   times.back();
                        }
                    }
                }
                std::printf("ANIM name='%s' tracks=%zu samples=%zu range=%.6g..%.6g\n",animation->name().c_str(),
                            animation->clip() ? animation->clip()->tracks().size() : 0,keyCount,firstTime,lastTime);
            }
        }
        for (const auto& child : node->children())
            walk(Node(const_cast<FENode*>(child->as<FENode>())),depth + 1,meshNodes,skins,animations,netDiagnostics);
    }
}

/// <summary>
/// 读取 FBX 场景并输出节点、网格、蒙皮和动画诊断信息
/// </summary>
/// <param name="argc">命令行参数数量</param>
/// <param name="argv">文件路径,可选 --net 与 --write 输出路径</param>
/// <returns>场景非空且写出成功时返回 0,否则返回非 0</returns>
int     main(int argc,char** argv)
{
    if (argc < 2)
    {
        std::printf("usage: fbx.scene <file.fbx>\n");
        return  1;
    }
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR,_CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR,_CRTDBG_FILE_STDERR);
    _set_abort_behavior(0,_WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    std::fprintf(stderr,"stage: main enter\n");
    std::fflush(stderr);
    std::setvbuf(stdout,nullptr,_IONBF,0);
    std::printf("stage: context\n");
    FEContext&  context =   FEContext::instance();
    std::printf("stage: reader\n");
    FEFormatFBXReader  reader(context);
    std::printf("stage: read\n");
    Objects roots;
    Strings files;
    for (int i = 1; i < argc; ++i)
    {
        const   String  argument    =   argv[i];
        if (argument == "--net" || argument == "--write")
            break;
        files.push_back(argument);
    }
    try
    {
        roots   =   reader.readFiles(files);
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr,"EXCEPTION %s\n",error.what());
        return  4;
    }
    std::printf("stage: read done\n");
    const   auto&   stats   =   reader.statistics();
    std::printf("roots=%zu objects=%zu connections=%zu nodes=%zu meshes=%zu vertices=%zu triangles=%zu "
                "clusters=%zu stacks=%zu curves=%zu keys=%zu warnings=%zu\n",
                roots.size(),stats._objects,stats._connections,stats._nodes,stats._meshes,stats._vertices,
                stats._triangles,stats._clusters,stats._stacks,stats._curves,stats._keys,
                reader.warnings().size());
    size_t  meshNodes   =   0;
    size_t  skins       =   0;
    size_t  animations  =   0;
    const   bool    netDiagnostics  =   argc >= 3 && String(argv[2]) == "--net";
    for (auto& root : roots)
        walk(Node(const_cast<FENode*>(root->as<FENode>())),0,meshNodes,skins,animations,netDiagnostics);
    std::printf("SUMMARY meshNodes=%zu skins=%zu animations=%zu playbacks=%zu\n",
                meshNodes,skins,animations,reader.playbacks().size());
    for (auto& playback : reader.playbacks())
    {
        if (playback == nullptr)
            continue;
        std::printf("PLAYBACK name='%s' animations=%zu\n",
                    playback->name().c_str(),playback->objects().size());
        if (!playback->objects().empty())
        {
            playback->setClipTime(0.0);
            for (auto& root : roots)
                if (auto* node = const_cast<FENode*>(root->as<FENode>()))
                    node->updateTransform(0.0,true);
            std::unordered_map<String,real3> positions0;
            for (auto& animation : playback->objects())
            {
                const   Node    owner   =   animation == nullptr || animation->owner() == nullptr ? nullptr
                                        : Node(const_cast<FENode*>(animation->owner()->as<FENode>()));
                if (owner != nullptr)
                    positions0[String(owner->name())] = owner->globalTransform()[3];
            }
            playback->setClipTime(0.5);
            size_t  moved   =   0;
            for (auto& root : roots)
                if (auto* node = const_cast<FENode*>(root->as<FENode>()))
                    node->updateTransform(0.0,true);
            for (auto& animation : playback->objects())
            {
                const   Node    owner   =   animation == nullptr || animation->owner() == nullptr ? nullptr
                                        : Node(const_cast<FENode*>(animation->owner()->as<FENode>()));
                if (owner == nullptr)
                    continue;
                const   String  name    =   owner->name();
                const   auto    before  =   positions0.find(name);
                if (before != positions0.end()
                    && length(real3(owner->globalTransform()[3]) - before->second) > 0.0001f)
                    ++moved;
            }
            std::printf("PLAYBACK_SAMPLE time=0.5 moved=%zu/%zu\n",moved,positions0.size());
        }
    }
    for (const auto& warning : reader.warnings())
        std::printf("WARN %s\n",warning.c_str());
    if (argc >= 4 && String(argv[2]) == "--write")
    {
        FEFormatFBXWriter  writer(context);
        const   bool    ok  =   writer.writeFile(roots,argv[3]);
        std::printf("WRITE %s ok=%d\n",argv[3],ok ? 1 : 0);
        if (!ok)
            return  3;
        FEFormatFBXReader  rereader(context);
        const   Objects again   =   rereader.readFiles({argv[3]});
        const   auto&   rs  =   rereader.statistics();
        std::printf("ROUNDTRIP roots=%zu objects=%zu nodes=%zu meshes=%zu vertices=%zu triangles=%zu "
                    "clusters=%zu stacks=%zu curves=%zu keys=%zu\n",
                    again.size(),rs._objects,rs._nodes,rs._meshes,rs._vertices,rs._triangles,
                    rs._clusters,rs._stacks,rs._curves,rs._keys);
        size_t  rm  =   0;
        size_t  rs2 =   0;
        size_t  ra  =   0;
        for (auto& root : again)
            walk(Node(const_cast<FENode*>(root->as<FENode>())),0,rm,rs2,ra,false);
        std::printf("ROUNDTRIP_SUMMARY meshNodes=%zu skins=%zu animations=%zu\n",rm,rs2,ra);
    }
    return  roots.empty() ? 2 : 0;
}
