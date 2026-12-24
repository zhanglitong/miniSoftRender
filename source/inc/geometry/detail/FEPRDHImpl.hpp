#pragma     once
#include    "../../FEObject.h"
#include    "../../FEMath.hpp"

namespace   FE
{
    /// <summary>
    /// 椭球体参数 (Spheroid)
    /// </summary>
    struct  FEParamPRDH
    {
        /// <summary>
        /// 赤道半径 (X/Z 方向)
        /// </summary>
        float   radius          =   1.0f;
        /// <summary>
        /// 极轴高度 (Y 方向半轴长)
        /// </summary>
        float   height          =   1.0f;
        /// <summary>
        /// 经度分段数
        /// </summary>
        uint    widthSegments   =   32;
        /// <summary>
        /// 纬度分段数
        /// </summary>
        uint    heightSegments  =   16;
    };

    /// <summary>
    /// 椭球体几何数据: 赤道半径与极轴高度可不同
    /// </summary>
    class   FEPRDHImpl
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
        /// 依据赤道半径、极轴高度与分段数生成椭球网格
        /// </summary>
        /// <param name="params">椭球体参数</param>
        /// <param name="result">输出几何数据</param>
        template<bool bNormal,bool bUV>
        static  void    build(const FEParamPRDH& params,FEPRDHImpl& result)
        {
            auto&   vs      =   result.vertices;
            auto&   ns      =   result.normals;
            auto&   us      =   result.uvs;
            auto&   ids     =   result.indices;

            const uint  wSegs   =   std::max(params.widthSegments,  3u);
            const uint  hSegs   =   std::max(params.heightSegments, 2u);
            const float r       =   params.radius;
            const float h       =   params.height;

            uint    index   =   0;
            std::vector<std::vector<uint>> grid;
            grid.resize(hSegs + 1);

            for (uint y = 0; y <= hSegs; ++y)
            {
                float   v       =   (float)y / (float)hSegs;
                float   theta   =   v * float(PI);
                float   sinTh   =   std::sin(theta);
                float   cosTh   =   std::cos(theta);

                for (uint x = 0; x <= wSegs; ++x)
                {
                    float   u       =   (float)x / (float)wSegs;
                    float   phi     =   u * float(TWO_PI);
                    float   sinPhi  =   std::sin(phi);
                    float   cosPhi  =   std::cos(phi);

                    float   px  =   -r * sinTh * cosPhi;
                    float   py  =   h * cosTh;
                    float   pz  =   r * sinTh * sinPhi;
                    vs.insert(vs.end(),{px, py, pz});

                    if constexpr (bNormal)
                    {
                        /// 椭球法线: normalize(x/r², y/h², z/r²) — px 已含负号, 方向自动正确
                        float   nx  =   px / (r * r);
                        float   ny  =   py / (h * h);
                        float   nz  =   pz / (r * r);
                        float3  n   =   FE::normalize(float3(nx, ny, nz));
                        ns.insert(ns.end(),{n.x, n.y, n.z});
                    }
                    if constexpr (bUV)
                    {
                        us.insert(us.end(),{u, v});
                    }
                    grid[y].push_back(index++);
                }
            }

            for (uint y = 0; y < hSegs; ++y)
            {
                for (uint x = 0; x < wSegs; ++x)
                {
                    /// 与 FESphereImpl 完全一致的 winding
                    const auto a = grid[y][x + 1];
                    const auto b = grid[y][x];
                    const auto c = grid[y + 1][x];
                    const auto d = grid[y + 1][x + 1];
                    ids.insert(ids.end(),{a, b, d});
                    ids.insert(ids.end(),{b, c, d});
                }
            }
        }
        /// <summary>
        /// 生成椭球线框: 每个经度分段一条经线, 每个纬度分段一个纬圈(极点退化为单点, 不生成纬圈)
        /// </summary>
        /// <param name="params">椭球体参数</param>
        /// <param name="result">输出几何数据</param>
        static  void    buildEdge(const FEParamPRDH& params,FEPRDHImpl& result)
        {
            auto&   vs      =   result.vertices;
            auto&   indices =   result.indices;

            const   uint    wSegs   =   std::max(params.widthSegments,  3u);
            const   uint    hSegs   =   std::max(params.heightSegments, 2u);
            const   float   r       =   params.radius;
            const   float   h       =   params.height;

            /// 经纬网格顶点: 行优先, 每行 wSegs 个点(整圈经度首尾重合), 与三角形网格取同一套坐标公式
            for (uint iy = 0; iy <= hSegs; iy++)
            {
                const   float   theta   =   ((float)(iy) / (float)(hSegs)) * float(PI);
                const   float   sinTh   =   std::sin(theta);
                const   float   cosTh   =   std::cos(theta);
                for (uint ix = 0; ix < wSegs; ix++)
                {
                    const   auto    phi     =   ((float)(ix) / (float)(wSegs)) * float(TWO_PI);
                    vs.insert(vs.end(),
                              {   -r * sinTh * std::cos(phi)
                                ,  h * cosTh
                                ,  r * sinTh * std::sin(phi)});
                }
            }

            /// 经线: 同一列相邻两行相连
            for (uint ix = 0; ix < wSegs; ix++)
            {
                for (uint iy = 0; iy < hSegs; iy++)
                    indices.insert(indices.end(), {iy * wSegs + ix, (iy + 1) * wSegs + ix});
            }

            /// 纬圈: 同一行相邻两点相连并首尾闭合; 南北极点行退化为单点, 不生成边
            for (uint iy = 1; iy < hSegs; iy++)
            {
                const   uint    base    =   iy * wSegs;
                for (uint ix = 0; ix < wSegs; ix++)
                    indices.insert(indices.end(), {base + ix, base + (ix + 1) % wSegs});
            }
        }
    };
}
