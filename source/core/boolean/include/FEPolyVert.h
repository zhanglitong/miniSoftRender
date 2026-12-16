#pragma     once
#include    "FECommon.h"
#include    "FETArray.h"
namespace   FE
{

    using ArrayInt   = FETArray<int>;
    using ArrayIVec3 = FETArray<ivec3>;

    struct FEPolyVert
    {
        /// <summary>
        /// X-Y 位置
        /// </summary>
        vec2 pos;
        /// <summary>
        /// 指向另一个顶点向量的 ID 或索引
        /// </summary>
        int idx;
    };

    /// <summary>
    /// 带索引的单个多边形轮廓，绕向为逆时针。首尾点
    /// 隐式相连。应确保所有输入都满足
    /// [&epsilon;-valid](https://github.com/elalish/manifold/wiki/Manifold-Library#definition-of-%CE%B5-valid)。
    /// </summary>
    using SimplePolygonIdx = std::vector<FEPolyVert>;

    /// <summary>
    /// 带索引且含孔洞的多边形集合。各轮廓的顺序任意。
    /// 可以包含任意深度的嵌套孔洞以及任意数量的独立多边形。
    /// 应确保所有输入都满足
    /// [&epsilon;-valid](https://github.com/elalish/manifold/wiki/Manifold-Library#definition-of-%CE%B5-valid)。
    /// </summary>
    using PolygonsIdx = std::vector<SimplePolygonIdx>;

    ArrayIVec3 TriangulateIdx(const PolygonsIdx& polys, double epsilon = -1);

    ArrayIVec3 Triangulate(const Polygons& polygons, double epsilon = -1);

    ExecutionParams& PolygonParams();
}