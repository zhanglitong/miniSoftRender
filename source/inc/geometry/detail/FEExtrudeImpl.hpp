#pragma     once

#include    "../../FEObject.h"
#include    "../../FEMath.hpp"
#include    "../../math/FEEarcut.hpp"
#include    <algorithm>
#include    <cmath>

namespace   FE
{
    /// <summary>
    /// 拉伸参数: 把 XY 平面上的二维轮廓沿 +Z 方向拉伸成体
    /// </summary>
    struct  FEParamExtrude
    {
        /// <summary>
        /// 二维轮廓点(位于 XY 平面, 首尾不重复; 闭合轮廓逆时针给出时侧壁法线朝外)
        /// </summary>
        float2s     points;
        /// <summary>
        /// 沿 +Z 方向的拉伸深度
        /// </summary>
        float       depth       =   1.0f;
        /// <summary>
        /// 沿拉伸方向的分段数
        /// </summary>
        uint        steps       =   1;
        /// <summary>
        /// 轮廓是否闭合(闭合时连接末点与首点)
        /// </summary>
        bool        closed      =   true;
        /// <summary>
        /// 是否生成上下端盖(仅闭合轮廓有效)
        /// </summary>
        bool        capped      =   true;
    };

    /// <summary>
    /// 拉伸几何数据: 侧壁按轮廓边生成平面四边形, 端盖用耳切法三角化
    /// </summary>
    class   FEExtrudeImpl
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
        /// 依据参数生成拉伸网格并写入结果对象
        /// </summary>
        /// <param name="params">拉伸参数</param>
        /// <param name="result">输出几何数据</param>
        template<bool bNormal,bool bUV>
        static  void    build(const FEParamExtrude& params,FEExtrudeImpl& result)
        {
            build<bNormal,bUV>(params,result.vertices,result.normals,result.uvs,result.indices);
        }
        /// <summary>
        /// 依据参数生成拉伸网格, 输出到指定的顶点/索引容器
        /// </summary>
        /// <param name="params">拉伸参数</param>
        /// <param name="vs">输出顶点位置</param>
        /// <param name="ns">输出顶点法线</param>
        /// <param name="us">输出顶点 UV</param>
        /// <param name="ids">输出三角形索引</param>
        template<bool bNormal,bool bUV>
        static  void    build(   const FEParamExtrude& params
                                ,floats&    vs
                                ,floats&    ns
                                ,floats&    us
                                ,uints&     ids)
        {
            const uint  count   =   (uint)params.points.size();
            if (count < 2)
                return;

            const uint  steps   =   (std::max)(1u,params.steps);
            const bool  closed  =   params.closed && count >= 3;
            const uint  edges   =   closed ? count : count - 1;

            /// 闭合轮廓统一为逆时针, 保证侧壁与端盖绕向一致
            float2s     profile =   params.points;
            if (closed && signedArea(profile) < 0.0f)
                std::reverse(profile.begin(),profile.end());

            /// 轮廓周长参数化, 使侧壁 U 按弧长分布
            floats      cumulative(edges + 1,0.0f);
            float       perimeter   =   0.0f;
            for (uint e = 0; e < edges; ++e)
            {
                const float2&   a   =   profile[e];
                const float2&   b   =   profile[(e + 1) % count];
                perimeter  +=   FE::distance(a,b);
                cumulative[e + 1]   =   perimeter;
            }
            if (perimeter <= 1e-8f)
                perimeter   =   1.0f;

            /// 侧壁: 每条轮廓边沿拉伸方向分成 steps 段四边形, 顶点按面复制以获得硬边
            for (uint e = 0; e < edges; ++e)
            {
                const float2&   a   =   profile[e];
                const float2&   b   =   profile[(e + 1) % count];
                const float     u0  =   cumulative[e]     / perimeter;
                const float     u1  =   cumulative[e + 1] / perimeter;

                for (uint s = 0; s < steps; ++s)
                {
                    const float z0  =   params.depth * (float)(s)       / (float)(steps);
                    const float z1  =   params.depth * (float)(s + 1)   / (float)(steps);
                    const float v0  =   (float)(s)       / (float)(steps);
                    const float v1  =   (float)(s + 1)   / (float)(steps);

                    const float3    p0(a.x,a.y,z0);
                    const float3    p1(b.x,b.y,z0);
                    const float3    p2(a.x,a.y,z1);
                    const float3    p3(b.x,b.y,z1);

                    const uint      base    =   (uint)(vs.size() / 3);
                    vs.insert(vs.end(),{  p0.x,p0.y,p0.z
                                        , p1.x,p1.y,p1.z
                                        , p2.x,p2.y,p2.z
                                        , p3.x,p3.y,p3.z });

                    if constexpr (bNormal)
                    {
                        const float3    n   =   FE::normalize(FE::cross(p1 - p0,p2 - p0));
                        for (uint k = 0; k < 4; ++k)
                            ns.insert(ns.end(),{n.x,n.y,n.z});
                    }
                    if constexpr (bUV)
                    {
                        us.insert(us.end(),{ u0,v0, u1,v0, u0,v1, u1,v1 });
                    }

                    ids.insert(ids.end(),{base + 0,base + 1,base + 2});
                    ids.insert(ids.end(),{base + 1,base + 3,base + 2});
                }
            }

            if (!closed || !params.capped)
                return;

            /// 端盖: 用耳切法三角化轮廓, 按三角形复制顶点以获得平面法线
            float2  minP(profile[0]);
            float2  maxP(profile[0]);
            for (const auto& p : profile)
            {
                minP    =   FE::min(minP,p);
                maxP    =   FE::max(maxP,p);
            }
            const float2    extent  =   maxP - minP;
            const float     invW    =   extent.x > 1e-8f ? 1.0f / extent.x : 0.0f;
            const float     invH    =   extent.y > 1e-8f ? 1.0f / extent.y : 0.0f;

            const uints     capTris =   FEEarcut::triangulate(profile,{});

            /// 逐个端盖(0=底面, 1=顶面)生成三角形
            for (uint cap = 0; cap < 2; ++cap)
            {
                const bool      top     =   (cap == 1);
                const float     z       =   top ? params.depth : 0.0f;
                const float3    normal  =   top ? float3(0,0,1) : float3(0,0,-1);

                for (uint t = 0; t + 2 < capTris.size(); t += 3)
                {
                    float3  p0(profile[capTris[t + 0]].x,profile[capTris[t + 0]].y,z);
                    float3  p1(profile[capTris[t + 1]].x,profile[capTris[t + 1]].y,z);
                    float3  p2(profile[capTris[t + 2]].x,profile[capTris[t + 2]].y,z);

                    /// 保证顶面朝 +Z、底面朝 -Z
                    const float crossZ  =   (p1.x - p0.x) * (p2.y - p0.y)
                                        -   (p1.y - p0.y) * (p2.x - p0.x);
                    if (top == (crossZ < 0.0f))
                        std::swap(p1,p2);

                    const uint  base    =   (uint)(vs.size() / 3);
                    vs.insert(vs.end(),{p0.x,p0.y,p0.z,p1.x,p1.y,p1.z,p2.x,p2.y,p2.z});

                    if constexpr (bNormal)
                    {
                        for (uint k = 0; k < 3; ++k)
                            ns.insert(ns.end(),{normal.x,normal.y,normal.z});
                    }
                    if constexpr (bUV)
                    {
                        us.insert(us.end(),{   (p0.x - minP.x) * invW,(p0.y - minP.y) * invH
                                            ,  (p1.x - minP.x) * invW,(p1.y - minP.y) * invH
                                            ,  (p2.x - minP.x) * invW,(p2.y - minP.y) * invH });
                    }

                    ids.insert(ids.end(),{base + 0,base + 1,base + 2});
                }
            }
        }
    protected:
        /// <summary>
        /// 计算二维多边形有符号面积, 正值表示逆时针
        /// </summary>
        /// <param name="pts">多边形顶点(首尾不重复)</param>
        /// <returns>有符号面积</returns>
        static  float   signedArea(const float2s& pts)
        {
            const size_t    n   =   pts.size();
            float           area=   0.0f;
            for (size_t i = 0; i < n; ++i)
            {
                const float2&   p   =   pts[i];
                const float2&   q   =   pts[(i + 1) % n];
                area   +=   p.x * q.y - q.x * p.y;
            }
            return  area * 0.5f;
        }
    };
}
