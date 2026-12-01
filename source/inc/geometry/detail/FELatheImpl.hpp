#pragma     once

#include    "../../FEObject.h"
#include    "../../FEMath.hpp"
#include    "FEGeometryNormal.hpp"
#include    <algorithm>
#include    <cmath>

namespace   FE
{
    /// <summary>
    /// 旋转参数: 把 XY 平面上的轮廓点绕 Y 轴旋转成回转体
    /// 轮廓点 x 分量为旋转半径, y 分量为轴向高度
    /// </summary>
    struct  FEParamLathe
    {
        /// <summary>
        /// 轮廓点(x 为半径, y 为高度, 首尾不重复)
        /// </summary>
        float2s     points;
        /// <summary>
        /// 绕 Y 轴的圆周分段数
        /// </summary>
        uint        segments    =   12;
        /// <summary>
        /// 旋转起始角度(弧度)
        /// </summary>
        float       phiStart    =   0.0f;
        /// <summary>
        /// 旋转扫过的中心角(弧度), 默认整圈
        /// </summary>
        float       phiLength   =   float(TWO_PI);
    };

    /// <summary>
    /// 旋转体几何数据: 轮廓点绕 Y 轴旋转成 (segments+1) 圈经线的网格
    /// </summary>
    class   FELatheImpl
    {
    public:
        /// <summary>
        /// 三角形索引
        /// </summary>
        uints       indices;
        /// <summary>
        /// 顶点位置数据(xyz 交错)
        /// </summary>
        floats      vertices;
        /// <summary>
        /// 顶点法线数据
        /// </summary>
        floats      normals;
        /// <summary>
        /// 顶点 UV 数据
        /// </summary>
        floats      uvs;
    public:
        /// <summary>
        /// 依据参数生成旋转体网格并写入结果对象
        /// </summary>
        /// <param name="params">旋转参数</param>
        /// <param name="result">输出几何数据</param>
        template<bool bNormal,bool bUV>
        static  void    build(const FEParamLathe& params,FELatheImpl& result)
        {
            build<bNormal,bUV>(params,result.vertices,result.normals,result.uvs,result.indices);
        }
        /// <summary>
        /// 依据参数生成旋转体网格, 输出到指定的顶点/索引容器
        /// </summary>
        /// <param name="params">旋转参数</param>
        /// <param name="vs">输出顶点位置</param>
        /// <param name="ns">输出顶点法线</param>
        /// <param name="us">输出顶点 UV</param>
        /// <param name="ids">输出三角形索引</param>
        template<bool bNormal,bool bUV>
        static  void    build(   const FEParamLathe& params
                                ,floats&    vs
                                ,floats&    ns
                                ,floats&    us
                                ,uints&     ids)
        {
            const uint  meridians   =   (uint)params.points.size();
            if (meridians < 2)
                return;

            const uint  segments    =   (std::max)(3u,params.segments);
            const float phiLength   =   FE::clamp(params.phiLength,0.0f,float(TWO_PI));

            /// 生成顶点: 外层为圆周方向, 内层为轮廓方向
            for (uint i = 0; i <= segments; ++i)
            {
                const float phi     =   params.phiStart + (float)(i) / (float)(segments) * phiLength;
                const float sinPhi  =   std::sin(phi);
                const float cosPhi  =   std::cos(phi);
                for (uint j = 0; j < meridians; ++j)
                {
                    const float radius  =   params.points[j].x;
                    const float height  =   params.points[j].y;
                    vs.insert(vs.end(),{radius * sinPhi,height,radius * cosPhi});
                }
            }

            /// 索引: 相邻两圈经线与相邻两个轮廓点组成四边形
            for (uint i = 0; i < segments; ++i)
            {
                for (uint j = 0; j + 1 < meridians; ++j)
                {
                    const uint  a   =   i * meridians + j;
                    const uint  b   =   (i + 1) * meridians + j;
                    const uint  c   =   (i + 1) * meridians + j + 1;
                    const uint  d   =   i * meridians + j + 1;
                    ids.insert(ids.end(),{a,b,d});
                    ids.insert(ids.end(),{b,c,d});
                }
            }

            if constexpr (bUV)
            {
                for (uint i = 0; i <= segments; ++i)
                {
                    const float u   =   (float)(i) / (float)(segments);
                    for (uint j = 0; j < meridians; ++j)
                    {
                        const float v   =   (float)(j) / (float)(meridians - 1);
                        us.insert(us.end(),{u,v});
                    }
                }
            }

            if constexpr (bNormal)
            {
                computeSmoothNormals(vs,ids,ns);
                /// 整圈旋转时首尾两圈重合, 平均法线以消除接缝
                if (std::abs(phiLength - float(TWO_PI)) < 1e-5f)
                {
                    for (uint j = 0; j < meridians; ++j)
                    {
                        const uint  v0  =   j;
                        const uint  v1  =   segments * meridians + j;
                        float3      n(ns[v0 * 3 + 0] + ns[v1 * 3 + 0]
                                     ,ns[v0 * 3 + 1] + ns[v1 * 3 + 1]
                                     ,ns[v0 * 3 + 2] + ns[v1 * 3 + 2]);
                        const float len =   FE::length(n);
                        n   =   (len > 1e-8f) ? (n / len) : float3(0,1,0);
                        ns[v0 * 3 + 0]  =   n.x;
                        ns[v0 * 3 + 1]  =   n.y;
                        ns[v0 * 3 + 2]  =   n.z;
                        ns[v1 * 3 + 0]  =   n.x;
                        ns[v1 * 3 + 1]  =   n.y;
                        ns[v1 * 3 + 2]  =   n.z;
                    }
                }
            }
        }
    };
}
