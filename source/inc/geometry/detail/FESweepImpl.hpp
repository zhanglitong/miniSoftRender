#pragma     once

#include    "../../FEObject.h"
#include    "../../FEMath.hpp"
#include    "../curve/FECurve.hpp"
#include    "../curve/FELineCurve3.hpp"
#include    "../curve/FEQuadraticBezierCurve3.hpp"
#include    "../curve/FECubicBezierCurve3.hpp"
#include    "../curve/FECatmullRomCurve3.hpp"
#include    "FEGeometryNormal.hpp"
#include    <algorithm>
#include    <memory>

namespace   FE
{
    /// <summary>
    /// 扫掠参数: 沿一条 3D 路径曲线扫掠任意二维截面轮廓
    /// 与管道不同之处在于截面不限于圆形, 由 profile 提供
    /// </summary>
    struct  FEParamSweep
    {
        /// <summary>
        /// 路径曲线类型
        /// </summary>
        FECurveType         type            =   FECurveType::CatmullRom;
        /// <summary>
        /// 路径控制点: Line=2, QuadraticBezier=3, CubicBezier=4, CatmullRom>=2
        /// </summary>
        float3s             points;
        /// <summary>
        /// 截面轮廓点(位于法线-副法线平面, x 沿法线, y 沿副法线, 首尾不重复)
        /// </summary>
        float2s             profile;
        /// <summary>
        /// 沿路径方向的分段数
        /// </summary>
        uint                tubularSegments =   64;
        /// <summary>
        /// 路径是否闭合
        /// </summary>
        bool                closed          =   false;
        /// <summary>
        /// 截面轮廓是否闭合(闭合为管状, 否则为带状)
        /// </summary>
        bool                closedProfile   =   true;
        /// <summary>
        /// Catmull-Rom 参数化类型
        /// </summary>
        FECatmullRomType    catmullType     =   FECatmullRomType::Centripetal;
        /// <summary>
        /// Catmull-Rom 张力(uniform 模式有效)
        /// </summary>
        float               tension         =   0.5f;
    };

    /// <summary>
    /// 扫掠几何数据: 沿路径曲线用 Frenet 标架放置二维截面轮廓
    /// </summary>
    class   FESweepImpl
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
        /// 依据参数创建路径曲线对象
        /// </summary>
        /// <param name="params">扫掠参数(曲线类型与控制点)</param>
        /// <returns>新建的曲线对象, 控制点不足时返回 nullptr</returns>
        static  std::unique_ptr<FECurve>    createCurve(const FEParamSweep& params)
        {
            const auto& p   =   params.points;
            switch (params.type)
            {
            case FECurveType::Line:
                if (p.size() >= 2)
                    return  std::make_unique<FELineCurve3>(p[0],p[1]);
                break;
            case FECurveType::QuadraticBezier:
                if (p.size() >= 3)
                    return  std::make_unique<FEQuadraticBezierCurve3>(p[0],p[1],p[2]);
                break;
            case FECurveType::CubicBezier:
                if (p.size() >= 4)
                    return  std::make_unique<FECubicBezierCurve3>(p[0],p[1],p[2],p[3]);
                break;
            case FECurveType::CatmullRom:
            default:
                if (p.size() >= 2)
                    return  std::make_unique<FECatmullRomCurve3>(p,params.closed,params.catmullType,params.tension);
                break;
            }
            return  nullptr;
        }

        /// <summary>
        /// 依据参数沿路径扫掠截面轮廓
        /// </summary>
        /// <param name="params">扫掠参数</param>
        /// <param name="result">输出几何数据</param>
        template<bool bNormal,bool bUV>
        static  void    build(const FEParamSweep& params,FESweepImpl& result)
        {
            auto    path    =   createCurve(params);
            if (!path || params.profile.size() < 2)
                return;

            auto&   vs      =   result.vertices;
            auto&   ns      =   result.normals;
            auto&   us      =   result.uvs;
            auto&   ids     =   result.indices;

            const uint  tubular     =   (std::max)(1u,params.tubularSegments);

            /// 闭合截面复制首点以生成接缝 UV, 否则直接使用原轮廓
            float2s     ring        =   params.profile;
            if (params.closedProfile)
                ring.emplace_back(params.profile[0]);
            const uint  ringCount   =   (uint)ring.size();

            /// Frenet 标架
            FEFrenetFrames  frames  =   path->computeFrenetFrames(tubular,params.closed);

            /// 在路径参数处放置一圈截面顶点
            auto    generateRing    =   [&](uint i)
            {
                const float3    P   =   path->getPointAt((float)(i) / (float)(tubular));
                const float3&   N   =   frames.normals[i];
                const float3&   B   =   frames.binormals[i];
                for (uint j = 0; j < ringCount; ++j)
                {
                    const float3    v   =   P + ring[j].x * N + ring[j].y * B;
                    vs.insert(vs.end(),{v.x,v.y,v.z});
                }
            };

            for (uint i = 0; i < tubular; ++i)
                generateRing(i);
            /// 非闭合路径末端常规环; 闭合路径复制首环
            generateRing(params.closed ? 0 : tubular);

            /// 索引: 相邻两圈截面组成四边形
            /// 轮廓按逆时针(x 沿 N, y 沿 B)给出, 采用 (a,d,b)/(b,d,c) 绕序才能得到朝外的面;
            /// 若用 (a,b,d) 会与管道(截面为 -cos 顺时针)相反, 导致正面被裁剪、看到背面
            for (uint i = 0; i < tubular; ++i)
            {
                for (uint j = 0; j + 1 < ringCount; ++j)
                {
                    const uint  a   =   i * ringCount + j;
                    const uint  b   =   (i + 1) * ringCount + j;
                    const uint  c   =   (i + 1) * ringCount + j + 1;
                    const uint  d   =   i * ringCount + j + 1;
                    ids.insert(ids.end(),{a,d,b});
                    ids.insert(ids.end(),{b,d,c});
                }
            }

            if constexpr (bUV)
            {
                for (uint i = 0; i <= tubular; ++i)
                {
                    for (uint j = 0; j < ringCount; ++j)
                        us.insert(us.end(),{ (float)(i) / (float)(tubular)
                                            ,(float)(j) / (float)(ringCount - 1) });
                }
            }

            if constexpr (bNormal)
            {
                computeSmoothNormals(vs,ids,ns);

                /// 闭合截面: 首尾两列顶点重合, 平均法线消除接缝
                if (params.closedProfile)
                {
                    for (uint i = 0; i <= tubular; ++i)
                        averageNormal(ns,(i * ringCount) + 0,(i * ringCount) + ringCount - 1);
                }
                /// 闭合路径: 末圈与首圈重合, 平均法线消除接缝
                if (params.closed)
                {
                    for (uint j = 0; j < ringCount; ++j)
                        averageNormal(ns,j,(tubular * ringCount) + j);
                }
            }
        }
    protected:
        /// <summary>
        /// 平均两个顶点的法线并写回, 用于消除接缝处的法线突变
        /// </summary>
        /// <param name="ns">法线数据(xyz 交错)</param>
        /// <param name="v0">第一个顶点索引</param>
        /// <param name="v1">第二个顶点索引</param>
        static  void    averageNormal(floats& ns,uint v0,uint v1)
        {
            float3  n(ns[v0 * 3 + 0] + ns[v1 * 3 + 0]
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
    };
}
