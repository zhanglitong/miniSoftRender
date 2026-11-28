#pragma     once
#include    "manifold/common.h"
#include    "vec.h"
namespace manifold 
{

    using  ArrayInt    =   TArray<int>;
    using  ArrayIVec3  =   TArray<ivec3>;
    
    struct PolyVert 
    {
      /// X-Y position
      vec2 pos;
      /// ID or index into another vertex vector
      int idx;
    };

    /**
     * @brief Single polygon contour, wound CCW, with indices. First and last point
     * are implicitly connected. Should ensure all input is
     * [&epsilon;-valid](https://github.com/elalish/manifold/wiki/Manifold-Library#definition-of-%CE%B5-valid).
     */
    using   SimplePolygonIdx    =   std::vector<PolyVert>;

    /**
     * @brief Set of indexed polygons with holes. Order of contours is arbitrary.
     * Can contain any depth of nested holes and any number of separate polygons.
     * Should ensure all input is
     * [&epsilon;-valid](https://github.com/elalish/manifold/wiki/Manifold-Library#definition-of-%CE%B5-valid).
     */
    using   PolygonsIdx         =   std::vector<SimplePolygonIdx>;
  
    std::vector<ivec3>  TriangulateIdx(const PolygonsIdx &polys,double epsilon = -1);

    std::vector<ivec3>  Triangulate(const Polygons &polygons, double epsilon = -1);

    ExecutionParams &   PolygonParams();
} 