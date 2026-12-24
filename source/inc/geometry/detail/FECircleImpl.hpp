#pragma     once
#include    "../../FEObject.h"

namespace   FE
{
    /// <summary>
    /// 圆形参数
    /// </summary>
    struct  FEParamCircle
    {
        /// <summary>
        /// 圆半径
        /// </summary>
        float   radius      =   1.0f;
        /// <summary>
        /// 起始角度(弧度)
        /// </summary>
        float   thetaStart  =   0;
        /// <summary>
        /// 中心角大小(弧度), 默认整圆
        /// </summary>
        float   thetaLength =   float(TWO_PI);
        /// <summary>
        /// 圆周分段数
        /// </summary>
        uint    segments    =   16;
    };

    /// <summary>
    /// 圆形几何数据: 圆心加圆周顶点组成三角扇
    /// </summary>
    class   FECircleImpl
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
        /// 依据半径与分段数生成圆形网格
        /// </summary>
        /// <param name="params">圆形参数</param>
        /// <param name="result">输出几何数据</param>
        template<bool bNormal,bool bUV>
        static  void    build(const FEParamCircle& params,FECircleImpl& result)
        {
            auto&   indices =   result.indices;
            auto&   vs      =   result.vertices;
            auto&   ns      =   result.normals;
            auto&   us      =   result.uvs;

            float3  vertex;
            float2  uv;
            // center point
            vs.insert(vs.end(), {0.0f, 0.0f, 0.0f});
            if constexpr (bNormal)
                ns.insert(ns.end(), {0.0f, 0.0f, 1.0f});
            if constexpr (bUV)
                us.insert(us.end(), {0.5f, 0.5f});

            for (uint s = 0; s <= params.segments; s++)
            {
                const auto segment = params.thetaStart + (float)(s) / (float)(params.segments) * params.thetaLength;

                // vertex
                vertex.x    =   params.radius * std::cos(segment);
                vertex.y    =   params.radius * std::sin(segment);

                vs.insert(vs.end(), {vertex.x, vertex.y, 0.0f});
                // normal
                if constexpr (bNormal)
                {
                    ns.insert(ns.end(), {0.0f, 0.0f, 1.0f});
                }
                // uvs
                if constexpr (bUV)
                {
                    uv.x = (vertex.x / params.radius + 1.0f) * 0.5f;
                    uv.y = (vertex.y / params.radius + 1.0f) * 0.5f;
                    us.insert(us.end(), {uv.x, uv.y});
                }
            }
            // indices
            for (uint i = 1; i <= params.segments; i++)
            {
                indices.insert(indices.end(), {i, i + 1, 0});
            }
        }
        /// <summary>
        /// 生成圆形线框: 沿圆周按分段数连成折线, 整圆首尾闭合
        /// </summary>
        /// <param name="params">圆形参数</param>
        /// <param name="result">输出几何数据</param>
        static  void    buildEdge(const FEParamCircle& params,FECircleImpl& result)
        {
            auto&   vs      =   result.vertices;
            auto&   indices =   result.indices;
            if (params.segments == 0)
                return;

            /// 整圆首尾顶点重合, 圆周上只取 segments 个点; 缺口圆弧需要多一个收尾点
            const   bool    fullCircle  =   std::abs(params.thetaLength - float(TWO_PI)) < 1e-4f;
            const   uint    ringCount   =   fullCircle ? params.segments : params.segments + 1;

            for (uint i = 0; i < ringCount; i++)
            {
                const   auto    theta   =   params.thetaStart + (float(i) / float(params.segments)) * params.thetaLength;
                vs.insert(vs.end(), {params.radius * std::cos(theta), params.radius * std::sin(theta), 0.0f});
            }
            for (uint i = 0; i + 1 < ringCount; i++)
                indices.insert(indices.end(), {i, i + 1});
            if (fullCircle)
                indices.insert(indices.end(), {ringCount - 1, 0});
        }
    };
}
