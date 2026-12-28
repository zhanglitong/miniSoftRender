/// test.mesh.dedup
/// Mesh 去重测试(纯 CPU,不需要显卡):
///   1. 内容相同、节点变换不同的网格合并为同一对象
///   2. 内容不同的网格不合并
///   3. 蒙皮节点引用的网格不参与合并
///   4. 重复执行幂等,统计字段正确
///   5. 变换匹配:平移/缩放/旋转/相似副本合并,镜像/UV/超范围缩放/拓扑不同不合并
///   6. 1000 个同尺寸 box 的压力用例:仅旋转姿态不同,合并后世界坐标不变

#include    <cstdio>
#include    <cmath>
#include    <chrono>
#include    <algorithm>
#include    <unordered_set>
#include    <vector>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/mesh/FEMesh.hpp"
#include    "../../inc/mesh/FEMeshBuilder.hpp"
#include    "../../inc/mesh/FEMeshOptimizer.hpp"
#include    "../../inc/node/FENode.hpp"
#include    "../../inc/skin/asset/FESkin.hpp"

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

    /// <summary>
    /// 构造一个四边形网格;variant 改变一个顶点位置,用于制造内容差异
    /// </summary>
    Mesh    makeQuad(FEContext& ctx,bool variant = false)
    {
        floats  poss    =   {   0.0f,0.0f,0.0f,
                                1.0f,0.0f,0.0f,
                                1.0f,1.0f,0.0f,
                                0.0f,1.0f,0.0f  };
        floats  nors    =   {   0.0f,0.0f,1.0f,
                                0.0f,0.0f,1.0f,
                                0.0f,0.0f,1.0f,
                                0.0f,0.0f,1.0f  };
        floats  uvs     =   {   0.0f,0.0f,
                                1.0f,0.0f,
                                1.0f,1.0f,
                                0.0f,1.0f      };
        uints   indices =   {   0,1,2,
                                0,2,3           };
        if (variant)
            poss[0]     =   0.25f;
        const   Attrs   attrs   =   {
            FEAttribute(IS_VERTEX_POS,      FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_NOR,      FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_TEXCOORD0,FMT_R32G32_FLOAT)
        };
        return  FEMeshBuilder::makeMesh(ctx,attrs,poss,nors,{},uvs,indices);
    }

    /// <summary>
    /// 用 3x3 旋转 / 均匀缩放 / 平移烘焙四边形(法线同步烘焙);
    /// uvOffset 用于制造 UV 差异,indices 用于制造拓扑差异
    /// </summary>
    Mesh    bakeQuad(FEContext& ctx,const floats& basePos,const floats& baseNor,
                     const double R[9],double scale,const double t[3],
                     float uvOffset = 0.0f,const uints& indices = {0,1,2,0,2,3})
    {
        floats  poss(12);
        floats  nors(12);
        for (int i = 0; i < 4; ++i)
        {
            const   double  x   =   basePos[i*3+0];
            const   double  y   =   basePos[i*3+1];
            const   double  z   =   basePos[i*3+2];
            poss[i*3+0] =   float((R[0]*x + R[1]*y + R[2]*z) * scale + t[0]);
            poss[i*3+1] =   float((R[3]*x + R[4]*y + R[5]*z) * scale + t[1]);
            poss[i*3+2] =   float((R[6]*x + R[7]*y + R[8]*z) * scale + t[2]);

            const   double  nx  =   baseNor[i*3+0];
            const   double  ny  =   baseNor[i*3+1];
            const   double  nz  =   baseNor[i*3+2];
            nors[i*3+0] =   float(R[0]*nx + R[1]*ny + R[2]*nz);
            nors[i*3+1] =   float(R[3]*nx + R[4]*ny + R[5]*nz);
            nors[i*3+2] =   float(R[6]*nx + R[7]*ny + R[8]*nz);
        }
        floats  uvs     =   {   0.0f+uvOffset,0.0f,
                                1.0f+uvOffset,0.0f,
                                1.0f+uvOffset,1.0f,
                                0.0f+uvOffset,1.0f  };
        const   Attrs   attrs   =   {
            FEAttribute(IS_VERTEX_POS,      FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_NOR,      FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_TEXCOORD0,FMT_R32G32_FLOAT)
        };
        return  FEMeshBuilder::makeMesh(ctx,attrs,poss,nors,{},uvs,indices);
    }

    /// <summary>
    /// 读取网格位置属性
    /// </summary>
    bool    readPositions(const FEMesh& mesh,std::vector<real3>& out)
    {
        out.clear();
        for (const auto& var : mesh.buffers())
        {
            if (var.attr().slot() != IS_VERTEX_POS || var.data() == nullptr)
                continue;
            const   float*  data    =   (const float*)var.data();
            const   uint32  count   =   var.count();
            for (uint32 i = 0; i < count; ++i)
                out.emplace_back(real3(data[i*3+0],data[i*3+1],data[i*3+2]));
            return  true;
        }
        return  false;
    }

    /// <summary>
    /// 节点当前世界坐标下的顶点位置
    /// </summary>
    bool    worldPositions(FENode* node,std::vector<real3>& out)
    {
        out.clear();
        auto    mesh    =   node->mesh();
        if (mesh == nullptr)
            return  false;
        std::vector<real3>  local;
        if (!readPositions(*mesh,local))
            return  false;
        const   mat4r   world   =   node->globalTransform();
        for (const auto& p : local)
        {
            const   real4   q   =   world * real4(p,real(1.0));
            out.emplace_back(real3(q));
        }
        return  true;
    }

    /// <summary>
    /// 欧拉角(度)转 3x3 旋转矩阵,R = Rz * Ry * Rx
    /// </summary>
    void    eulerMatrix(double dx,double dy,double dz,double R[9])
    {
        const   double  k   =   3.14159265358979323846 / 180.0;
        const   double  cx  =   std::cos(dx*k);
        const   double  sx  =   std::sin(dx*k);
        const   double  cy  =   std::cos(dy*k);
        const   double  sy  =   std::sin(dy*k);
        const   double  cz  =   std::cos(dz*k);
        const   double  sz  =   std::sin(dz*k);
        R[0] =  cz*cy;
        R[1] =  cz*sy*sx - sz*cx;
        R[2] =  cz*sy*cx + sz*sx;
        R[3] =  sz*cy;
        R[4] =  sz*sy*sx + cz*cx;
        R[5] =  sz*sy*cx - cz*sx;
        R[6] = -sy;
        R[7] =  cy*sx;
        R[8] =  cy*cx;
    }

    /// <summary>
    /// 烘焙一个轴对齐 cube:先按 S 逐轴缩放,再旋转 R,最后平移 t;
    /// 法线用逆转置缩放保证非均匀尺寸下仍然正确
    /// </summary>
    Mesh    bakeBox(FEContext& ctx,const double S[3],const double R[9],const double t[3])
    {
        floats  poss;
        floats  nors;
        floats  uvs;
        poss.reserve(24);
        nors.reserve(24);
        uvs.reserve(16);
        for (int i = 0; i < 8; ++i)
        {
            const   double  sx  =   (i & 1) ?  0.5 : -0.5;
            const   double  sy  =   (i & 2) ?  0.5 : -0.5;
            const   double  sz  =   (i & 4) ?  0.5 : -0.5;

            const   double  px  =   sx * S[0];
            const   double  py  =   sy * S[1];
            const   double  pz  =   sz * S[2];
            poss.emplace_back(float(R[0]*px + R[1]*py + R[2]*pz + t[0]));
            poss.emplace_back(float(R[3]*px + R[4]*py + R[5]*pz + t[1]));
            poss.emplace_back(float(R[6]*px + R[7]*py + R[8]*pz + t[2]));

            double  nx  =   sx / S[0];
            double  ny  =   sy / S[1];
            double  nz  =   sz / S[2];
            const   double  len =   std::sqrt(nx*nx + ny*ny + nz*nz);
            nx /= len;  ny /= len;  nz /= len;
            nors.emplace_back(float(R[0]*nx + R[1]*ny + R[2]*nz));
            nors.emplace_back(float(R[3]*nx + R[4]*ny + R[5]*nz));
            nors.emplace_back(float(R[6]*nx + R[7]*ny + R[8]*nz));

            uvs.emplace_back(float(i & 1));
            uvs.emplace_back(float((i >> 1) & 1));
        }
        const   uints   indices =   {   0,1,3, 0,3,2,  4,6,7, 4,7,5,
                                        0,4,5, 0,5,1,  2,3,7, 2,7,6,
                                        0,2,6, 0,6,4,  1,5,7, 1,7,3 };
        const   Attrs   attrs   =   {
            FEAttribute(IS_VERTEX_POS,      FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_NOR,      FMT_R32G32B32_FLOAT),
            FEAttribute(IS_VERTEX_TEXCOORD0,FMT_R32G32_FLOAT)
        };
        return  FEMeshBuilder::makeMesh(ctx,attrs,poss,nors,{},uvs,indices);
    }
};

int     main(int,char**)
{
    FEContext&  ctx =   FEContext::instance();

    Node    root    =   new FENode(ctx);
    root->setName("root");

    /// 1. 三个内容相同、变换不同的节点(每个节点各自持有一份网格对象)
    Mesh    meshes[3];
    for (int i = 0; i < 3; ++i)
    {
        Node    node    =   new FENode(ctx);
        Mesh    mesh    =   makeQuad(ctx);
        meshes[i]       =   mesh;
        node->setMesh(mesh.get());
        node->setLocalTranslation(real3(real(i) * 10.0f,0.0f,0.0f));
        node->setLocalEuler(real3(0.0f,0.0f,real(i) * 45.0f));
        node->setLocalScaling(real3(real(1.0f + i)));
        root->addChild(node);
    }
    check(meshes[0] != meshes[1] && meshes[1] != meshes[2],"before: meshes are distinct objects");

    /// 2. 内容不同的网格
    Node    diffNode    =   new FENode(ctx);
    Mesh    diffMesh    =   makeQuad(ctx,true);
    diffNode->setMesh(diffMesh.get());
    root->addChild(diffNode);

    /// 3. 蒙皮节点:网格内容与上面相同,但不允许合并
    Node    skinNode    =   new FENode(ctx);
    Mesh    skinMesh    =   makeQuad(ctx);
    skinNode->setMesh(skinMesh.get());
    FESkin* skin        =   new FESkin(ctx);
    skinNode->addComponent(Component(skin));
    root->addChild(skinNode);

    MeshDedupStats  stats   =   FEMeshOptimizer::dedup(root,false);
    check(root->children()[0]->mesh().get() == meshes[0].get(),"duplicate 0 keeps canonical mesh");
    check(root->children()[1]->mesh().get() == meshes[0].get(),"duplicate 1 merged into canonical");
    check(root->children()[2]->mesh().get() == meshes[0].get(),"duplicate 2 merged into canonical");
    check(diffNode->mesh().get() == diffMesh.get(),"different content is not merged");
    check(skinNode->mesh().get() == skinMesh.get(),"skinned mesh is not merged");
    check(skinNode->mesh().get() != meshes[0].get(),"skinned mesh stays separate from canonical");

    check(stats._nodes == 6,"stats: node count = 6 (root + 5 children)");
    check(stats._meshRefs == 5,"stats: mesh refs = 5");
    check(stats._mergedRefs == 2,"stats: merged refs = 2");
    check(stats._uniqueMeshes == 3,"stats: unique meshes = 3 (canonical + diff + skinned)");
    check(stats._bytesSaved > 0,"stats: saved bytes > 0");
    check(stats._bytesBefore > stats._bytesSaved,"stats: bytesBefore > bytesSaved");

    /// 4. 幂等:再执行一次不应再合并
    MeshDedupStats  again   =   FEMeshOptimizer::dedup(root,false);
    check(again._mergedRefs == 0,"second pass is idempotent");

    /// ============ 5. 变换匹配(Phase 2) ============
    {
        const   floats  basePos =   {   0.0f,0.0f,0.0f,
                                        1.0f,0.0f,0.0f,
                                        1.0f,1.0f,0.0f,
                                        0.0f,1.0f,0.0f  };
        const   floats  baseNor =   {   0.0f,0.0f,1.0f,
                                        0.0f,0.0f,1.0f,
                                        0.0f,0.0f,1.0f,
                                        0.0f,0.0f,1.0f  };
        const   double  I3[9]       =   {   1.0,0.0,0.0, 0.0,1.0,0.0, 0.0,0.0,1.0 };
        const   double  rx90[9]     =   {   1.0,0.0,0.0, 0.0,0.0,-1.0, 0.0,1.0,0.0 };
        const   double  rz30[9]     =   {   0.8660254037844386,-0.5,0.0,
                                            0.5,0.8660254037844386,0.0,
                                            0.0,0.0,1.0 };
        const   double  mirrorX[9]  =   {  -1.0,0.0,0.0, 0.0,1.0,0.0, 0.0,0.0,1.0 };
        const   double  zeroT[3]    =   {   0.0,0.0,0.0 };
        const   double  tTrans[3]   =   {   5.0,3.0,2.0 };
        const   double  tScale[3]   =   {   1.0,1.0,1.0 };
        const   double  tRot[3]     =   {   0.0,2.0,0.0 };
        const   double  tSim[3]     =   {   3.0,0.0,0.0 };

        Node    root2   =   new FENode(ctx);
        root2->setName("transform-root");

        Node    tnodes[9];
        Mesh    tmeshes[9];

        auto    addCase =   [&](int index,Mesh mesh,const real3& pos,const real3& euler)
        {
            tmeshes[index]  =   mesh;
            tnodes[index]   =   new FENode(ctx);
            tnodes[index]->setMesh(mesh.get());
            tnodes[index]->setLocalTranslation(pos);
            tnodes[index]->setLocalEuler(euler);
            root2->addChild(tnodes[index]);
        };

        /// 0. 基准网格
        addCase(0,makeQuad(ctx),real3(0.0f),real3(0.0f));
        /// 1. 平移副本(节点本身还带位置/旋转)
        addCase(1,bakeQuad(ctx,basePos,baseNor,I3,1.0,tTrans),
                real3(1.0f,2.0f,3.0f),real3(0.0f,0.0f,15.0f));
        /// 2. 缩放副本
        addCase(2,bakeQuad(ctx,basePos,baseNor,I3,2.0,tScale),
                real3(-2.0f,1.0f,0.5f),real3(0.0f,0.0f,-20.0f));
        /// 3. 旋转副本(绕 X 90°,法线同步烘焙)
        addCase(3,bakeQuad(ctx,basePos,baseNor,rx90,1.0,tRot),
                real3(3.0f,-1.0f,2.0f),real3(0.0f,45.0f,0.0f));
        /// 4. 相似变换副本(绕 Z 30° + 1.5 倍)
        addCase(4,bakeQuad(ctx,basePos,baseNor,rz30,1.5,tSim),
                real3(-1.0f,-2.0f,4.0f),real3(10.0f,0.0f,0.0f));
        /// 5. 不同形状
        addCase(5,makeQuad(ctx,true),real3(0.0f),real3(0.0f));
        /// 6. UV 不同
        addCase(6,bakeQuad(ctx,basePos,baseNor,I3,1.0,tTrans,0.25f),
                real3(0.0f),real3(0.0f));
        /// 7. 缩放超出允许范围
        addCase(7,bakeQuad(ctx,basePos,baseNor,I3,200.0,tTrans),
                real3(0.0f),real3(0.0f));
        /// 8. 拓扑不同(索引顺序不同)
        addCase(8,bakeQuad(ctx,basePos,baseNor,I3,1.0,tTrans,0.0f,uints{0,1,2,1,2,3}),
                real3(0.0f),real3(0.0f));

        root2->updateTransform(0.0,true);
        std::vector<real3>  tbefore[4];
        for (int i = 0; i < 4; ++i)
            worldPositions(tnodes[i+1].get(),tbefore[i]);

        MeshDedupOption opt;
        opt._matchTransform  =   true;
        MeshDedupStats  stats2  =   FEMeshOptimizer::dedup(root2,opt,false);

        check(tnodes[1]->mesh().get() == tmeshes[0].get(),"translate copy merged");
        check(tnodes[2]->mesh().get() == tmeshes[0].get(),"scale copy merged");
        check(tnodes[3]->mesh().get() == tmeshes[0].get(),"rotate copy merged");
        check(tnodes[4]->mesh().get() == tmeshes[0].get(),"similarity copy merged");
        check(tnodes[5]->mesh().get() == tmeshes[5].get(),"different shape is not merged");
        check(tnodes[6]->mesh().get() == tmeshes[6].get(),"different uv is not merged");
        check(tnodes[7]->mesh().get() == tmeshes[7].get(),"out-of-range scale is not merged");
        check(tnodes[8]->mesh().get() == tmeshes[8].get(),"different topology is not merged");

        check(stats2._translatedMerged == 1,"stats: translated = 1");
        check(stats2._scaledMerged     == 1,"stats: scaled = 1");
        check(stats2._rotatedMerged    == 1,"stats: rotated = 1");
        check(stats2._similarityMerged == 1,"stats: similarity = 1");
        check(stats2._mergedRefs       == 4,"stats: transform merged refs = 4");
        check(stats2._matchRejected    >= 1,"stats: rejected attempts >= 1");
        check(stats2._maxResidual      <= opt._tolerance,"stats: max residual within tolerance");

        /// 合并后世界坐标必须保持不变
        root2->updateTransform(0.0,true);
        bool    same    =   true;
        real    maxErr  =   0.0f;
        for (int i = 0; i < 4; ++i)
        {
            std::vector<real3>  after;
            if (!worldPositions(tnodes[i+1].get(),after) || after.size() != tbefore[i].size())
            {
                same    =   false;
                break;
            }
            for (size_t k = 0; k < after.size(); ++k)
            {
                const   real3   d   =   after[k] - tbefore[i][k];
                const   real    e   =   std::max(std::fabs(d.x),std::max(std::fabs(d.y),std::fabs(d.z)));
                if (e > maxErr)
                    maxErr  =   e;
            }
        }
        check(same && maxErr < 1e-3f,"merged nodes keep world positions");

        /// 镜像副本必须被拒绝(拓扑/UV 相同,但无法用真旋转重合)
        const   floats  irrPos  =   {   0.0f,0.0f,0.0f,
                                        1.0f,0.0f,0.0f,
                                        1.0f,0.7f,0.0f,
                                        0.2f,1.0f,0.0f  };
        Node    root3   =   new FENode(ctx);
        Node    irrNode =   new FENode(ctx);
        Mesh    irrMesh =   bakeQuad(ctx,irrPos,baseNor,I3,1.0,zeroT);
        irrNode->setMesh(irrMesh.get());
        root3->addChild(irrNode);

        Node    mirrorNode  =   new FENode(ctx);
        Mesh    mirrorMesh  =   bakeQuad(ctx,irrPos,baseNor,mirrorX,1.0,zeroT);
        mirrorNode->setMesh(mirrorMesh.get());
        root3->addChild(mirrorNode);

        MeshDedupStats  stats3  =   FEMeshOptimizer::dedup(root3,opt,false);
        check(mirrorNode->mesh().get() == mirrorMesh.get(),"mirrored copy is not merged");
        check(stats3._mergedRefs == 0,"stats: mirror produces no merge");
    }

    /// ============ 6. 1000 个同尺寸、仅旋转姿态不同的 box ============
    {
        /// 尺寸统一,只有旋转与位置不同
        const   double  size[3] =   { 1.2,1.0,0.8 };
        const   int     total   =   1000;

        Node    root4   =   new FENode(ctx);
        std::vector<Node>   boxNodes;
        boxNodes.reserve(total);
        for (int i = 0; i < total; ++i)
        {
            const   double  angX    =   double((i * 37)  % 360);
            const   double  angY    =   double((i * 71)  % 360);
            const   double  angZ    =   double((i * 113) % 360);
            const   double  t[3]    =   {   double((i * 13) % 200 - 100) * 0.5,
                                            double((i * 17) % 200 - 100) * 0.5,
                                            double((i * 19) % 200 - 100) * 0.5 };
            double  R[9];
            eulerMatrix(angX,angY,angZ,R);

            Node    node    =   new FENode(ctx);
            node->setMesh(bakeBox(ctx,size,R,t).get());
            root4->addChild(node);
            boxNodes.emplace_back(node);
        }

        root4->updateTransform(0.0,true);
        std::vector<std::vector<real3>> before(total);
        for (int i = 0; i < total; ++i)
            worldPositions(boxNodes[size_t(i)].get(),before[size_t(i)]);

        MeshDedupOption opt;
        opt._matchTransform  =   true;
        const   auto    begin   =   std::chrono::high_resolution_clock::now();
        MeshDedupStats  stats4  =   FEMeshOptimizer::dedup(root4,opt,false);
        const   auto    end     =   std::chrono::high_resolution_clock::now();
        const   double  ms      =   std::chrono::duration<double,std::milli>(end - begin).count();

        /// 合并后世界坐标必须保持不变
        root4->updateTransform(0.0,true);
        real    maxErr  =   0.0f;
        for (int i = 0; i < total; ++i)
        {
            std::vector<real3>  after;
            if (!worldPositions(boxNodes[size_t(i)].get(),after) || after.size() != before[size_t(i)].size())
            {
                maxErr  =   1e9f;
                break;
            }
            for (size_t k = 0; k < after.size(); ++k)
            {
                const   real3   d   =   after[k] - before[size_t(i)][k];
                const   real    e   =   std::max(std::fabs(d.x),std::max(std::fabs(d.y),std::fabs(d.z)));
                if (e > maxErr)
                    maxErr  =   e;
            }
        }

        std::unordered_set<FEMesh*> uniqueMeshes;
        for (int i = 0; i < total; ++i)
            uniqueMeshes.emplace(boxNodes[size_t(i)]->mesh().get());

        printf("1000 boxes: merged=%u unique=%u time=%.2f ms maxErr=%.3g\n",
               stats4._mergedRefs,unsigned(uniqueMeshes.size()),ms,double(maxErr));
        check(stats4._mergedRefs == 999,"1000 boxes: 999 merged");
        check(stats4._uniqueMeshes == 1,"1000 boxes: 1 unique mesh");
        check(uniqueMeshes.size() == 1,"1000 boxes: nodes share 1 mesh");
        check(maxErr < 1e-3f,"1000 boxes: world positions preserved");
        check(stats4._maxResidual <= opt._tolerance,"1000 boxes: max residual within tolerance");
    }

    printf("=== %d passed, %d failed ===\n",g_pass,g_fail);
    return  g_fail == 0 ? 0 : 1;
}
