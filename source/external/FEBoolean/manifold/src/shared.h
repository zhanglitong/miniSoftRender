#pragma     once

#include    "./parallel.h"
#include    "./sparse.h"
#include    "./utils.h"
#include    "manifold/vec.h"

namespace manifold 
{

    inline vec3     SafeNormalize(vec3 v) 
    {
      v = glm::normalize(v);
      return std::isfinite(v.x) ? v : vec3(0.0);
    }

    inline double   MaxEpsilon(double minEpsilon, const Box& bBox) 
    {
      double epsilon = std::max(minEpsilon, kPrecision * bBox.Scale());
      return std::isfinite(epsilon) ? epsilon : -1;
    }

    inline int      NextHalfedge(int current) 
    {
      ++current;
      if (current % 3 == 0) current -= 3;
      return current;
    }

    inline mat3     NormalTransform(const mat3x4& transform) 
    {
      return glm::inverse(glm::transpose(mat3(transform)));
    }

    /// <summary>
    /// 通过使用法线最接近的轴对齐投影而不是沿法线的投影，来避免引入任何舍入误差。
    /// 计算出一个与坐标轴对齐的投影矩阵。它将三维法向量投影到一个二维平面上，平面是与法向量的主要分量垂直的。
    /// 具体来说，这段代码根据法向量的最大分量，选择与法向量垂直的平面，并生成相应的投影矩阵
    /// </summary>
    /// <param name="normal">要计算投影的法线向量</param>
    /// <returns></returns>
    inline mat2x3   GetAxisAlignedProjection(vec3 normal) 
    {
      vec3      absNormal = glm::abs(normal);
      double    xyzMax;
      mat3x2    projection;
      if (absNormal.z > absNormal.x && absNormal.z > absNormal.y) 
      {
        projection = mat3x2({1.0, 0.0, 0.0},    {0.0, 1.0, 0.0});
        xyzMax = normal.z;
      } 
      else if (absNormal.y > absNormal.x) 
      {
        projection = mat3x2({0.0, 0.0, 1.0},    {1.0, 0.0, 0.0});
        xyzMax = normal.y;
      } 
      else 
      {
        projection = mat3x2({0.0, 1.0, 0.0},    {0.0, 0.0, 1.0});
        xyzMax = normal.x;
      }
      if (xyzMax < 0) 
        projection[0] *= -1.0;
      return glm::transpose(projection);
    }

    inline vec3     GetBarycentric(const vec3& v, const mat3& triPos,double tolerance) 
    {
      const mat3 edges(triPos[2] - triPos[1], triPos[0] - triPos[2],triPos[1] - triPos[0]);
      const vec3 d2(glm::dot(edges[0], edges[0]), glm::dot(edges[1], edges[1]),glm::dot(edges[2], edges[2]));
      const int longSide = d2[0] > d2[1] && d2[0] > d2[2] ? 0
                           : d2[1] > d2[2]                ? 1
                                                          : 2;
      const vec3    crossP  =   glm::cross(edges[0], edges[1]);
      const double  area2   =   glm::dot(crossP, crossP);
      const double  tol2    =   tolerance * tolerance;

      vec3 _uvw(0.0);
      for (const int i : {0, 1, 2}) 
      {
        const vec3 dv = v - triPos[i];
        if (glm::dot(dv, dv) < tol2) 
        {
          // Return exactly equal if within tolerance of vert.
          _uvw[i] = 1;
          return _uvw;
        }
      }

      if (d2[longSide] < tol2) 
      {  // point
        return vec3(1, 0, 0);
      } 
      else if (area2 > d2[longSide] * tol2) 
      {  // triangle
        for (const int i : {0, 1, 2}) 
        {
          const int     j       =   next3(i);
          const vec3    crossPv =   glm::cross(edges[i], v - triPos[j]);
          const double  area2v  =   glm::dot(crossPv, crossPv);
          // Return exactly equal if within tolerance of edge.
          _uvw[i] = area2v < d2[i] * tol2 ? 0 : glm::dot(crossPv, crossP);
        }
        _uvw /= (_uvw[0] + _uvw[1] + _uvw[2]);
        return _uvw;
      } 
      else 
      {  // line
        const int   nextV   =   next3(longSide);
        const double alpha  =   glm::dot(v - triPos[nextV], edges[longSide]) / d2[longSide];
        _uvw[longSide]       =   0;
        _uvw[nextV]          =   1 - alpha;
        const int lastV     =   next3(nextV);
        _uvw[lastV] = alpha;
        return _uvw;
      }
    }

    /// <summary>
    /// The fundamental component of the halfedge data structure used for storing and operating on the Manifold.
    /// </summary>
    struct Halfedge 
    {
        int _startVert;
        int _endVert;
        int _pairedHalfedge;
        bool isForward() const { return _startVert < _endVert; }
        bool operator<(const Halfedge& other) const 
        {
            return _startVert == other._startVert ? _endVert < other._endVert : _startVert < other._startVert;
        }
    };

    struct Barycentric 
    {
        int   tri;
        vec4  _uvw;
    };

    struct TriRef 
    {
        /// The unique ID of the mesh instance of this triangle. If .meshID and .tri
        /// match for two triangles, then they are coplanar and came from the same
        /// face.
        int meshID;
        /// The OriginalID of the mesh this triangle came from. This ID is ideal for
        /// reapplying properties like UV coordinates to the output mesh.
        int originalID;
        /// Probably the triangle index of the original triangle this was part of:
        /// Mesh.triVerts[tri], but it's an input, so just pass it along unchanged.
        int tri;
        /// Triangles with the same face ID are coplanar.
        int faceID;

        bool SameFace(const TriRef& other) const 
        {
            return meshID == other.meshID && faceID == other.faceID;
        }
    };

    /// <summary>
    /// This is a temporary edge structure which only stores edges forward and references the halfedge it was created from.
    /// </summary>
    struct TmpEdge 
    {
        int   _first;
        int   _second;
        int   _halfedgeIdx;

        TmpEdge() 
        {}
        TmpEdge(int start, int end, int idx) 
        {
            _first       =   std::min(start, end);
            _second      =   std::max(start, end);
            _halfedgeIdx =   idx;
        }

        bool operator<(const TmpEdge& other) const 
        {
            return _first == other._first ? _second < other._second : _first < other._first;
        }
    };


    using   TmpEdgeView =   TArray<TmpEdge>;

    TmpEdgeView inline createTmpEdges(const TArray<Halfedge>& halfedge) 
    {
        TmpEdgeView edges(halfedge.size());
        for_each_n(autoPolicy(edges.size()), countAt(0), edges.size(),
                 [&edges, &halfedge](const int idx) 
                 {
                   auto&    half        =   halfedge[idx];
                            edges[idx]  =   TmpEdge(half._startVert, half._endVert,half.isForward() ? idx : -1);
                 });

        size_t numEdge =  remove_if(  edges.begin()
                                    , edges.end()
                                    ,[](const TmpEdge& edge) { return edge._halfedgeIdx < 0; }) - edges.begin();
        DEBUG_ASSERT(numEdge == halfedge.size() / 2, topologyErr, "Not oriented!");
        edges.resize(numEdge);
        return edges;
    }

    template <const bool inverted>
    struct ReindexEdge 
    {
        TArrayView<const TmpEdge> edges;
        SparseIndices& indices;

        inline  void operator()(size_t i) 
        {
          int&    edge =  indices.get(i, inverted);
                  edge =  edges[edge]._halfedgeIdx;
        }
    };
}



namespace   manifold
{
    //using namespace manifold;
    using   HalfedgeView    =   TArrayView<Halfedge>;
    using   Vec4View        =   TArrayView<vec4>;
    inline int  flipHalfedge(int halfedge) 
    {
        const int tri     =   halfedge / 3;
        const int vert    =   2 - (halfedge - 3 * tri);
        return 3 * tri + vert;
    }

    struct  TransformNormals 
    {
        mat3  transform;

        vec3  operator()(vec3 normal) const 
        {
            normal = glm::normalize(transform * normal);
            if (std::isnan(normal.x)) normal = vec3(0.0);
            return normal;
        }
    };

    struct  TransformTangents 
    {
        Vec4View                    _tangent;
        const int                   _edgeOffset;
        const mat3                  _transform;
        const bool                  _invert;
        TArrayView<const vec4>      _oldTangents;
        TArrayView<const Halfedge>  _halfedge;

        void operator()(const int edgeOut) 
        {
            const int edgeIn =  _invert ? _halfedge[flipHalfedge(edgeOut)]._pairedHalfedge : edgeOut;
            _tangent[edgeOut + _edgeOffset] =   vec4(_transform * vec3(_oldTangents[edgeIn]), _oldTangents[edgeIn].w);
        }
    };

    struct FlipTris 
    {
        HalfedgeView _halfedgeView;

        void operator()(const int tri)
        {
            std::swap(_halfedgeView[3 * tri], _halfedgeView[3 * tri + 2]);

            for (const int i : {0, 1, 2}) 
            {
                std::swap(_halfedgeView[3 * tri + i]._startVert, _halfedgeView[3 * tri + i]._endVert);
                _halfedgeView[3 * tri + i]._pairedHalfedge =    flipHalfedge(_halfedgeView[3 * tri + i]._pairedHalfedge);
            }
        }
    };
} 
