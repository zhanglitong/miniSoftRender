#pragma     once

#include    "../../FEObject.h"

namespace   FE
{
    /// <summary>
    /// 平面几何数据: 在 XOY 平面上按分段数生成网格
    /// </summary>
    class   FEPlaneImpl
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
        /// 依据宽高与分段数生成平面网格, 写入结果对象
        /// </summary>
        /// <param name="width">平面宽度(X 方向)</param>
        /// <param name="height">平面高度(Y 方向)</param>
        /// <param name="wSegs">宽度方向分段数</param>
        /// <param name="hSegs">高度方向分段数</param>
        /// <param name="result">输出几何数据</param>
        template<bool bNormal,bool bUV>
        static  void    build(   float      width
                                ,float      height
                                ,uint       wSegs
                                ,uint       hSegs
                                ,FEPlaneImpl& result)
        {
            build<bNormal,bUV>(width,height,wSegs,hSegs,result.vertices,result.normals,result.uvs,result.indices);
        }

        /// <summary>
        /// 依据宽高与分段数生成平面网格, 输出到指定的顶点/索引容器
        /// </summary>
        /// <param name="width">平面宽度(X 方向)</param>
        /// <param name="height">平面高度(Y 方向)</param>
        /// <param name="wSegs">宽度方向分段数</param>
        /// <param name="hSegs">高度方向分段数</param>
        /// <param name="vs">输出顶点位置</param>
        /// <param name="ns">输出顶点法线</param>
        /// <param name="us">输出顶点 UV</param>
        /// <param name="ids">输出三角形索引</param>
        template<bool bNormal,bool bUV>
        static  void    build(   float      width
                                ,float      height
                                ,uint       wSegs
                                ,uint       hSegs
                                ,floats&    vs
                                ,floats&    ns
                                ,floats&    us
                                ,uints&     ids)
        {
            const auto  wHalf   =   width  * 0.5f;
            const auto  hHalf   =   height * 0.5f;

            const auto  gridX   =   wSegs;
            const auto  gridY   =   hSegs;

            const auto  gridX1  =   gridX + 1;
            const auto  gridY1  =   gridY + 1;

            const auto  segW    =   width  / static_cast<float>(gridX);
            const auto  segH    =   height / static_cast<float>(gridY);

            vs.reserve(gridX1 * gridY1 * 3);
            ns.reserve(gridX1 * gridY1 * 3);
            us.reserve(gridX1 * gridY1 * 2);
            ids.reserve(gridX * gridY * 6);

            const   auto    fGridX  =   static_cast<float>(gridX);
            const   auto    fGridY  =   static_cast<float>(gridY);

            for (unsigned iy = 0; iy < gridY1; iy++)
            {
                const auto fy   =   static_cast<float>(iy);
                const auto y    =   fy * segH - hHalf;
                for (unsigned ix = 0; ix < gridX1; ix++)
                {
                    const auto fx   =   static_cast<float>(ix);
                    const auto x    =   fx * segW - wHalf;

                    vs.insert(vs.end(),{x,-y,0});
                    if constexpr(bNormal)
                    {
                        ns.insert(ns.end(),{0,0,1});
                    }
                    if constexpr(bUV)
                    {
                        float   u   =   fx / fGridX;
                        float   v   =   1.0f - fy / fGridY;
                        us.insert(us.end(),{u,v});
                    }
                }
            }

            for (unsigned iy = 0; iy < gridY; iy++)
            {
                for (unsigned ix = 0; ix < gridX; ix++)
                {
                    const auto a = (ix + gridX1 * iy);
                    const auto b = (ix + gridX1 * (iy + 1));
                    const auto c = ((ix + 1) + gridX1 * (iy + 1));
                    const auto d = ((ix + 1) + gridX1 * iy);

                    ids.push_back(a);
                    ids.push_back(b);
                    ids.push_back(d);
                    ids.push_back(b);
                    ids.push_back(c);
                    ids.push_back(d);
                }
            }
        }
        /// <summary>
        /// 生成平面线框: 只取四个角点与四条外轮廓边(不随分段数细分)
        /// </summary>
        /// <param name="width">平面宽度(X 方向)</param>
        /// <param name="height">平面高度(Y 方向)</param>
        /// <param name="result">输出几何数据</param>
        static  void    buildEdge(float width,float height,FEPlaneImpl& result)
        {
            auto&   vs      =   result.vertices;
            auto&   indices =   result.indices;

            const   auto    wHalf   =   width  * 0.5f;
            const   auto    hHalf   =   height * 0.5f;

            /// 4 个角点
            vs.insert(vs.end(), {-wHalf, -hHalf, 0.0f});
            vs.insert(vs.end(), { wHalf, -hHalf, 0.0f});
            vs.insert(vs.end(), { wHalf,  hHalf, 0.0f});
            vs.insert(vs.end(), {-wHalf,  hHalf, 0.0f});

            /// 4 条外轮廓边(每两个索引一条线段)
            indices.insert(indices.end(), {0, 1, 1, 2, 2, 3, 3, 0});
        }
    };
}
