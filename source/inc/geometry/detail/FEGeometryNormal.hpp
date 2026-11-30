#pragma     once

#include    "../../FEObject.h"
#include    "../../FEMath.hpp"

namespace   FE
{
    /// <summary>
    /// 按三角形索引累加面法线, 生成面积加权的平滑顶点法线
    /// </summary>
    /// <param name="vertices">顶点位置(xyz 交错)</param>
    /// <param name="indices">三角形索引(每 3 个一组)</param>
    /// <param name="normals">输出法线(xyz 交错, 与顶点一一对应)</param>
    inline  void    computeSmoothNormals(const floats& vertices,const uints& indices,floats& normals)
    {
        const   size_t  vertexCount =   vertices.size() / 3;
        normals.assign(vertices.size(),0.0f);
        if (vertexCount == 0)
            return;

        /// 累加未归一化的面法线, 其模长正比于三角形面积, 天然形成面积加权
        for (size_t i = 0; i + 2 < indices.size(); i += 3)
        {
            const   uint32  i0  =   indices[i + 0];
            const   uint32  i1  =   indices[i + 1];
            const   uint32  i2  =   indices[i + 2];
            if (i0 >= vertexCount || i1 >= vertexCount || i2 >= vertexCount)
                continue;

            const   float3  p0(vertices[i0 * 3 + 0],vertices[i0 * 3 + 1],vertices[i0 * 3 + 2]);
            const   float3  p1(vertices[i1 * 3 + 0],vertices[i1 * 3 + 1],vertices[i1 * 3 + 2]);
            const   float3  p2(vertices[i2 * 3 + 0],vertices[i2 * 3 + 1],vertices[i2 * 3 + 2]);
            const   float3  n   =   FE::cross(p1 - p0,p2 - p0);

            normals[i0 * 3 + 0] +=  n.x;
            normals[i0 * 3 + 1] +=  n.y;
            normals[i0 * 3 + 2] +=  n.z;

            normals[i1 * 3 + 0] +=  n.x;
            normals[i1 * 3 + 1] +=  n.y;
            normals[i1 * 3 + 2] +=  n.z;

            normals[i2 * 3 + 0] +=  n.x;
            normals[i2 * 3 + 1] +=  n.y;
            normals[i2 * 3 + 2] +=  n.z;
        }

        /// 归一化, 退化顶点(累加为零)退回 +Y 方向
        for (size_t i = 0; i < vertexCount; ++i)
        {
            float3  n(normals[i * 3 + 0],normals[i * 3 + 1],normals[i * 3 + 2]);
            const   float   len =   FE::length(n);
            n   =   (len > 1e-8f) ? (n / len) : float3(0,1,0);

            normals[i * 3 + 0]  =   n.x;
            normals[i * 3 + 1]  =   n.y;
            normals[i * 3 + 2]  =   n.z;
        }
    }
}
