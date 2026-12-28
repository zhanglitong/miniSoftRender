/// test.tool.optimize
/// 空叶子清理测试(纯 CPU,不需要显卡):
///   1. 无 Mesh 的整条父链从叶子到入口根完整删除
///   2. 仍有有效 Mesh 的父节点保留,其空叶子与空父链照常清理
///   3. 空壳 Mesh 视为无效;功能组件宿主与蒙皮骨骼节点保留
///   4. 开关关闭时不修改树;重复执行结果稳定

#include    <cstdio>
#include    <filesystem>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/fileFormat/model/fepj/FEFormatFepjReader.hpp"
#include    "../../inc/fileFormat/model/fepj/FEFormatFepjWriter.hpp"
#include    "../../inc/mesh/FEMeshBuilder.hpp"
#include    "../../inc/skin/asset/FESkin.hpp"
#include    "FEModelOptimizer.hpp"

using   namespace   FE;

namespace
{
    int g_pass  =   0;
    int g_fail  =   0;

    /// <summary>
    /// 输出单项检查结果
    /// </summary>
    /// <param name="ok">检查是否通过</param>
    /// <param name="label">用例说明</param>
    void    check(bool ok,const char* label)
    {
        if (ok)
        {
            ++  g_pass;
            std::printf("[PASS] %s\n",label);
        }
        else
        {
            ++  g_fail;
            std::printf("[FAIL] %s\n",label);
        }
        std::fflush(stdout);
    }

    /// <summary>
    /// 构造最小有效三角形网格
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    /// <returns>包含位置/法线/UV 与三角形图元的网格</returns>
    Mesh    makeTriangle(FEContext& ctx)
    {
        const   floats  positions   =   {   0.0f,0.0f,0.0f,
                                            1.0f,0.0f,0.0f,
                                            0.0f,1.0f,0.0f  };
        const   floats  normals     =   {   0.0f,0.0f,1.0f,
                                            0.0f,0.0f,1.0f,
                                            0.0f,0.0f,1.0f  };
        const   floats  uvs         =   {   0.0f,0.0f,
                                            1.0f,0.0f,
                                            0.0f,1.0f       };
        const   uints   indices     =   {   0,1,2 };
        const   Attrs   attrs       =   {
            FEAttribute(IS_VERTEX_POS,      FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_NOR,      FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_TEXCOORD0,FMT_R32G32_FLOAT)
        };
        return  FEMeshBuilder::makeMesh(ctx,attrs,positions,normals,{},uvs,indices);
    }

    /// <summary>
    /// 创建无 Mesh 的命名节点
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    /// <param name="name">节点名</param>
    /// <returns>新节点</returns>
    Node    makeEmptyNode(FEContext& ctx,const char* name)
    {
        Node    node    =   new FENode(ctx);
        node->setName(name);
        return  node;
    }

    /// <summary>
    /// 创建带有效三角形 Mesh 的节点
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    /// <param name="name">节点名</param>
    /// <returns>新节点</returns>
    Node    makeMeshNode(FEContext& ctx,const char* name)
    {
        Node    node    =   makeEmptyNode(ctx,name);
        node->setMesh(makeTriangle(ctx).get());
        return  node;
    }

    /// <summary>
    /// 统计当前可达树中的节点数量(共享节点按遍历出现次数计)
    /// </summary>
    /// <param name="node">当前节点</param>
    /// <returns>节点及全部后代的出现次数</returns>
    uint32  countTree(const FENode* node)
    {
        if (node == nullptr)
            return  0;
        uint32  result  =   1;
        for (const auto& child : node->children())
            result  +=  countTree(child.get());
        return  result;
    }

    /// <summary>
    /// 构造一条 root -> branch -> leaf 的全空链
    /// </summary>
    /// <param name="ctx">渲染上下文</param>
    /// <param name="root">根节点输出</param>
    /// <param name="branch">中间节点输出</param>
    /// <param name="leaf">叶子节点输出</param>
    void    buildEmptyChain(FEContext& ctx,Node& root,Node& branch,Node& leaf)
    {
        root    =   makeEmptyNode(ctx,"root");
        branch  =   makeEmptyNode(ctx,"branch");
        leaf    =   makeEmptyNode(ctx,"leaf");
        root->addChild(branch);
        branch->addChild(leaf);
    }

    /// <summary>
    /// 默认选项只启用空叶子清理,隔离参数化/去重对用例的影响
    /// </summary>
    /// <returns>仅空叶子清理开启的优化选项</returns>
    OptimizeOption  cleanupOnlyOption()
    {
        OptimizeOption  option;
        option._param   =   false;
        option._dedup   =   false;
        return  option;
    }
}

int     main(int,char**)
{
    FEContext&  ctx =   FEContext::instance();

    /// 1. 整条链都没有 Mesh:leaf、branch、root 必须全部从入口移除。
    {
        Node    root,branch,leaf;
        buildEmptyChain(ctx,root,branch,leaf);
        Objects entries =   {   Object(root) };

        const   OptimizeStats   stats   =   FEModelOptimizer::optimize(entries,cleanupOnlyOption());
        check(entries.empty(),"all-empty chain: root entry removed");
        check(stats._emptyNodesRemoved == 3,"all-empty chain: exactly 3 nodes removed");
        check(stats._nodes == 3 && stats._nodesAfter == 0,"all-empty chain: before/after node counts");
        check(stats._removedMeshRefs == 0 && stats._removedMeshes == 0,"all-empty chain: no Mesh counted");
    }

    /// 2. 根有有效 Mesh,其下两条空链全部清理;根必须保留。
    {
        Node    root    =   makeMeshNode(ctx,"mesh-root");
        Node    left    =   makeEmptyNode(ctx,"left-empty");
        Node    leftLeaf=   makeEmptyNode(ctx,"left-leaf");
        Node    right   =   makeEmptyNode(ctx,"right-empty");
        root->addChild(left);
        left->addChild(leftLeaf);
        root->addChild(right);
        Objects entries =   {   Object(root) };

        const   OptimizeStats   stats   =   FEModelOptimizer::optimize(entries,cleanupOnlyOption());
        check(entries.size() == 1 && entries[0].get() == root.get(),"mesh root: entry retained");
        check(root->children().empty(),"mesh root: both empty chains removed");
        check(stats._emptyNodesRemoved == 3,"mesh root: 3 descendants removed");
        check(stats._nodes == 4 && stats._nodesAfter == 1,"mesh root: node counts 4 -> 1");
        check(stats._removedMeshRefs == 0 && stats._removedMeshes == 0,"mesh root: live Mesh retained");
    }

    /// 3. 父节点自身有空壳 Mesh(无顶点/图元),子节点删除后父节点也应删除。
    {
        Node    root    =   makeEmptyNode(ctx,"shell-root");
        Node    shell   =   makeEmptyNode(ctx,"shell-mesh");
        shell->setMesh(new FEMesh(ctx));
        Node    leaf    =   makeEmptyNode(ctx,"leaf");
        root->addChild(shell);
        shell->addChild(leaf);
        Objects entries =   {   Object(root) };

        const   OptimizeStats   stats   =   FEModelOptimizer::optimize(entries,cleanupOnlyOption());
        check(entries.empty(),"empty Mesh shell: full chain removed");
        check(stats._emptyNodesRemoved == 3,"empty Mesh shell: shell node counted as empty");
        check(stats._removedMeshRefs == 1 && stats._removedMeshes == 1,
              "empty Mesh shell: one detached Mesh reference reported");
    }

    /// 4. 即使带有功能组件,只要无有效 Mesh 且成为空叶子,也按需求删除。
    {
        Node    root    =   makeEmptyNode(ctx,"component-root");
        Node    animated=   makeEmptyNode(ctx,"animated");
        Node    joint   =   makeEmptyNode(ctx,"joint");
        FESkin*     skin    =   new FESkin(ctx);
        animated->addComponent(Component(skin));
        SkeletonPtr skinData    =   new FESkeleton(ctx);
        FEBone      bone;
        bone.node   =   joint;
        skinData->bones().push_back(bone);
        skin->setData(skinData);
        animated->addChild(joint);
        root->addChild(animated);
        Objects entries =   {   Object(root) };

        const   OptimizeStats   stats   =   FEModelOptimizer::optimize(entries,cleanupOnlyOption());
        check(entries.empty(),"component/bone: empty chain fully removed");
        check(stats._emptyNodesRemoved == 3,"component/bone: component does not retain empty nodes");
    }

    /// 5. 关闭开关后即使整链为空也不改树。
    {
        Node    root,branch,leaf;
        buildEmptyChain(ctx,root,branch,leaf);
        Objects entries =   {   Object(root) };
        OptimizeOption  option  =   cleanupOnlyOption();
        option._removeEmptyLeaves   =   false;

        const   OptimizeStats   stats   =   FEModelOptimizer::optimize(entries,option);
        check(entries.size() == 1 && countTree(root.get()) == 3,"disabled: tree unchanged");
        check(stats._emptyNodesRemoved == 0 && stats._nodesAfter == 3,"disabled: zero removals");
    }

    /// 6. 对保留下来的混合树再执行一次,不应继续删除或重复计数。
    {
        Node    root    =   makeMeshNode(ctx,"root");
        Node    empty   =   makeEmptyNode(ctx,"empty");
        root->addChild(empty);
        Objects entries =   {   Object(root) };

        const   OptimizeStats   first   =   FEModelOptimizer::optimize(entries,cleanupOnlyOption());
        const   OptimizeStats   second  =   FEModelOptimizer::optimize(entries,cleanupOnlyOption());
        check(first._emptyNodesRemoved == 1 && root->children().empty(),"idempotent: first cleanup");
        check(second._emptyNodesRemoved == 0 && second._nodesAfter == 1,"idempotent: second cleanup removes 0");
    }

    /// 7. 重复入口指向同一空树:入口均移除,节点与 Mesh 引用统计不重复。
    {
        Node    root,branch,leaf;
        buildEmptyChain(ctx,root,branch,leaf);
        Objects entries =   {   Object(root),Object(root) };

        const   OptimizeStats   stats   =   FEModelOptimizer::optimize(entries,cleanupOnlyOption());
        check(entries.empty(),"shared entry: both empty roots removed");
        check(stats._emptyNodesRemoved == 3,"shared entry: nodes counted exactly once");
    }

    /// 8. 文件往返:全空入口从 objects 移除后,写出的文件重新读取应为空场景。
    {
        namespace   fs  =   std::filesystem;
        Node    root,branch,leaf;
        buildEmptyChain(ctx,root,branch,leaf);
        Objects entries =   {   Object(root) };
        FEModelOptimizer::optimize(entries,cleanupOnlyOption());

        FEFormatFepjWriter  writer(ctx);
        FEFormatFepjReader  reader(ctx);
        const   fs::path    path    =   fs::temp_directory_path() / "fe_test_optimize_empty.fepj";
        std::error_code     code;
        fs::remove(path,code);
        const   bool    written =   writer.writeFile(entries,path.string());
        check(written && fs::exists(path),"file roundtrip: empty scene writes");
        if (written)
        {
            Objects loaded =   reader.readFiles({path.string()});
            check(loaded.empty(),"file roundtrip: no empty root reappears on load");
        }
        fs::remove(path,code);
    }

    std::printf("\n%d passed, %d failed\n",g_pass,g_fail);
    return  g_fail == 0 ? 0 : 1;
}
