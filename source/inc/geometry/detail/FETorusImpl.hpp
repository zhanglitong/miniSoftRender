#pragma     once
#include    "../../FEObject.h"

namespace   FE
{
    /// <summary>
    /// 圆环体参数
    /// </summary>
    struct  FEParamTorus
    {
        /// <summary>
        /// 圆环主半径(中心到管中心的距离)
        /// </summary>
        float   radius          =   1.0f;
        /// <summary>
        /// 管道半径(管截面半径)
        /// </summary>
        float   tube            =   0.4f;
        /// <summary>
        /// 截面圆周分段数
        /// </summary>
        uint    radialSegments  =   20;
        /// <summary>
        /// 沿主圆方向的分段数
        /// </summary>
        uint    tubularSegments =   64;
        /// <summary>
        /// 圆弧角(弧度, 2π 为完整圆环)
        /// </summary>
        float   arc             =   float(TWO_PI);
    };

    /// <summary>
    /// 圆环体几何数据
    /// </summary>
    class   FETorusImpl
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
        /// 依据主半径/管半径与分段数生成圆环体网格
        /// </summary>
        /// <param name="params">圆环体参数</param>
        /// <param name="result">输出几何数据</param>
        template<bool bNormal,bool bUV>
        static  void    build(const FEParamTorus& params,FETorusImpl& result)
        {
            auto&   indices =   result.indices;
            auto&   vs      =   result.vertices;
            auto&   ns      =   result.normals;
            auto&   us      =   result.uvs;

            float   radius          =   params.radius;
            float   tube            =   params.tube;
            uint    radialSegments  =   params.radialSegments;
            uint    tubularSegments =   params.tubularSegments;
            float   arc             =   params.arc;

            float3  center;
            float3  vertex;
            float3  normal;

            // generate vertices, normals and uvs
            for (uint j = 0; j <= radialSegments; j++)
            {
                for (uint i = 0; i <= tubularSegments; i++)
                {
                    const auto u = (float)(i) / (float)(tubularSegments) * arc;
                    const auto v = (float)(j) / (float)(radialSegments) * float(TWO_PI);
                    // vertex
                    vertex.x = (radius + tube * std::cos(v)) * std::cos(u);
                    vertex.y = (radius + tube * std::cos(v)) * std::sin(u);
                    vertex.z = tube * std::sin(v);
                    vs.insert(vs.end(), {vertex.x, vertex.y, vertex.z});
                    // normal
                    if constexpr (bNormal)
                    {
                        center.x = radius * std::cos(u);
                        center.y = radius * std::sin(u);
                        normal   = FE::normalize(vertex - center);
                        ns.insert(ns.end(), {normal.x, normal.y, normal.z});
                    }
                    // uv
                    if constexpr (bUV)
                    {
                        float u2 = (float)(i) / (float)(tubularSegments);
                        float v2 = (float)(j) / (float)(radialSegments);
                        us.insert(us.end(), {u2, v2});
                    }
                }
            }
            for (uint j = 1; j <= radialSegments; j++)
            {
                for (uint i = 1; i <= tubularSegments; i++)
                {
                    // indices
                    const auto a = (tubularSegments + 1) * j + i - 1;
                    const auto b = (tubularSegments + 1) * (j - 1) + i - 1;
                    const auto c = (tubularSegments + 1) * (j - 1) + i;
                    const auto d = (tubularSegments + 1) * j + i;
                    // faces
                    indices.insert(indices.end(), {a, b, d});
                    indices.insert(indices.end(), {b, c, d});
                }
            }
        }
    };
}
