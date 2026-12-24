
#pragma     once

#include    "../../FEObject.h"


namespace   FE
{
    struct  FEParamCylinder
    {
        /// <summary>
        /// 圆柱体顶部圆盘的半径
        /// 说明：默认值为 1。如果设置为 0，则会生成一个圆锥体
        /// </summary>
        float   radiusTop       =   1.0f;
        /// <summary>
        /// 圆柱体底部圆盘的半径
        /// </summary>
        float   radiusBottom    =   1.0f;
        /// <summary>
        /// 圆柱体的高度(即顶部与底部圆心之间的距离)
        /// </summary>
        float   height          =   1.0f;
        /// <summary>
        /// 圆周方向的分段数（侧面由多少个平面组成）
        /// 默认值为 32，与 PRCN/PRRT/PRCP/PRDH 等回转基本体保持一致。数值越大，圆柱侧面越圆滑；数值越小(如 3 或 4)，可以生成三棱柱或四棱柱.
        /// </summary>
        uint    radialSegments  =   32;
        /// <summary>
        /// 默认值为 1。如果需要对圆柱进行顶点位移(如弯曲效果)，通常需要增加此值.
        /// </summary>
        uint    heightSegments  =   1;
        /// <summary>
        /// 圆周起始角度,默认值为 0(通常对应 X 轴正方向).
        /// </summary>
        float   thetaStart      =   0.0f;
        /// <summary>
        /// 圆周绘制的中心角大小
        /// 默认值为 TWO_PI(即 2π，完整的一圈)。如果设置小于 2π，则会生成缺口圆柱(扇形柱体).
        /// </summary>
        float   thetaLength     =   float(TWO_PI);
        /// <summary>
        /// 是否封口,默认值为 false(有顶盖和底盖)。如果设为 true，则圆柱体是两端打通的管状.
        /// </summary>
        bool    openEnded       =   false;
    };

    using   Param   =   FEParamCylinder;

    /// <summary>
    /// 圆柱几何数据: 侧面躯干加可选顶/底封盖
    /// </summary>
    class   FECylinderImpl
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
        /// 依据参数生成圆柱网格并写入结果对象
        /// </summary>
        /// <param name="params">圆柱参数</param>
        /// <param name="result">输出几何数据</param>
        template<bool bNormal,bool bUV>
        static  void    build(const Param& params,FECylinderImpl& result)
        {
            build<bNormal,bUV>(params,result.vertices,result.normals,result.uvs,result.indices);
        }
        /// <summary>
        /// 依据参数生成圆柱网格, 输出到指定的顶点/索引容器
        /// </summary>
        /// <param name="params">圆柱参数</param>
        /// <param name="vs">输出顶点位置</param>
        /// <param name="ns">输出顶点法线</param>
        /// <param name="us">输出顶点 UV</param>
        /// <param name="ids">输出三角形索引</param>
        template<bool bNormal,bool bUV>
        static  void    build(   const Param& params
                                ,floats&    vs
                                ,floats&    ns
                                ,floats&    us
                                ,uints&     ids)
        {
            uints&  indices     =   ids;
            uint    index       =   0;
            auto    halfHeight  =   params.height / 2;
            std::vector<uints> indexArray;

            /// <summary>
            /// 生成侧面躯干: 逐行绕圆周生成顶点并连接成三角形
            /// </summary>
            auto    generateTorso   =   [&]
            {
                float3  normal;
                float3  vertex;
                // this will be used to calculate the normal
                const auto slope = (params.radiusBottom - params.radiusTop) / params.height;
                // generate vertices, normals and uvs
                for (uint y = 0; y <= params.heightSegments; y++)
                {
                    uints   indexRow;
                    const auto  v       =   (float)(y) / (float)(params.heightSegments);
                    // calculate the radius of the current row
                    const auto radius   =   v * (params.radiusBottom - params.radiusTop) + params.radiusTop;

                    for (uint x = 0; x <= params.radialSegments; x++) {

                        const auto u        =   (float)(x) / (float)(params.radialSegments);
                        const auto theta    =   u * params.thetaLength + params.thetaStart;
                        const auto sinTheta =   std::sin(theta);
                        const auto cosTheta =   std::cos(theta);
                        // vertex
                        vertex.x    =   radius * sinTheta;
                        vertex.y    =   -v * params.height + halfHeight;
                        vertex.z    =   radius * cosTheta;
                        vs.insert(vs.end(),{vertex.x,vertex.y,vertex.z});
                        // normal
                        if constexpr(bNormal)
                        {
                            normal  =   float3(sinTheta, slope, cosTheta);
                            normal  =   FE::normalize(normal);
                            ns.insert(ns.end(),{normal.x,normal.y,normal.z});
                        }
                        // uv
                        if constexpr(bUV)
                        {
                            us.insert(us.end(),{u, 1 - v});
                        }
                        // save index of vertex in respective row
                        indexRow.emplace_back(index++);
                    }

                    // now save vertices of the row in our index array
                    indexArray.emplace_back(indexRow);
                }
                // generate indices
                for (uint x = 0; x < params.radialSegments; x++)
                {
                    for (uint y = 0; y < params.heightSegments; y++)
                    {
                        const auto a = indexArray[y][x];
                        const auto b = indexArray[y + 1][x];
                        const auto c = indexArray[y + 1][x + 1];
                        const auto d = indexArray[y][x + 1];
                        // faces
                        indices.insert(indices.end(), {a, b, d});
                        indices.insert(indices.end(), {b, c, d});
                    }
                }
            };

            generateTorso();

            /// <summary>
            /// 生成顶盖或底盖(每个扇形段各自一个中心顶点, 保证 UV 正确)
            /// </summary>
            /// <param name="top">true 生成顶盖, false 生成底盖</param>
            auto generateCap = [&](bool top)
            {
                // save the index of the first center vertex
                auto    centerIndexStart = index;
                float2  uv;
                float3  vertex;
                float   radius    = (top) ? params.radiusTop : params.radiusBottom;
                float   sign      = (top) ? 1.0f : -1.0f;

                // first we generate the center vertex data of the cap.
                // because the geometry needs one set of uvs per face,
                // we must generate a center vertex per face/segment

                for (uint x = 1; x <= params.radialSegments; x++)
                {
                    vs.insert(vs.end(),{0, halfHeight * sign, 0});
                    // normal
                    if constexpr(bNormal)
                        ns.insert(ns.end(),{0, sign, 0});
                    // uv
                    if constexpr(bUV)
                        us.insert(us.end(),{0.5f, 0.5f});
                    // increase index
                    index++;
                }
                // save the index of the last center vertex
                const auto centerIndexEnd = index;
                // now we generate the surrounding vertices, normals and uvs
                for (uint x = 0; x <= params.radialSegments; x++)
                {
                    float u         =   (float)(x)/(float)(params.radialSegments);
                    float theta     =   u * params.thetaLength + params.thetaStart;

                    float cosTheta  =   std::cos(theta);
                    float sinTheta  =   std::sin(theta);
                    // vertex
                    vertex.x        =   radius * sinTheta;
                    vertex.y        =   halfHeight * sign;
                    vertex.z        =   radius * cosTheta;
                    vs.insert(vs.end(),{vertex.x,vertex.y,vertex.z});
                    // normal
                    if constexpr(bNormal)
                        ns.insert(ns.end(), {0, sign, 0});
                    // uv
                    if constexpr(bUV)
                    {
                        uv.x    =   (cosTheta * 0.5f) + 0.5f;
                        uv.y    =   (sinTheta * 0.5f * sign) + 0.5f;
                        us.insert(us.end(),{uv.x, uv.y});
                    }
                    // increase index
                    ++index;
                }
                // generate indices
                for (uint x = 0; x < params.radialSegments; x++)
                {
                    uint c = centerIndexStart + x;
                    uint i = centerIndexEnd + x;
                    // face top
                    if (top)
                        indices.insert(indices.end(), {i, i + 1, c});
                    // face bottom
                    else
                        indices.insert(indices.end(), {i + 1, i, c});
                }
            };

            if (!params.openEnded)
            {
                if (params.radiusTop > 0)      generateCap(true);
                if (params.radiusBottom > 0)   generateCap(false);
            }
        }
        /// <summary>
        /// 生成圆柱线框: 侧面每个圆周分段一条母线, 顶/底封口按圆周分段数连成折线
        /// </summary>
        /// <param name="params">圆柱参数</param>
        /// <param name="result">输出几何数据</param>
        static  void    buildEdge(const Param& params,FECylinderImpl& result)
        {
            auto&   vs      =   result.vertices;
            auto&   indices =   result.indices;
            if (params.radialSegments == 0)
                return;

            const   auto    halfHeight  =   params.height * 0.5f;
            /// 完整圆周首尾顶点重合, 圆周上只取 radialSegments 个点; 缺口圆柱需要多一个收尾点
            const   bool    fullCircle  =   std::abs(params.thetaLength - float(TWO_PI)) < 1e-4f;
            const   uint    ringCount   =   fullCircle ? params.radialSegments : params.radialSegments + 1;

            /// 半径为 0 的一端退化为尖顶(圆锥/棱锥), 只生成一个顶点
            const   bool    hasBottom   =   params.radiusBottom > 0;
            const   bool    hasTop      =   params.radiusTop    > 0;

            /// 底圈顶点: 底圈在前, 顶圈紧随其后
            if (hasBottom)
            {
                for (uint i = 0; i < ringCount; i++)
                {
                    const   auto    theta   =   (float(i) / float(params.radialSegments)) * params.thetaLength + params.thetaStart;
                    vs.insert(vs.end(), {params.radiusBottom * std::sin(theta), -halfHeight, params.radiusBottom * std::cos(theta)});
                }
            }
            else
            {
                vs.insert(vs.end(), {0.0f, -halfHeight, 0.0f});
            }
            const   uint    topBase     =   uint(vs.size() / 3);

            if (hasTop)
            {
                for (uint i = 0; i < ringCount; i++)
                {
                    const   auto    theta   =   (float(i) / float(params.radialSegments)) * params.thetaLength + params.thetaStart;
                    vs.insert(vs.end(), {params.radiusTop * std::sin(theta), halfHeight, params.radiusTop * std::cos(theta)});
                }
            }
            else
            {
                vs.insert(vs.end(), {0.0f, halfHeight, 0.0f});
            }

            /// 侧面母线: 底圈顶点与顶圈对应顶点相连(尖顶共用同一个顶点)
            for (uint i = 0; i < ringCount; i++)
            {
                const   uint    bottomIndex =   hasBottom ? i : 0;
                const   uint    topIndex    =   hasTop ? (topBase + i) : topBase;
                indices.insert(indices.end(), {bottomIndex, topIndex});
            }

            /// 顶/底封口圆周: 相邻顶点相连, 完整圆周时首尾闭合
            for (uint ring = 0; ring < 2; ring++)
            {
                if ((ring == 0) ? (!hasBottom) : (!hasTop))
                    continue;
                const   uint    base    =   (ring == 0) ? 0 : topBase;
                for (uint i = 0; i + 1 < ringCount; i++)
                    indices.insert(indices.end(), {base + i, base + i + 1});
                if (fullCircle)
                    indices.insert(indices.end(), {base + ringCount - 1, base});
            }
        }
    };
}
