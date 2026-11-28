#include    "../../inc/mesh/FEMeshBoolean.hpp"
#include    "../../inc/mesh/FEMeshBuilder.hpp"
#include    "../../inc/FEFormatHelper.hpp"

#include    "manifold/manifold.h"

#include    <cmath>
#include    <vector>

namespace   FE
{
    namespace
    {
        /// <summary>
        /// 三角面汤:位置按 double 存放(3 个/顶点),索引为三角面顶点下标
        /// </summary>
        struct  TriSoup
        {
            /// <summary>顶点位置,每顶点 3 个 double</summary>
            std::vector<double>     _positions;
            /// <summary>三角面索引,长度必为 3 的倍数</summary>
            std::vector<uint32>     _indices;
        };

        /// <summary>
        /// 解码位置属性为 double 数组
        /// </summary>
        /// <param name="mesh">源网格</param>
        /// <param name="out">输出位置数组,每顶点 3 个 double</param>
        /// <param name="count">输出顶点数量</param>
        /// <returns>true 表示读取成功</returns>
        bool    readPositions(const FEMesh& mesh,std::vector<double>& out,uint32& count)
        {
            out.clear();
            count   =   0;
            const   FEAttribyteBuffer*  pos =   nullptr;
            for (const auto& var : mesh.buffers())
            {
                if (var.attr().slot() == IS_VERTEX_POS)
                {
                    pos =   &var;
                    break;
                }
            }
            if (pos == nullptr || pos->buffer() == nullptr || pos->data() == nullptr)
                return  false;
            const   uint32  n   =   pos->count();
            if (n == 0)
                return  false;

            floats  decoded;
            if (!FEVertexFormat::unpack(pos->data(),n,pos->attr().format(),decoded))
                return  false;
            const   size_t  components  =   decoded.size() / n;
            if (components < 3)
                return  false;

            out.resize(size_t(n) * 3);
            for (uint32 i = 0; i < n; ++i)
            {
                out[size_t(i) * 3 + 0]  =   double(decoded[size_t(i) * components + 0]);
                out[size_t(i) * 3 + 1]  =   double(decoded[size_t(i) * components + 1]);
                out[size_t(i) * 3 + 2]  =   double(decoded[size_t(i) * components + 2]);
            }
            count   =   n;
            return  true;
        }

        /// <summary>
        /// 收集所有三角面索引(支持非索引与 8/16/32 位索引图元)
        /// </summary>
        /// <param name="mesh">源网格</param>
        /// <param name="out">输出索引数组</param>
        void    appendIndices(const FEMesh& mesh,std::vector<uint32>& out)
        {
            for (const auto& var : mesh.primitives())
            {
                if (!var || var->primitive() != PRI_TRIANGLES)
                    continue;
                const   int offset  =   var->vertexOffset();
                switch (var->type())
                {
                case DRAW_ARRAY:
                    {
                        const   auto*   pri =   var->as<FEDrawArray>();
                        for (uint32 i = 0; i < pri->count(); ++i)
                            out.push_back(uint32(int(pri->start() + i) + offset));
                    }
                    break;
                case DRAW_ELEMENT_UINT8:
                    {
                        const   auto*   pri =   var->as<FEDrawElementUint8>();
                        for (auto v : pri->index())
                            out.push_back(uint32(int(v) + offset));
                    }
                    break;
                case DRAW_ELEMENT_UINT16:
                    {
                        const   auto*   pri =   var->as<FEDrawElementUint16>();
                        for (auto v : pri->index())
                            out.push_back(uint32(int(v) + offset));
                    }
                    break;
                case DRAW_ELEMENT_UINT32:
                    {
                        const   auto*   pri =   var->as<FEDrawElementUint32>();
                        for (auto v : pri->index())
                            out.push_back(uint32(int64(v) + int64(offset)));
                    }
                    break;
                default:
                    break;
                }
            }
        }

        /// <summary>
        /// 从 FEMesh 提取三角面汤,并校验索引范围
        /// </summary>
        /// <param name="mesh">源网格</param>
        /// <param name="soup">输出三角面汤</param>
        /// <returns>true 表示提取成功且索引合法</returns>
        bool    extractSoup(const FEMesh& mesh,TriSoup& soup)
        {
            uint32  vertCount   =   0;
            if (!readPositions(mesh,soup._positions,vertCount))
                return  false;
            soup._indices.clear();
            appendIndices(mesh,soup._indices);
            if (soup._indices.size() < 3 || (soup._indices.size() % 3) != 0)
                return  false;
            for (auto idx : soup._indices)
            {
                if (idx >= vertCount)
                    return  false;
            }
            return  true;
        }

        /// <summary>
        /// FEMesh 转 manifold 实体网格;必要时合并重复顶点
        /// </summary>
        /// <param name="mesh">源网格</param>
        /// <param name="out">输出 manifold 对象</param>
        /// <returns>true 表示转换成功且为有效非空流形</returns>
        bool    toManifold(const FEMesh& mesh,manifold::Manifold& out)
        {
            TriSoup soup;
            if (!extractSoup(mesh,soup))
                return  false;

            manifold::MeshGL  gl;
            gl.numProp  =   3;
            gl.vertProperties.resize(soup._positions.size());
            for (size_t i = 0; i < soup._positions.size(); ++i)
                gl.vertProperties[i]    =   float(soup._positions[i]);
            gl.triVerts =   soup._indices;
            /// 输入常带重复顶点(属性/材质边界),先做一次合并修复
            gl.Merge();

            manifold::Manifold  result(gl);
            if (result.Status()  !=  manifold::Manifold::Error::NoError)
                return  false;
            if (result.IsEmpty())
                return  false;
            out =   std::move(result);
            return  true;
        }

        /// <summary>
        /// manifold 实体网格转 FEMesh:位置 + 平滑法线 + 索引三角面
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="src">源 manifold 对象</param>
        /// <returns>结果网格;为空或失败时返回 nullptr</returns>
        Mesh    fromManifold(FEContext& ctx,const manifold::Manifold& src)
        {
            if (src.Status() != manifold::Manifold::Error::NoError || src.IsEmpty())
                return  nullptr;

            const   manifold::MeshGL    gl  =   src.GetMeshGL();
            const   uint32              vertCount   =   uint32(gl.NumVert());
            if (vertCount == 0 || gl.triVerts.empty())
                return  nullptr;

            /// 并查集:按 merge 信息把同一位置的属性顶点归到同一根,法线保持一致
            std::vector<uint32> parent(vertCount);
            for (uint32 i = 0; i < vertCount; ++i)
                parent[i]   =   i;
            auto    findRoot    =   [&parent](uint32 v)
            {
                uint32  root    =   v;
                while (parent[root] != root)
                    root    =   parent[root];
                while (parent[v] != root)
                {
                    const   uint32  next    =   parent[v];
                    parent[v]   =   root;
                    v           =   next;
                }
                return  root;
            };
            for (size_t i = 0; i < gl.mergeFromVert.size(); ++i)
            {
                const   uint32  from    =   gl.mergeFromVert[i];
                const   uint32  to      =   gl.mergeToVert[i];
                if (from < vertCount && to < vertCount)
                    parent[from]    =   to;
            }

            const   uint32  stride      =   gl.numProp;
            const   size_t  triCount    =   gl.triVerts.size() / 3;
            std::vector<double> accum(size_t(vertCount) * 3,0.0);
            for (size_t t = 0; t < triCount; ++t)
            {
                const   uint32  i0  =   gl.triVerts[t * 3 + 0];
                const   uint32  i1  =   gl.triVerts[t * 3 + 1];
                const   uint32  i2  =   gl.triVerts[t * 3 + 2];
                if (i0 >= vertCount || i1 >= vertCount || i2 >= vertCount)
                    continue;
                const   float*  p0  =   &gl.vertProperties[size_t(i0) * stride];
                const   float*  p1  =   &gl.vertProperties[size_t(i1) * stride];
                const   float*  p2  =   &gl.vertProperties[size_t(i2) * stride];
                const   double  ax  =   p1[0] - p0[0];
                const   double  ay  =   p1[1] - p0[1];
                const   double  az  =   p1[2] - p0[2];
                const   double  bx  =   p2[0] - p0[0];
                const   double  by  =   p2[1] - p0[1];
                const   double  bz  =   p2[2] - p0[2];
                const   double  nx  =   ay * bz - az * by;
                const   double  ny  =   az * bx - ax * bz;
                const   double  nz  =   ax * by - ay * bx;
                for (uint32 idx : {i0,i1,i2})
                {
                    const   uint32  root    =   findRoot(idx);
                    accum[size_t(root) * 3 + 0] +=  nx;
                    accum[size_t(root) * 3 + 1] +=  ny;
                    accum[size_t(root) * 3 + 2] +=  nz;
                }
            }

            floats  positions(size_t(vertCount) * 3);
            floats  normals(size_t(vertCount) * 3);
            for (uint32 v = 0; v < vertCount; ++v)
            {
                const   float*  p   =   &gl.vertProperties[size_t(v) * stride];
                positions[size_t(v) * 3 + 0]    =   float(p[0]);
                positions[size_t(v) * 3 + 1]    =   float(p[1]);
                positions[size_t(v) * 3 + 2]    =   float(p[2]);

                const   uint32  root    =   findRoot(v);
                const   double  nx      =   accum[size_t(root) * 3 + 0];
                const   double  ny      =   accum[size_t(root) * 3 + 1];
                const   double  nz      =   accum[size_t(root) * 3 + 2];
                const   double  len     =   std::sqrt(nx * nx + ny * ny + nz * nz);
                if (len > 1e-20)
                {
                    const   double  inv =   1.0 / len;
                    normals[size_t(v) * 3 + 0]  =   float(nx * inv);
                    normals[size_t(v) * 3 + 1]  =   float(ny * inv);
                    normals[size_t(v) * 3 + 2]  =   float(nz * inv);
                }
                else
                {
                    normals[size_t(v) * 3 + 0]  =   0.0f;
                    normals[size_t(v) * 3 + 1]  =   0.0f;
                    normals[size_t(v) * 3 + 2]  =   1.0f;
                }
            }

            uints   indices(gl.triVerts.begin(),gl.triVerts.end());
            const   Attrs   attrs   =
            {
                FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT),
                FEAttribute(IS_VERTEX_NOR,FMT_R32G32B32_FLOAT)
            };
            Mesh    mesh    =   FEMeshBuilder::makeMesh(ctx,attrs,positions,normals,{},{},indices);
            if (mesh)
                mesh->updateAabb();
            return  mesh;
        }
    }

    Mesh    FEMeshBoolean::boolean(FEContext& ctx,const FEMesh& lhs,const FEMesh& rhs,FEBooleanOp op)
    {
        manifold::Manifold  a;
        manifold::Manifold  b;
        if (!toManifold(lhs,a) || !toManifold(rhs,b))
            return  nullptr;

        manifold::Manifold  result;
        switch (op)
        {
        case FEBooleanOp::Union:
            result  =   a + b;
            break;
        case FEBooleanOp::Difference:
            result  =   a - b;
            break;
        case FEBooleanOp::Intersection:
            result  =   a ^ b;
            break;
        default:
            return  nullptr;
        }
        return  fromManifold(ctx,result);
    }

    Mesh    FEMeshBoolean::unite(FEContext& ctx,const FEMesh& lhs,const FEMesh& rhs)
    {
        return  boolean(ctx,lhs,rhs,FEBooleanOp::Union);
    }

    Mesh    FEMeshBoolean::difference(FEContext& ctx,const FEMesh& lhs,const FEMesh& rhs)
    {
        return  boolean(ctx,lhs,rhs,FEBooleanOp::Difference);
    }

    Mesh    FEMeshBoolean::intersect(FEContext& ctx,const FEMesh& lhs,const FEMesh& rhs)
    {
        return  boolean(ctx,lhs,rhs,FEBooleanOp::Intersection);
    }

    bool    FEMeshBoolean::isBooleanReady(const FEMesh& mesh)
    {
        TriSoup soup;
        return  extractSoup(mesh,soup);
    }
}
