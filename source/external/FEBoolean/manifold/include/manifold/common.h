#pragma     once
#include    <limits>
#include    <vector>
#include    <chrono>
#include    <array>
#include    <cmath>
#include    <type_traits>

#ifndef GLM_ENABLE_EXPERIMENTAL
#define GLM_ENABLE_EXPERIMENTAL
#endif

#include    "glm/glm.hpp"
#include    "glm/gtc/quaternion.hpp"
#include    "glm/gtx/quaternion.hpp"

namespace manifold 
{
    /// <summary>glm 矩阵按 "列 x 行" 命名,这里保持原 manifold 的 "行 x 列" 别名语义</summary>
    using vec2      =   glm::dvec2;
    using vec3      =   glm::dvec3;
    using vec4      =   glm::dvec4;
    using bvec4     =   glm::bvec4;
    using mat2      =   glm::dmat2;
    using mat3x2    =   glm::dmat2x3;
    using mat4x2    =   glm::dmat2x4;
    using mat2x3    =   glm::dmat3x2;
    using mat3      =   glm::dmat3;
    using mat4x3    =   glm::dmat3x4;
    using mat3x4    =   glm::dmat4x3;
    using mat4      =   glm::dmat4;
    using ivec2     =   glm::ivec2;
    using ivec3     =   glm::ivec3;
    using ivec4     =   glm::ivec4;
    using quat      =   glm::dquat;

    /// <summary>标量是否为有限值(glm 未提供 isfinite)</summary>
    inline bool isfinite(double x)
    {
        return  std::isfinite(x);
    }

    /// <summary>向量逐分量是否为有限值,返回布尔向量,可配合 glm::all 使用</summary>
    template <glm::length_t N,typename T,glm::precision P>
    inline glm::vec<N,bool,P> isfinite(const glm::vec<N,T,P>& v)
    {
        glm::vec<N,bool,P> result;
        for (glm::length_t i = 0; i < N; ++i)
            result[i] = std::isfinite(v[i]);
        return  result;
    }

    /// <summary>矩阵所有分量是否为有限值</summary>
    template <glm::length_t C,glm::length_t R,typename T,glm::precision P>
    inline bool isfinite(const glm::mat<C,R,T,P>& m)
    {
        for (glm::length_t c = 0; c < C; ++c)
        {
            for (glm::length_t r = 0; r < R; ++r)
            {
                if (!std::isfinite(m[c][r]))
                    return  false;
            }
        }
        return  true;
    }


    // Constants used for calculation of Givens quaternions
    inline constexpr double     _gamma          =   5.82842712474619;    // sqrt(8)+3;
    inline constexpr double     _cStar          =   0.9238795325112867;  // cos(pi/8)
    inline constexpr double     _sStar          =   0.3826834323650898;  // sin(pi/8)
    // Threshold value
    inline constexpr double     _SVD_EPSILON    =   1e-6;
    // Iteration counts for Jacobi Eigen Analysis, influences precision
    inline constexpr int        JACOBI_STEPS    =   12;



    constexpr double    kPi        =   3.14159265358979323846264338327950288;
    constexpr double    kTwoPi     =   6.28318530717958647692528676655900576;
    constexpr double    kHalfPi    =   1.57079632679489661923132169163975144;

    constexpr int       kCrossing   = -2;
    constexpr int       kNone       = -1;
    inline const ivec4  kVoxelOffset(1, 1, 1, 0);
    // Maximum fraction of spacing that a vert can move.
    constexpr double    kS          =   0.25;
    // Corresponding approximate distance ratio bound.
    constexpr double    kD          =   1 / kS - 1;
    // Maximum number of opposed verts (of 7) to allow collapse.
    constexpr int       kMaxOpposed =   3;


    // Adjustable parameters
    constexpr   int     kInitialLength          =   128;
    constexpr   int     kLengthMultiple         =   4;
    constexpr   int     kSequentialThreshold    =   512;
    // Fundamental constants
    constexpr   int     kRoot                   =   1;
    //constexpr   int     kParallelThreshold      =   128;


    constexpr double    kPrecision              =   1e-12;
    constexpr int       kParallelThreshold      =   4096;

    /// <summary>
    /// Stand-in for C++23's operator""uz (P0330R8)[https://wg21.link/P0330R8].
    /// </summary>
    /// <param name="n"></param>
    /// <returns></returns>
    [[nodiscard]] constexpr std::size_t operator""_uz(unsigned long long n) noexcept 
    {
        return n;
    }

    inline  int next3(int i) 
    {
        const ivec3 data(1, 2, 0);
        return data[i];
    }

    inline  int prev3(int i) 
    {
        const ivec3 data(2, 0, 1);
        return data[i];
    }

    /**
     * Convert degrees to radians.
     *
     * @param a Angle in degrees.
     */
    constexpr double radians(double a) { return a * kPi / 180; }

    /**
     * Convert radians to degrees.
     *
     * @param a Angle in radians.
     */
    constexpr double degrees(double a) { return a * 180 / kPi; }

    /**
     * Performs smooth Hermite interpolation between 0 and 1 when edge0 < x < edge1.
     *
     * @param edge0 Specifies the value of the lower edge of the Hermite function.
     * @param edge1 Specifies the value of the upper edge of the Hermite function.
     * @param a Specifies the source value for interpolation.
     */
    inline double smoothstep(double edge0, double edge1, double a) 
    {
      const double x = glm::clamp((a - edge0) / (edge1 - edge0), 0.0, 1.0);
      return x * x * (3 - 2 * x);
    }

    /**
     * Sine function where multiples of 90 degrees come out exact.
     *
     * @param x Angle in degrees.
     */
    inline double sind(double x) 
    {
      if (!isfinite(x)) return sin(x);
      if (x < 0.0) return -sind(-x);
      int quo;
      x = remquo(fabs(x), 90.0, &quo);
      switch (quo % 4) {
        case 0:
          return sin(radians(x));
        case 1:
          return cos(radians(x));
        case 2:
          return -sin(radians(x));
        case 3:
          return -cos(radians(x));
      }
      return 0.0;
    }

    /**
     * Cosine function where multiples of 90 degrees come out exact.
     *
     * @param x Angle in degrees.
     */
    inline double cosd(double x) { return sind(x + 90.0); }
    /** @} */

    /** @addtogroup Structs
     * @ingroup Core
     * @brief Miscellaneous data structures for interfacing with this library.
     *  @{
     */

    /**
     * @brief Single polygon contour, wound CCW. First and last point are implicitly
     * connected. Should ensure all input is
     * [&epsilon;-valid](https://github.com/elalish/manifold/wiki/Manifold-Library#definition-of-%CE%B5-valid).
     */
    using SimplePolygon = std::vector<vec2>;

    /**
     * @brief Set of polygons with holes. Order of contours is arbitrary. Can
     * contain any depth of nested holes and any number of separate polygons. Should
     * ensure all input is
     * [&epsilon;-valid](https://github.com/elalish/manifold/wiki/Manifold-Library#definition-of-%CE%B5-valid).
     */
    using Polygons = std::vector<SimplePolygon>;

    /**
     * @brief Defines which edges to sharpen and how much for the Manifold.Smooth()
     * constructor.
     */
    struct Smoothness {
      /// The halfedge index = 3 * tri + i, referring to Mesh.triVerts[tri][i].
      size_t halfedge;
      /// A value between 0 and 1, where 0 is sharp and 1 is the default and the
      /// curvature is interpolated between these values. The two paired halfedges
      /// can have different values while maintaining C-1 continuity (except for 0).
      double smoothness;
    };

    /**
     * @brief Axis-aligned 3D box, primarily for bounding.
     */
    struct Box 
    {
      vec3 min = vec3(std::numeric_limits<double>::infinity());
      vec3 max = vec3(-std::numeric_limits<double>::infinity());

      /**
       * Default constructor is an infinite box that contains all space.
       */
      Box() 
      {}

      /**
       * Creates a box that contains the two given points.
       */
      Box(const vec3 p1, const vec3 p2)
      {
        min = glm::min(p1, p2);
        max = glm::max(p1, p2);
      }

      /**
       * Returns the dimensions of the Box.
       */
      vec3 Size() const { return max - min; }

      /**
       * Returns the center point of the Box.
       */
      vec3 Center() const { return 0.5 * (max + min); }

      /**
       * Returns the absolute-largest coordinate value of any contained
       * point.
       */
      double Scale() const 
      {
        vec3 absMax = glm::max(glm::abs(min), glm::abs(max));
        return glm::max(absMax.x, glm::max(absMax.y, absMax.z));
      }

      /**
       * Does this box contain (includes equal) the given point?
       */
      bool Contains(const vec3& p) const 
      {
        return glm::all(glm::greaterThanEqual(p, min)) && glm::all(glm::greaterThanEqual(max, p));
      }

      /**
       * Does this box contain (includes equal) the given box?
       */
      bool Contains(const Box& box) const
      {
        return glm::all(glm::greaterThanEqual(box.min, min)) &&
               glm::all(glm::greaterThanEqual(max, box.max));
      }

      /**
       * Expand this box to include the given point.
       */
      void Union(const vec3 p) 
      {
        min = glm::min(min, p);
        max = glm::max(max, p);
      }

      /**
       * Expand this box to include the given box.
       */
      Box Union(const Box& box) const 
      {
        Box out;
        out.min = glm::min(min, box.min);
        out.max = glm::max(max, box.max);
        return out;
      }

      /**
       * Transform the given box by the given axis-aligned affine transform.
       *
       * Ensure the transform passed in is axis-aligned (rotations are all
       * multiples of 90 degrees), or else the resulting bounding box will no longer
       * bound properly.
       */
      Box Transform(const mat3x4& transform) const 
      {
        Box out;
        vec3 minT = transform * vec4(min, 1.0);
        vec3 maxT = transform * vec4(max, 1.0);
        out.min = glm::min(minT, maxT);
        out.max = glm::max(minT, maxT);
        return out;
      }

      /**
       * Shift this box by the given vector.
       */
      Box operator+(vec3 shift) const 
      {
        Box out;
        out.min = min + shift;
        out.max = max + shift;
        return out;
      }

      /**
       * Shift this box in-place by the given vector.
       */
      Box& operator+=(vec3 shift) 
      {
        min += shift;
        max += shift;
        return *this;
      }

      /**
       * Scale this box by the given vector.
       */
      Box operator*(vec3 scale) const 
      {
        Box out;
        out.min = min * scale;
        out.max = max * scale;
        return out;
      }

      /**
       * Scale this box in-place by the given vector.
       */
      Box& operator*=(vec3 scale) 
      {
        min *= scale;
        max *= scale;
        return *this;
      }

      /**
       * Does this box overlap the one given (including equality)?
       */
      bool DoesOverlap(const Box& box) const 
      {
        return min.x <= box.max.x && min.y <= box.max.y && min.z <= box.max.z &&
               max.x >= box.min.x && max.y >= box.min.y && max.z >= box.min.z;
      }

      /**
       * Does the given point project within the XY extent of this box
       * (including equality)?
       */
      bool DoesOverlap(vec3 p) const 
      {  // projected in z
        return p.x <= max.x && p.x >= min.x && p.y <= max.y && p.y >= min.y;
      }

      /**
       * Does this box have finite bounds?
       */
      bool IsFinite() const 
      {
        return glm::all(isfinite(min)) && glm::all(isfinite(max));
      }
    };

    /**
     * @brief Axis-aligned 2D box, primarily for bounding.
     */
    struct Rect 
    {
      vec2 min = vec2(std::numeric_limits<double>::infinity());
      vec2 max = vec2(-std::numeric_limits<double>::infinity());

      /**
       * Default constructor is an empty rectangle..
       */
      Rect() 
      {}

      /**
       * Create a rectangle that contains the two given points.
       */
      Rect(const vec2 a, const vec2 b) 
      {
        min = glm::min(a, b);
        max = glm::max(a, b);
      }

      /**
       * Return the dimensions of the rectangle.
       */
      vec2 Size() const { return max - min; }

      /**
       * Return the area of the rectangle.
       */
      double Area() const 
      {
        auto sz = Size();
        return sz.x * sz.y;
      }

      /**
       * Returns the absolute-largest coordinate value of any contained
       * point.
       */
      double Scale() const 
      {
        vec2 absMax = glm::max(glm::abs(min), glm::abs(max));
        return glm::max(absMax.x, absMax.y);
      }

      /**
       * Returns the center point of the rectangle.
       */
      vec2 Center() const { return 0.5 * (max + min); }

      /**
       * Does this rectangle contain (includes on border) the given point?
       */
      bool Contains(const vec2& p) const 
      {
        return glm::all(glm::greaterThanEqual(p, min)) && glm::all(glm::greaterThanEqual(max, p));
      }

      /**
       * Does this rectangle contain (includes equal) the given rectangle?
       */
      bool Contains(const Rect& rect) const
      {
        return glm::all(glm::greaterThanEqual(rect.min, min)) &&glm::all(glm::greaterThanEqual(max, rect.max));
      }

      /**
       * Does this rectangle overlap the one given (including equality)?
       */
      bool DoesOverlap(const Rect& rect) const 
      {
        return     min.x <= rect.max.x 
                && min.y <= rect.max.y 
                && max.x >= rect.min.x 
                && max.y >= rect.min.y;
      }

      /**
       * Is the rectangle empty (containing no space)?
       */
      bool IsEmpty() const { return max.y <= min.y || max.x <= min.x; };

      /**
       * Does this recangle have finite bounds?
       */
      bool IsFinite() const 
      {
        return glm::all(isfinite(min)) && glm::all(isfinite(max));
      }

      /**
       * Expand this rectangle (in place) to include the given point.
       */
      void Union(const vec2 p) 
      {
        min = glm::min(min, p);
        max = glm::max(max, p);
      }

      /**
       * Expand this rectangle to include the given Rect.
       */
      Rect Union(const Rect& rect) const 
      {
        Rect out;
        out.min = glm::min(min, rect.min);
        out.max = glm::max(max, rect.max);
        return out;
      }

      /**
       * Shift this rectangle by the given vector.
       */
      Rect operator+(const vec2 shift) const 
      {
        Rect out;
        out.min = min + shift;
        out.max = max + shift;
        return out;
      }

      /**
       * Shift this rectangle in-place by the given vector.
       */
      Rect& operator+=(const vec2 shift) 
      {
        min += shift;
        max += shift;
        return *this;
      }

      /**
       * Scale this rectangle by the given vector.
       */
      Rect operator*(const vec2 scale) const 
      {
        Rect out;
        out.min = min * scale;
        out.max = max * scale;
        return out;
      }

      /**
       * Scale this rectangle in-place by the given vector.
       */
      Rect& operator*=(const vec2 scale) 
      {
        min *= scale;
        max *= scale;
        return *this;
      }

      /**
       * Transform the rectangle by the given axis-aligned affine transform.
       *
       * Ensure the transform passed in is axis-aligned (rotations are all
       * multiples of 90 degrees), or else the resulting rectangle will no longer
       * bound properly.
       */
      Rect Transform(const mat2x3& m) const 
      {
        Rect rect;
        rect.min = m * vec3(min, 1);
        rect.max = m * vec3(max, 1);
        return rect;
      }
    };

    /**
     * @brief Boolean operation type: Add (Union), Subtract (Difference), and
     * Intersect.
     */
    enum class OpType 
    { 
        Add,
        Subtract, 
        Intersect
    };

    constexpr int       DEFAULT_SEGMENTS    =   0;
    constexpr double    DEFAULT_ANGLE       =   10.0;
    constexpr double    DEFAULT_LENGTH      =   1.0;
    /**
     * @brief These static properties control how circular shapes are quantized by
     * default on construction.
     *
     * If circularSegments is specified, it takes
     * precedence. If it is zero, then instead the minimum is used of the segments
     * calculated based on edge length and angle, rounded up to the nearest
     * multiple of four. To get numbers not divisible by four, circularSegments
     * must be specified.
     */
    class   Quality 
    {
    private:
        inline static int     _circularSegments   =   DEFAULT_SEGMENTS;
        inline static double  _circularAngle      =   DEFAULT_ANGLE;
        inline static double  _circularEdgeLength =   DEFAULT_LENGTH;

     public:
        /**
         * Sets an angle constraint the default number of circular segments for the
         * CrossSection::Circle(), Manifold::Cylinder(), Manifold::Sphere(), and
         * Manifold::Revolve() constructors. The number of segments will be rounded up
         * to the nearest factor of four.
         *
         * @param angle The minimum angle in degrees between consecutive segments. The
         * angle will increase if the the segments hit the minimum edge length.
         * Default is 10 degrees.
         */
        static void setMinCircularAngle(double angle) 
        {
          if (angle <= 0) return;
          _circularAngle = angle;
        }

        /**
         * Sets a length constraint the default number of circular segments for the
         * CrossSection::Circle(), Manifold::Cylinder(), Manifold::Sphere(), and
         * Manifold::Revolve() constructors. The number of segments will be rounded up
         * to the nearest factor of four.
         *
         * @param length The minimum length of segments. The length will
         * increase if the the segments hit the minimum angle. Default is 1.0.
         */
        static void setMinCircularEdgeLength(double length) 
        {
            if (length <= 0) 
                return;
            _circularEdgeLength = length;
        }

        /**
        * Sets the default number of circular segments for the
        * CrossSection::Circle(), Manifold::Cylinder(), Manifold::Sphere(), and
        * Manifold::Revolve() constructors. Overrides the edge length and angle
        * constraints and sets the number of segments to exactly this value.
        *
        * @param number Number of circular segments. Default is 0, meaning no
        * constraint is applied.
        */
        static void setCircularSegments(int number) 
        {
            if (number < 3 && number != 0) 
                return;
            _circularSegments = number;
        }
        /**
        * Determine the result of the setMinCircularAngle(),
        * setMinCircularEdgeLength(), and setCircularSegments() defaults.
        *
        * @param radius For a given radius of circle, determine how many default
        * segments there will be.
        */
        static int getCircularSegments(double radius) 
        {
            if (_circularSegments > 0) 
                return _circularSegments;
            int nSegA   =   int(360.0 / _circularAngle);
            int nSegL   =   int(2.0 * radius * kPi / _circularEdgeLength);
            int nSeg    =   std::min(nSegA, nSegL) + 3;
                nSeg    -=  nSeg % 4;
            return std::max(nSeg, 3);
        }

        /**
        * Resets the circular construction parameters to their defaults if
        * setMinCircularAngle, setMinCircularEdgeLength, or setCircularSegments have
        * been called.
        */
        static void resetToDefaults() 
        {
            _circularSegments   =   DEFAULT_SEGMENTS;
            _circularAngle      =   DEFAULT_ANGLE;
            _circularEdgeLength =   DEFAULT_LENGTH;
        }
    };

    /**
     * @brief Global parameters that control debugging output. Only has an
     * effect when compiled with the MANIFOLD_DEBUG flag.
     */
    struct  ExecutionParams 
    {
        /// Perform extra sanity checks and assertions on the intermediate data
        /// structures.
        bool intermediateChecks =   false;
        /// Verbose output primarily of the Boolean, including timing info and vector
        /// sizes.
        bool verbose            =   false;
        /// If processOverlaps is false, a geometric check will be performed to assert
        /// all triangles are CCW.
        bool processOverlaps    =   true;
        /// Suppresses printed errors regarding CW triangles. Has no effect if
        /// processOverlaps is true.
        bool suppressErrors     =   false;
        /// Perform optional but recommended triangle cleanups in SimplifyTopology()
        bool cleanupTriangles   =   true;
    };


    // From NVIDIA-Omniverse PhysX - BSD 3-Clause "New" or "Revised" License
    // https://github.com/NVIDIA-Omniverse/PhysX/blob/main/LICENSE.md
    // https://github.com/NVIDIA-Omniverse/PhysX/blob/main/physx/source/geomutils/src/sweep/GuSweepCapsuleCapsule.cpp
    // With minor modifications

    /**
     *          ߶ ֮  ľ   .
     *
     * @param[out] x Closest point on line segment pa.
     * @param[out] y Closest point on line segment qb.
     * @param[in]  p  One endpoint of the first line segment.
     * @param[in]  a  Other endpoint of the first line segment.
     * @param[in]  p  One endpoint of the second line segment.
     * @param[in]  b  Other endpoint of the second line segment.
     */
    inline void edgeEdgeDist(vec3& x, 
                             vec3& y,           // closest points
                             const vec3& p,
                             const vec3& a,     // seg 1 origin, vector
                             const vec3& q,
                             const vec3& b)  // seg 2 origin, vector
    {
      const vec3 T = q - p;
      const auto ADotA = glm::dot(a, a);
      const auto BDotB = glm::dot(b, b);
      const auto ADotB = glm::dot(a, b);
      const auto ADotT = glm::dot(a, T);
      const auto BDotT = glm::dot(b, T);

      // t parameterizes ray (p, a)
      // u parameterizes ray (q, b)

      // Compute t for the closest point on ray (p, a) to ray (q, b)
      const auto Denom = ADotA * BDotB - ADotB * ADotB;
      // We will clamp result so t is on the segment (p, a)
      double t = Denom != 0.0
              ? glm::clamp((ADotT * BDotB - BDotT * ADotB) / Denom, 0.0, 1.0)
              : 0.0;

      // find u for point on ray (q, b) closest to point at t
      double u;
      if (BDotB != 0.0) 
      {
        u = (t * ADotB - BDotT) / BDotB;

        // if u is on segment (q, b), t and u correspond to closest points,
        // otherwise, clamp u, recompute and clamp t
        if (u < 0.0) 
        {
          u = 0.0;
          t = ADotA != 0.0 ? glm::clamp(ADotT / ADotA, 0.0, 1.0) : 0.0;
        } 
        else if (u > 1.0) 
        {
          u = 1.0;
          t = ADotA != 0.0 ? glm::clamp((ADotB + ADotT) / ADotA, 0.0, 1.0) : 0.0;
        }
      }
      else 
      {
        u = 0.0;
        t = ADotA != 0.0 ? glm::clamp(ADotT / ADotA, 0.0, 1.0) : 0.0;
      }
      x = p + a * t;
      y = q + b * u;
    }

    // From NVIDIA-Omniverse PhysX - BSD 3-Clause "New" or "Revised" License
    // https://github.com/NVIDIA-Omniverse/PhysX/blob/main/LICENSE.md
    // https://github.com/NVIDIA-Omniverse/PhysX/blob/main/physx/source/geomutils/src/distance/GuDistanceTriangleTriangle.cpp
    // With minor modifications

    /**
     *                       ƽ  
     * Returns the minimum squared distance between two triangles.
     *
     * @param  p  First  triangle.
     * @param  q  Second triangle.
     */
    inline auto distanceTriangleTriangleSquared(const std::array<vec3, 3>& p,const std::array<vec3, 3>& q) 
    {
      std::array<vec3, 3> Sv;
      Sv[0] = p[1] - p[0];
      Sv[1] = p[2] - p[1];
      Sv[2] = p[0] - p[2];

      std::array<vec3, 3> Tv;
      Tv[0] = q[1] - q[0];
      Tv[1] = q[2] - q[1];
      Tv[2] = q[0] - q[2];

      bool shown_disjoint = false;

      auto mindd = std::numeric_limits<double>::max();

      for (uint32_t i = 0; i < 3; i++) 
      {
        for (uint32_t j = 0; j < 3; j++) 
        {
          vec3 cp;
          vec3 cq;
          edgeEdgeDist(cp, cq, p[i], Sv[i], q[j], Tv[j]);
          const vec3 V = cq - cp;
          const auto dd = glm::dot(V, V);

          if (dd <= mindd) 
          {
            mindd = dd;
            uint32_t id = i + 2;
            if (id >= 3) id -= 3;
            vec3 Z = p[id] - cp;
            auto a = glm::dot(Z, V);
            id = j + 2;
            if (id >= 3) 
                id -= 3;
            Z = q[id] - cq;
            auto b = glm::dot(Z, V);

            if ((a <= 0.0) && (b >= 0.0)) 
            {
              return glm::dot(V, V);
            }
            if (a <= 0.0)
              a = 0.0;
            else if (b > 0.0)
              b = 0.0;
            if ((mindd - a + b) > 0.0) 
                shown_disjoint = true;
          }
        }
      }

      vec3  Sn  = glm::cross(Sv[0], Sv[1]);
      auto  Snl = glm::dot(Sn, Sn);

      if (Snl > 1e-15) 
      {
        const vec3 Tp(glm::dot(p[0] - q[0], Sn)
                    , glm::dot(p[0] - q[1], Sn)
                    , glm::dot(p[0] - q[2], Sn));

        int index = -1;
        if ((Tp[0] > 0.0) && (Tp[1] > 0.0) && (Tp[2] > 0.0)) 
        {
          index = Tp[0] < Tp[1] ? 0 : 1;
          if (Tp[2] < Tp[index]) 
            index = 2;
        } 
        else if ((Tp[0] < 0.0) && (Tp[1] < 0.0) && (Tp[2] < 0.0)) 
        {
          index = Tp[0] > Tp[1] ? 0 : 1;
          if (Tp[2] > Tp[index]) 
            index = 2;
        }

        if (index >= 0) 
        {
          shown_disjoint = true;

          const vec3& qIndex = q[index];

          vec3 V = qIndex - p[0];
          vec3 Z = glm::cross(Sn, Sv[0]);
          if (glm::dot(V, Z) > 0.0) 
          {
            V = qIndex - p[1];
            Z = glm::cross(Sn, Sv[1]);
            if (glm::dot(V, Z) > 0.0) 
            {
              V = qIndex - p[2];
              Z = glm::cross(Sn, Sv[2]);
              if (glm::dot(V, Z) > 0.0) 
              {
                vec3 cp = qIndex + Sn * Tp[index] / Snl;
                vec3 cq = qIndex;
                return glm::dot(cp - cq, cp - cq);
              }
            }
          }
        }
      }

      vec3 Tn = glm::cross(Tv[0], Tv[1]);
      auto Tnl = glm::dot(Tn, Tn);

      if (Tnl > 1e-15) 
      {
        const vec3 Sp(glm::dot(q[0] - p[0], Tn), glm::dot(q[0] - p[1], Tn),glm::dot(q[0] - p[2], Tn));

        int index = -1;
        if ((Sp[0] > 0.0) && (Sp[1] > 0.0) && (Sp[2] > 0.0)) 
        {
          index = Sp[0] < Sp[1] ? 0 : 1;
          if (Sp[2] < Sp[index]) index = 2;
        }
        else if ((Sp[0] < 0.0) && (Sp[1] < 0.0) && (Sp[2] < 0.0)) 
        {
          index = Sp[0] > Sp[1] ? 0 : 1;
          if (Sp[2] > Sp[index]) index = 2;
        }

        if (index >= 0) 
        {
          shown_disjoint = true;

          const vec3& pIndex = p[index];

          vec3 V = pIndex - q[0];
          vec3 Z = glm::cross(Tn, Tv[0]);
          if (glm::dot(V, Z) > 0.0) 
          {
            V = pIndex - q[1];
            Z = glm::cross(Tn, Tv[1]);
            if (glm::dot(V, Z) > 0.0) 
            {
              V = pIndex - q[2];
              Z = glm::cross(Tn, Tv[2]);
              if (glm::dot(V, Z) > 0.0) 
              {
                vec3 cp = pIndex;
                vec3 cq = pIndex + Tn * Sp[index] / Tnl;
                return glm::dot(cp - cq, cp - cq);
              }
            }
          }
        }
      }

      return shown_disjoint ? mindd : 0.0;
    };



}
