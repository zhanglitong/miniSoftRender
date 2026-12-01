#pragma     once
#include    "../../FEObject.h"
#include    "../../FEColor.hpp"

namespace   FE
{
    struct  FEParamAabb
    {
        /// <summary>
        /// 立方体的大小
        /// </summary>
        float3  _size   =   {1,1,1};
        /// <summary>
        /// 线框颜色
        /// </summary>
        Rgba8   _color  =   Rgba8(128,128,128,255);
    };

    /// <summary>
    /// 轴对齐包围盒几何数据: 生成 8 个角点与 12 条棱的线索引
    /// </summary>
    class   FEAabbImpl
    {
    public:
        /// <summary>
        /// 线索引(每 2 个索引组成一条线段)
        /// </summary>
        uints       indices;
        /// <summary>
        /// 顶点位置数据(xyz 交错)
        /// </summary>
        floats      vertices;
        /// <summary>
        /// 顶点法线数据(线框不使用, 保持为空)
        /// </summary>
        floats      normals;
        /// <summary>
        /// 顶点 UV 数据(线框不使用, 保持为空)
        /// </summary>
        floats      uvs;
        /// <summary>
        /// 顶点颜色数据
        /// </summary>
        Rgba8s      colors;
    public:
        /// <summary>
        /// 依据参数生成立方体线框的顶点与线段索引
        /// </summary>
        /// <param name="params">包围盒尺寸与线框颜色</param>
        /// <param name="result">输出几何数据</param>
        template<bool bNormal,bool bUV>
        static  void    build(const FEParamAabb& params,FEAabbImpl& result)
        {
            auto&   vs      =   result.vertices;
            auto&   indices =   result.indices;
            auto&   colors  =   result.colors;

            const auto  half    =   params._size * 0.5f;
            const float hx = half.x, hy = half.y, hz = half.z;

            // 8 corner vertices
            vs.insert(vs.end(), {-hx, -hy, -hz});   // 0
            vs.insert(vs.end(), { hx, -hy, -hz});   // 1
            vs.insert(vs.end(), { hx,  hy, -hz});   // 2
            vs.insert(vs.end(), {-hx,  hy, -hz});   // 3
            vs.insert(vs.end(), {-hx, -hy,  hz});   // 4
            vs.insert(vs.end(), { hx, -hy,  hz});   // 5
            vs.insert(vs.end(), { hx,  hy,  hz});   // 6
            vs.insert(vs.end(), {-hx,  hy,  hz});   // 7

            // 8 vertex colors
            colors.insert(colors.end(), 8, params._color);

            // 12 edges (line indices)
            indices.insert(indices.end(), {0,1, 1,2, 2,3, 3,0});        // bottom face
            indices.insert(indices.end(), {4,5, 5,6, 6,7, 7,4});        // top face
            indices.insert(indices.end(), {0,4, 1,5, 2,6, 3,7});        // vertical edges
        }
    };
}
