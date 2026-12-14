/// test.rvm
/// AVEVA RVM 读取测试:
///   1. 创建引擎 + 场景(创建 PBR 材质需要显卡资源)
///   2. 按格式描述符查询 RVM 读取器,加载 SAMPLE.RVM
///   3. 校验节点/网格/材质数量与整体包围盒
/// 用法: test.rvm.exe [rvm文件路径]

#include    <cstdio>
#include    <cstring>
#include    <cmath>
#include    <algorithm>
#include    <filesystem>
#include    <set>
#include    <string>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/FEFileFormatHelper.hpp"
#include    "../../inc/FEAppHelper.hpp"
#include    "../../inc/FEReaderHelper.hpp"
#include    "../../inc/graphic/FEScene.h"
#include    "../../inc/mesh/FEMesh.hpp"
#include    "../../inc/node/FENode.hpp"
#include    "../../inc/material/FEMaterialPBR.hpp"
#include    "../../inc/fileFormat/model/rvm/FEFormatRVMReader.hpp"
#include    "../../inc/fileFormat/attribute/att/FEFormatATTReader.hpp"
#include    "../../inc/FEBuffer.hpp"
#include    "../../inc/FEProperty.hpp"

using   namespace   FE;

/// 注册渲染后端插件,材质创建需要显卡资源
USING_PLUGIN(rs_vulkan);

namespace
{
    int     g_pass  =   0;
    int     g_fail  =   0;

    /// 节点总数基线:开关关闭时保留完整的"组 -> 基本体"两层结构;
    /// 开关开启时,只含一个基本体的组会把该基本体的叶子节点上提到组节点
    constexpr   size_t  kNodesLeafKept      =   8127;
    constexpr   size_t  kNodesLeafRemoved   =   6474;

    void    check(bool ok,const char* label)
    {
        if (ok)     {   ++  g_pass;     printf("[PASS] %s\n",label);    }
        else        {   ++  g_fail;     printf("[FAIL] %s\n",label);    }
        fflush(stdout);
    }

    struct  Stat
    {
        size_t              nodes       =   0;
        size_t              meshes      =   0;
        size_t              vertices    =   0;
        size_t              badMesh     =   0;
        size_t              boundMeshes =   0;
        std::set<FEMaterial*>   materials;
        std::set<FEMesh*>       uniqueMeshes;
        real3               min         =   real3(1e30);
        real3               max         =   real3(-1e30);
    };

    /// 两种开关模式的世界包围盒是否一致(只允许浮点误差)
    bool    sameBounds(const Stat& lhs,const Stat& rhs)
    {
        const   real    tol =   real(1e-4);
        for (int i = 0; i < 3; ++i)
        {
            if (std::fabs(lhs.min[i] - rhs.min[i]) > tol || std::fabs(lhs.max[i] - rhs.max[i]) > tol)
                return  false;
        }
        return  true;
    }

    void    collect(const Node& node,const mat4r& parent,Stat& stat)
    {
        if (node == nullptr)
            return;
        ++  stat.nodes;
        const   mat4r   world   =   parent * node->localTransform();
        Mesh    mesh            =   node->mesh();
        if (mesh != nullptr)
        {
            ++  stat.meshes;
            stat.uniqueMeshes.insert(mesh.get());
            auto*   pos =   mesh->get(FEAttribute(IS_VERTEX_POS));
            auto*   nor =   mesh->get(FEAttribute(IS_VERTEX_NOR));
            auto*   uv  =   mesh->get(FEAttribute(IS_VERTEX_TEXCOORD0));
            /// 面片网格不生成 UV,uv 属性可缺省;存在时数量必须与位置对齐
            if (pos == nullptr || nor == nullptr
                || pos->count() == 0 || nor->count() != pos->count()
                || (uv != nullptr && uv->count() != pos->count())
                || mesh->primitives().empty())
            {
                ++  stat.badMesh;
            }
            else
            {
                stat.vertices   +=  pos->count();
            }
            const   auto    aabb    =   mesh->aabb();
            for (uint i = 0; i < 8; ++i)
            {
                const   real3   corner((i & 1) ? aabb._maximum.x : aabb._minimum.x,
                                       (i & 2) ? aabb._maximum.y : aabb._minimum.y,
                                       (i & 4) ? aabb._maximum.z : aabb._minimum.z);
                const   real4   p   =   world * real4(corner,1.0);
                for (int k = 0; k < 3; ++k)
                {
                    stat.min[k] =   (std::min)(stat.min[k],p[k]);
                    stat.max[k] =   (std::max)(stat.max[k],p[k]);
                }
            }
            if (node->material() != nullptr)
                stat.materials.insert(node->material().get());
        }
        for (const auto& child : node->children())
            collect(child,world,stat);
    }

    void    checkModel(const Node& root,Stat& stat,const char* tag,size_t expectedNodes)
    {
        printf("--- %s ---\n",tag);
        collect(root,mat4r(real(1.0)),stat);
        size_t  uniqueVertices  =   0;
        size_t  boundVertices   =   0;
        for (FEMesh* mesh : stat.uniqueMeshes)
        {
            auto*   pos =   mesh->get(FEAttribute(IS_VERTEX_POS));
            const   size_t  count   =   pos != nullptr ? pos->count() : 0;
            uniqueVertices  +=  count;
            if (mesh->geometry() != nullptr)
            {
                ++  stat.boundMeshes;
                boundVertices   +=  count;
            }
        }
        printf("       nodes = %zu, meshes = %zu(unique %zu, bound %zu), vertices = %zu, materials = %zu\n",
               stat.nodes,stat.meshes,stat.uniqueMeshes.size(),stat.boundMeshes,stat.vertices,stat.materials.size());
        printf("       unique vertices = %zu (bound %zu)\n",uniqueVertices,boundVertices);
        printf("       bbox = (%.3f,%.3f,%.3f) - (%.3f,%.3f,%.3f)\n",
               stat.min.x,stat.min.y,stat.min.z,stat.max.x,stat.max.y,stat.max.z);

        check(root != nullptr,"root exists");
        if (root == nullptr)
            return;
        check(std::strcmp(root->name(),"SAM") == 0,"root name = SAM");
        const   String  nodeLabel   =   "node count = " + std::to_string(expectedNodes);
        check(stat.nodes == expectedNodes,nodeLabel.c_str());
        check(stat.meshes == 4974,"mesh count = 4974");
        check(stat.uniqueMeshes.size() < stat.meshes,"parametric meshes shared");
        check(stat.boundMeshes > 0,"parametric meshes bound to geometry");
        check(stat.materials.size() == 5,"material count = 5");
        check(stat.badMesh == 0,"all meshes have pos/nor + primitive");
        check(stat.vertices > 100000,"total vertex count > 100000");

        const   real3   size    =   stat.max - stat.min;
        check(size.x > 5.0 && size.x < 200.0
           && size.y > 5.0 && size.y < 200.0
           && size.z > 5.0 && size.z < 200.0,"world bbox in metres");
    }
};

int     main(int argc,char** argv)
{
    setvbuf(stdout,nullptr,_IONBF,0);
    const   String  file    =   argc > 1 ? argv[1] : "E:/model/RVM/SAMPLE.RVM";
    if (!std::filesystem::exists(file))
    {
        printf("[FAIL] sample not found: %s\n",file.c_str());
        return  1;
    }

    FEContext&  ctx =   FEContext::instance();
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
    if (app == nullptr)
        return  1;

    ctx.setWindow(app.get());
    ctx.setWorkPath(app->path());
    ctx.setResourcePath(app->path() + "/../");

    Scene   scene   =   new FEScene(ctx);
    pScene          =   scene.get();
    check(scene->setup(app,RS_VULKAN),"engine: scene setup");

    /// 1. 按格式描述符查询读取器并加载文件(默认:移除 mesh 叶子节点)
    Stat            statOn;
    FEFileFormat    fmt(".rvm","1.0.0.0","AVEVA RVM Model!");
    auto    reader  =   FEFileFormatHelper::queryReader(ctx,fmt);
    check(reader != nullptr,"query .rvm reader");
    if (reader != nullptr)
    {
        Objects objects =   reader->readFiles({file});
        check(objects.size() == 1,"readFiles: object count = 1");
        check(reader->progress() == real(1),"readFiles: progress reaches 1");
        Node    root    =   objects.size() == 1 ? objects[0]->cast<FENode>() : nullptr;
        check(root != nullptr,"readFiles: root is node");
        checkModel(root,statOn,"readFiles(removeMeshLeafNodes=true)",kNodesLeafRemoved);

        /// 保存为 fepj 再加载,验证参数化几何体绑定可以完整序列化
        FEFileFormat    fepjFmt(".fepj","1.0.0.0","FE Buildin Format!");
        fepjFmt._type   =   FEFileFormat::DT_Model;
        fepjFmt._mode   =   FEFileFormat::SM_FILE;
        auto    writer  =   FEFileFormatHelper::queryWriter(ctx,fepjFmt);
        check(writer != nullptr,"query .fepj writer");
        if (writer != nullptr)
        {
            const   std::filesystem::path   path    =   std::filesystem::temp_directory_path() / "rvm_import_test.fepj";
            check(writer->writeFile(objects,path.string()),"write fepj");
            printf("       fepj bytes = %llu\n",(unsigned long long)std::filesystem::file_size(path));

            auto    reloader    =   FEFileFormatHelper::queryReader(ctx,fepjFmt);
            check(reloader != nullptr,"query .fepj reader");
            if (reloader != nullptr)
            {
                Objects reloaded    =   reloader->readFiles({path.string()});
                Node    reloadRoot  =   reloaded.size() == 1 ? reloaded[0]->cast<FENode>() : nullptr;
                Stat    reloadStat;
                checkModel(reloadRoot,reloadStat,"fepj reload",statOn.nodes);
                check(reloadStat.boundMeshes == statOn.boundMeshes,"fepj geometry binding preserved");

                /// 去掉几何体绑定后重新写一份,对比参数化带来的体积收益
                for (FEMesh* mesh : reloadStat.uniqueMeshes)
                    mesh->setGeometry(nullptr);
                const   std::filesystem::path   rawPath =   std::filesystem::temp_directory_path() / "rvm_import_test_raw.fepj";
                if (writer->writeFile(reloaded,rawPath.string()))
                {
                    printf("       raw fepj bytes = %llu\n",(unsigned long long)std::filesystem::file_size(rawPath));
                }
                std::filesystem::remove(rawPath);
            }
            std::filesystem::remove(path);
        }
    }

    /// 2. 使用大写扩展名格式,内存路径读取同一文件
    FEFileFormat    fmtUpper(".RVM","1.0.0.0","AVEVA RVM Model!");
    auto    reader2 =   FEFileFormatHelper::queryReader(ctx,fmtUpper);
    check(reader2 != nullptr,"query .RVM reader (uppercase)");
    if (reader2 != nullptr)
    {
        FEReaderFile    fileReader(ctx,file.c_str());
        FEReaderHelper  helper(fileReader);
        Buffer          buffer  =   helper.read(ctx);
        fileReader.close();
        check(buffer != nullptr && buffer->length() > 0,"read buffer");

        Objects objects =   reader2->readBuffers({buffer});
        check(objects.size() == 1,"readBuffers: object count = 1");
        check(reader2->progress() == real(1),"readBuffers: progress reaches 1");
        Node    root    =   objects.size() == 1 ? objects[0]->cast<FENode>() : nullptr;
        check(root != nullptr,"readBuffers: root is node");
        Stat    stat;
        checkModel(root,stat,"readBuffers",kNodesLeafRemoved);
        check(stat.nodes == statOn.nodes,"readBuffers: node count matches readFiles");
    }

    /// 3. 全局开关 fileFormat/rvm/removeMeshLeafNodes 与外部参数覆盖:
    ///    关闭时保留完整的组 -> 基本体两层结构;参数优先于配置层
    {
        FEFileFormat    fmtSwitch(".rvm","1.0.0.0","AVEVA RVM Model!");
        Stat            statKept;

        /// 3.1 参数关闭:节点结构与旧实现一致,几何/材质/包围盒不受影响
        auto    readerKept  =   FEFileFormatHelper::queryReader(ctx,fmtSwitch);
        check(readerKept != nullptr,"query .rvm reader(leaf kept)");
        if (readerKept != nullptr)
        {
            readerKept->setParam(FEFormatRVMReader::ParamRemoveMeshLeafNodes,false);
            Objects objects =   readerKept->readFiles({file});
            Node    root    =   objects.size() == 1 ? objects[0]->cast<FENode>() : nullptr;
            checkModel(root,statKept,"readFiles(removeMeshLeafNodes=false)",kNodesLeafKept);
            check(statKept.meshes == statOn.meshes,"leaf kept: mesh count unchanged");
            check(statKept.uniqueMeshes.size() == statOn.uniqueMeshes.size(),"leaf kept: unique mesh count unchanged");
            check(statKept.materials.size() == statOn.materials.size(),"leaf kept: material count unchanged");
            check(statKept.boundMeshes == statOn.boundMeshes,"leaf kept: geometry binding unchanged");
            check(statKept.vertices == statOn.vertices,"leaf kept: vertex count unchanged");
            check(statKept.badMesh == 0,"leaf kept: all meshes valid");
            check(sameBounds(statKept,statOn),"leaf kept: world bbox unchanged");
            check(statOn.nodes < statKept.nodes,"leaf removed: node count reduced");
        }

        /// 3.2 配置层关闭(不传参数):走全局开关,应保留完整层级
        ctx.setting().get(FEFormatRVMReader::SettingRemoveMeshLeafNodes).set(false);
        auto    readerCfg   =   FEFileFormatHelper::queryReader(ctx,fmtSwitch);
        check(readerCfg != nullptr,"query .rvm reader(setting=false)");
        if (readerCfg != nullptr)
        {
            Objects objects =   readerCfg->readFiles({file});
            Node    root    =   objects.size() == 1 ? objects[0]->cast<FENode>() : nullptr;
            Stat    statCfg;
            checkModel(root,statCfg,"readFiles(setting=false)",kNodesLeafKept);
        }

        /// 3.3 参数优先于配置层:配置关闭时参数 true 仍移除叶子节点
        auto    readerParam =   FEFileFormatHelper::queryReader(ctx,fmtSwitch);
        check(readerParam != nullptr,"query .rvm reader(setting=false,param=true)");
        if (readerParam != nullptr)
        {
            readerParam->setParam(FEFormatRVMReader::ParamRemoveMeshLeafNodes,true);
            Objects objects =   readerParam->readFiles({file});
            Node    root    =   objects.size() == 1 ? objects[0]->cast<FENode>() : nullptr;
            Stat    statParam;
            checkModel(root,statParam,"readFiles(setting=false,param=true)",kNodesLeafRemoved);
        }

        /// 恢复配置层默认值,避免把测试写入的 App 层差异落盘到应用 cfg
        ctx.setting().reset(FEFormatRVMReader::SettingRemoveMeshLeafNodes);
    }

    /// 4. 参数化基本体 UV 开关:默认不生成;参数开启后按 half2(UV 缩放 0~1)生成
    {
        /// 统计绑定几何体的参数化网格上 UV 属性数量
        auto    countParametricUV   =   [](const Stat& stat,size_t& bound,size_t& withUV,size_t& uvHalf)
        {
            bound   =   0;
            withUV  =   0;
            uvHalf  =   0;
            for (FEMesh* mesh : stat.uniqueMeshes)
            {
                if (mesh->geometry() == nullptr)
                    continue;
                ++  bound;
                auto*   uv  =   mesh->get(FEAttribute(IS_VERTEX_TEXCOORD0));
                if (uv == nullptr)
                    continue;
                ++  withUV;
                if (uv->attr().format() == FMT_R16G16_FLOAT)
                    ++  uvHalf;
            }
        };
        FEFileFormat    fmtUV(".rvm","1.0.0.0","AVEVA RVM Model!");
        auto    readerOff   =   FEFileFormatHelper::queryReader(ctx,fmtUV);
        check(readerOff != nullptr,"query .rvm reader(uv off)");
        if (readerOff != nullptr)
        {
            Objects objects =   readerOff->readFiles({file});
            Node    root    =   objects.size() == 1 ? objects[0]->cast<FENode>() : nullptr;
            Stat    stat;
            collect(root,mat4r(real(1.0)),stat);
            size_t  bound   =   0;
            size_t  withUV  =   0;
            size_t  uvHalf  =   0;
            countParametricUV(stat,bound,withUV,uvHalf);
            check(bound > 0,"parametric meshes exist");
            check(withUV == 0,"parametric uv disabled by default");
        }
        auto    readerOn    =   FEFileFormatHelper::queryReader(ctx,fmtUV);
        check(readerOn != nullptr,"query .rvm reader(uv on)");
        if (readerOn != nullptr)
        {
            readerOn->setParam(FEFormatRVMReader::ParamParametricUV,true);
            Objects objects =   readerOn->readFiles({file});
            Node    root    =   objects.size() == 1 ? objects[0]->cast<FENode>() : nullptr;
            Stat    stat;
            collect(root,mat4r(real(1.0)),stat);
            size_t  bound   =   0;
            size_t  withUV  =   0;
            size_t  uvHalf  =   0;
            countParametricUV(stat,bound,withUV,uvHalf);
            check(bound > 0 && withUV == bound,"parametric uv enabled by param");
            check(uvHalf == bound,"parametric uv format = half2");
        }
    }

    /// 5. .ATT 属性文件:解析记录并按节点名挂接 FEProperty 组件
    {
        const   String  att =
            "CADC_Attributes_File v1.0 , start: NEW , end: END , name_end: := , sep: &end&\n"
            "NEW Header Information\n"
            "  Source:= PDMS Data &end& Date:= 30 Nov 2021 &end& Time:= 09:34\n"
            "END\n"
            "  NEW /ROOT\n"
            "         TYPE:=  SITE\n"
            "         \xCE\xBB\xBA\xC5:=  /ROOT\n"
            "END\n"
            "  NEW /ROOT/CHILD\n"
            "         TYPE:=  ZONE\n"
            "         \xD7\xF8\xB1\xEA:=  E 1mm N 2mm U 3mm\n"
            "END\n";
        Buffer  buffer  =   new FEBuffer(ctx);
        buffer->cInfo()._buffer.assign(att.begin(),att.end());

        auto    attReader   =   new FEFormatATTReader(ctx);
        Objects properties  =   attReader->readBuffers({buffer});
        check(properties.size() == 2,"ATT: record count = 2 (header skipped)");
        check(attReader->progress() == real(1),"ATT: progress reaches 1");

        FEProperty* rootProp    =   properties.empty() ? nullptr : properties[0]->cast<FEProperty>();
        check(rootProp != nullptr && rootProp->code() == "/ROOT","ATT: code = NEW name");
        const   auto*   typeVal =   rootProp != nullptr ? rootProp->values().isExist("TYPE") : nullptr;
        check(typeVal != nullptr && std::get<String>(typeVal->value()) == "SITE","ATT: key/value kept");
        /// 键为 GBK 的"位号",读取后应转为 UTF-8
        const   auto*   nameKey =   rootProp != nullptr ? rootProp->values().isExist("\xE4\xBD\x8D\xE5\x8F\xB7") : nullptr;
        check(nameKey != nullptr && std::get<String>(nameKey->value()) == "/ROOT","ATT: GBK -> UTF-8");
        check(properties.size() > 1 && properties[1]->cast<FEProperty>() != nullptr
           && properties[1]->cast<FEProperty>()->code() == "/ROOT/CHILD","ATT: nested record name");

        Node    root    =   new FENode(ctx);
        root->setName("/ROOT");
        Node    child   =   new FENode(ctx);
        child->setName("/ROOT/CHILD");
        root->addChild(child);
        check(FEFormatATTReader::attach(root,properties) == 2,"ATT: attach by node name");
        check(root->objects<FEProperty>().size() == 1
           && child->objects<FEProperty>().size() == 1,"ATT: FEProperty as component");
    }

    scene->destroy();
    scene   =   nullptr;
    pScene  =   nullptr;
    app->destroy();

    printf("=== %d passed, %d failed ===\n",g_pass,g_fail);
    return  g_fail == 0 ? 0 : 1;
}
