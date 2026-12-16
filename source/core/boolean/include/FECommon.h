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

namespace   FE
{
    /// <summary>
    /// glm 矩阵按 "列 x 行" 命名,这里保持原 manifold 的 "行 x 列" 别名语义
    /// </summary>
    using vec2   = glm::dvec2;
    using vec3   = glm::dvec3;
    using vec4   = glm::dvec4;
    using bvec4  = glm::bvec4;
    using mat2   = glm::dmat2;
    using mat3x2 = glm::dmat2x3;
    using mat4x2 = glm::dmat2x4;
    using mat2x3 = glm::dmat3x2;
    using mat3d   = glm::dmat3;
    using mat4x3 = glm::dmat3x4;
    using mat3x4 = glm::dmat4x3;
    using mat4d   = glm::dmat4;
    using ivec2  = glm::ivec2;
    using ivec3  = glm::ivec3;
    using ivec4  = glm::ivec4;
    using quat   = glm::dquat;

    /// <summary>
    /// 标量是否为有限值(glm 未提供 isfinite)
    /// </summary>
    inline bool isfinite(double x)
    {
        return std::isfinite(x);
    }

    /// <summary>
    /// 向量逐分量是否为有限值,返回布尔向量,可配合 glm::all 使用
    /// </summary>
    template<glm::length_t N, typename T, glm::precision P>
    inline glm::vec<N, bool, P> isfinite(const glm::vec<N, T, P>& v)
    {
        glm::vec<N, bool, P> result;
        for (glm::length_t i = 0; i < N; ++i)
            result[i] = std::isfinite(v[i]);
        return result;
    }

    /// <summary>
    /// 矩阵所有分量是否为有限值
    /// </summary>
    template<glm::length_t C, glm::length_t R, typename T, glm::precision P>
    inline bool isfinite(const glm::mat<C, R, T, P>& m)
    {
        for (glm::length_t c = 0; c < C; ++c)
        {
            for (glm::length_t r = 0; r < R; ++r)
            {
                if (!std::isfinite(m[c][r]))
                    return false;
            }
        }
        return true;
    }

    // 用于计算 Givens 四元数的常量
    inline constexpr double _gamma = 5.82842712474619;   // sqrt(8)+3;
    inline constexpr double _cStar = 0.9238795325112867; // cos(pi/8)
    inline constexpr double _sStar = 0.3826834323650898; // sin(pi/8)
    // 阈值
    inline constexpr double _SVD_EPSILON = 1e-6;
    // Jacobi 特征分析的迭代次数,影响精度
    inline constexpr int JACOBI_STEPS = 12;

    constexpr double kPi     = 3.14159265358979323846264338327950288;
    constexpr double kTwoPi  = 6.28318530717958647692528676655900576;
    constexpr double kHalfPi = 1.57079632679489661923132169163975144;

    constexpr int      kCrossing = -2;
    constexpr int      kNone     = -1;
    inline const ivec4 kVoxelOffset(1, 1, 1, 0);
    // 顶点可移动的最大间距比例。
    constexpr double kS = 0.25;
    // 对应的近似距离比例上界。
    constexpr double kD = 1 / kS - 1;
    // 允许塌缩时,对立顶点(共 7 个)的最大数量。
    constexpr int kMaxOpposed = 3;

    // 可调参数
    constexpr int kInitialLength       = 128;
    constexpr int kLengthMultiple      = 4;
    constexpr int kSequentialThreshold = 512;
    // 基本常量
    constexpr int kRoot = 1;
    //constexpr   int     kParallelThreshold      =   128;

    constexpr double kPrecision         = 1e-12;
    constexpr int    kParallelThreshold = 4096;

    /// <summary>
    /// C++23 operator""uz 的替代实现 (P0330R8)[https://wg21.link/P0330R8].
    /// </summary>
    /// <param name="n"></param>
    /// <returns></returns>
    [[nodiscard]] constexpr std::size_t operator""_uz(unsigned long long n) noexcept
    {
        return n;
    }

    inline int next3(int i)
    {
        const ivec3 data(1, 2, 0);
        return data[i];
    }

    inline int prev3(int i)
    {
        const ivec3 data(2, 0, 1);
        return data[i];
    }

    /// <summary>
    /// 将角度转换为弧度。
    /// </summary>
    /// <param name="a">以角度表示的角度值。</param>
    constexpr double radians(double a)
    {
        return a * kPi / 180;
    }

    /// <summary>
    /// 将弧度转换为角度。
    /// </summary>
    /// <param name="a">以弧度表示的角度值。</param>
    constexpr double degrees(double a)
    {
        return a * 180 / kPi;
    }

    /// <summary>
    /// 当 edge0 < x < edge1 时,在 0 与 1 之间执行平滑的 Hermite 插值。
    /// </summary>
    /// <param name="edge0">指定 Hermite 函数下边缘的值。</param>
    /// <param name="edge1">指定 Hermite 函数上边缘的值。</param>
    /// <param name="a">指定用于插值的源值。</param>
    inline double smoothstep(double edge0, double edge1, double a)
    {
        const double x = glm::clamp((a - edge0) / (edge1 - edge0), 0.0, 1.0);
        return x * x * (3 - 2 * x);
    }

    /// <summary>
    /// 正弦函数,90 度的整数倍时结果精确。
    /// </summary>
    /// <param name="x">以角度表示的角度值。</param>
    inline double sind(double x)
    {
        if (!isfinite(x))
            return sin(x);
        if (x < 0.0)
            return -sind(-x);
        int quo;
        x = remquo(fabs(x), 90.0, &quo);
        switch (quo % 4)
        {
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

    /// <summary>
    /// 余弦函数,90 度的整数倍时结果精确。
    /// </summary>
    /// <param name="x">以角度表示的角度值。</param>
    inline double cosd(double x)
    {
        return sind(x + 90.0);
    }

    // ===== 分组结束 =====

    // ===== 分组:Structs(所属组:Core) =====
    // 用于与本库对接的杂项数据结构。

    /// <summary>
    /// 单个多边形轮廓,按逆时针绕向。首尾点隐式相连。应确保所有输入均为
    /// [&epsilon;-valid](https://github.com/elalish/manifold/wiki/Manifold-Library#definition-of-%CE%B5-valid).
    /// </summary>
    using SimplePolygon = std::vector<vec2>;

    /// <summary>
    /// 带孔洞的多边形集合。轮廓顺序任意。可包含任意深度的
    /// 嵌套孔洞和任意数量的独立多边形。应确保所有输入均为
    /// [&epsilon;-valid](https://github.com/elalish/manifold/wiki/Manifold-Library#definition-of-%CE%B5-valid).
    /// </summary>
    using Polygons = std::vector<SimplePolygon>;

    /// <summary>
    /// 为 FEManifold.Smooth() 构造函数定义要锐化哪些边以及锐化
    /// 程度。
    /// </summary>
    struct Smoothness
    {
        /// <summary>
        /// 半边索引 = 3 * tri + i,对应 Mesh.triVerts[tri][i]。
        /// </summary>
        size_t halfedge;
        /// <summary>
        /// 0 到 1 之间的值,0 表示锐利,1 为默认值,曲率在这些值之间插值。
        /// 成对的两条半边可以取不同的值,同时保持 C-1 连续性(0 除外)。
        /// </summary>
        double smoothness;
    };

    /// <summary>
    /// 轴对齐的 3D 包围盒,主要用于包围计算。
    /// </summary>
    struct Box
    {
        vec3 min = vec3(std::numeric_limits<double>::infinity());
        vec3 max = vec3(-std::numeric_limits<double>::infinity());

        /// <summary>
        /// 默认构造函数创建一个包含整个空间的无限包围盒。
        /// </summary>
        Box()
        {
        }

        /// <summary>
        /// 创建一个包含给定两点的包围盒。
        /// </summary>
        Box(const vec3 p1, const vec3 p2)
        {
            min = glm::min(p1, p2);
            max = glm::max(p1, p2);
        }

        /// <summary>
        /// 返回包围盒的尺寸。
        /// </summary>
        vec3 Size() const
        {
            return max - min;
        }

        /// <summary>
        /// 返回包围盒的中心点。
        /// </summary>
        vec3 Center() const
        {
            return 0.5 * (max + min);
        }

        /// <summary>
        /// 返回所包含点的坐标绝对值的最大值。
        /// </summary>
        double Scale() const
        {
            vec3 absMax = glm::max(glm::abs(min), glm::abs(max));
            return glm::max(absMax.x, glm::max(absMax.y, absMax.z));
        }

        /// <summary>
        /// 该包围盒是否包含(含相等)给定点?
        /// </summary>
        bool Contains(const vec3& p) const
        {
            return glm::all(glm::greaterThanEqual(p, min)) && glm::all(glm::greaterThanEqual(max, p));
        }

        /// <summary>
        /// 该包围盒是否包含(含相等)给定包围盒?
        /// </summary>
        bool Contains(const Box& box) const
        {
            return glm::all(glm::greaterThanEqual(box.min, min)) &&
                   glm::all(glm::greaterThanEqual(max, box.max));
        }

        /// <summary>
        /// 扩展该包围盒以包含给定点。
        /// </summary>
        void Union(const vec3 p)
        {
            min = glm::min(min, p);
            max = glm::max(max, p);
        }

        /// <summary>
        /// 扩展该包围盒以包含给定包围盒。
        /// </summary>
        Box Union(const Box& box) const
        {
            Box out;
            out.min = glm::min(min, box.min);
            out.max = glm::max(max, box.max);
            return out;
        }

        /// <summary>
        /// 用给定的轴对齐仿射变换变换给定包围盒。
        /// </summary>
        /// <remarks>
        /// 请确保传入的变换是轴对齐的(旋转均为 90 度的整数倍),否则得到的
        /// 包围盒将无法正确包围。
        /// </remarks>
        Box Transform(const mat3x4& transform) const
        {
            Box  out;
            vec3 minT = transform * vec4(min, 1.0);
            vec3 maxT = transform * vec4(max, 1.0);
            out.min   = glm::min(minT, maxT);
            out.max   = glm::max(minT, maxT);
            return out;
        }

        /// <summary>
        /// 按给定向量平移该包围盒。
        /// </summary>
        Box operator+(vec3 shift) const
        {
            Box out;
            out.min = min + shift;
            out.max = max + shift;
            return out;
        }

        /// <summary>
        /// 按给定向量原地平移该包围盒。
        /// </summary>
        Box& operator+=(vec3 shift)
        {
            min += shift;
            max += shift;
            return *this;
        }

        /// <summary>
        /// 按给定向量缩放该包围盒。
        /// </summary>
        Box operator*(vec3 scale) const
        {
            Box out;
            out.min = min * scale;
            out.max = max * scale;
            return out;
        }

        /// <summary>
        /// 按给定向量原地缩放该包围盒。
        /// </summary>
        Box& operator*=(vec3 scale)
        {
            min *= scale;
            max *= scale;
            return *this;
        }

        /// <summary>
        /// 该包围盒是否与给定包围盒重叠(含相等)?
        /// </summary>
        bool DoesOverlap(const Box& box) const
        {
            return min.x <= box.max.x && min.y <= box.max.y && min.z <= box.max.z &&
                   max.x >= box.min.x && max.y >= box.min.y && max.z >= box.min.z;
        }

        /// <summary>
        /// 给定点投影后是否落在该包围盒的 XY 范围内
        /// (含相等)?
        /// </summary>
        bool DoesOverlap(vec3 p) const
        { // 在 z 方向投影
            return p.x <= max.x && p.x >= min.x && p.y <= max.y && p.y >= min.y;
        }

        /// <summary>
        /// 该包围盒的边界是否有限?
        /// </summary>
        bool IsFinite() const
        {
            return glm::all(isfinite(min)) && glm::all(isfinite(max));
        }
    };

    /// <summary>
    /// 轴对齐的 2D 矩形,主要用于包围计算。
    /// </summary>
    struct Rect
    {
        vec2 min = vec2(std::numeric_limits<double>::infinity());
        vec2 max = vec2(-std::numeric_limits<double>::infinity());

        /// <summary>
        /// 默认构造函数创建一个空矩形。
        /// </summary>
        Rect()
        {
        }

        /// <summary>
        /// 创建一个包含给定两点的矩形。
        /// </summary>
        Rect(const vec2 a, const vec2 b)
        {
            min = glm::min(a, b);
            max = glm::max(a, b);
        }

        /// <summary>
        /// 返回矩形的尺寸。
        /// </summary>
        vec2 Size() const
        {
            return max - min;
        }

        /// <summary>
        /// 返回矩形的面积。
        /// </summary>
        double Area() const
        {
            auto sz = Size();
            return sz.x * sz.y;
        }

        /// <summary>
        /// 返回所包含点的坐标绝对值的最大值。
        /// </summary>
        double Scale() const
        {
            vec2 absMax = glm::max(glm::abs(min), glm::abs(max));
            return glm::max(absMax.x, absMax.y);
        }

        /// <summary>
        /// 返回矩形的中心点。
        /// </summary>
        vec2 Center() const
        {
            return 0.5 * (max + min);
        }

        /// <summary>
        /// 该矩形是否包含(含边界)给定点?
        /// </summary>
        bool Contains(const vec2& p) const
        {
            return glm::all(glm::greaterThanEqual(p, min)) && glm::all(glm::greaterThanEqual(max, p));
        }

        /// <summary>
        /// 该矩形是否包含(含相等)给定矩形?
        /// </summary>
        bool Contains(const Rect& rect) const
        {
            return glm::all(glm::greaterThanEqual(rect.min, min)) && glm::all(glm::greaterThanEqual(max, rect.max));
        }

        /// <summary>
        /// 该矩形是否与给定矩形重叠(含相等)?
        /// </summary>
        bool DoesOverlap(const Rect& rect) const
        {
            return min.x <= rect.max.x && min.y <= rect.max.y && max.x >= rect.min.x && max.y >= rect.min.y;
        }

        /// <summary>
        /// 该矩形是否为空(不包含任何空间)?
        /// </summary>
        bool IsEmpty() const
        {
            return max.y <= min.y || max.x <= min.x;
        };

        /// <summary>
        /// 该矩形的边界是否有限?
        /// </summary>
        bool IsFinite() const
        {
            return glm::all(isfinite(min)) && glm::all(isfinite(max));
        }

        /// <summary>
        /// 扩展该矩形(原地)以包含给定点。
        /// </summary>
        void Union(const vec2 p)
        {
            min = glm::min(min, p);
            max = glm::max(max, p);
        }

        /// <summary>
        /// 扩展该矩形以包含给定矩形。
        /// </summary>
        Rect Union(const Rect& rect) const
        {
            Rect out;
            out.min = glm::min(min, rect.min);
            out.max = glm::max(max, rect.max);
            return out;
        }

        /// <summary>
        /// 按给定向量平移该矩形。
        /// </summary>
        Rect operator+(const vec2 shift) const
        {
            Rect out;
            out.min = min + shift;
            out.max = max + shift;
            return out;
        }

        /// <summary>
        /// 按给定向量原地平移该矩形。
        /// </summary>
        Rect& operator+=(const vec2 shift)
        {
            min += shift;
            max += shift;
            return *this;
        }

        /// <summary>
        /// 按给定向量缩放该矩形。
        /// </summary>
        Rect operator*(const vec2 scale) const
        {
            Rect out;
            out.min = min * scale;
            out.max = max * scale;
            return out;
        }

        /// <summary>
        /// 按给定向量原地缩放该矩形。
        /// </summary>
        Rect& operator*=(const vec2 scale)
        {
            min *= scale;
            max *= scale;
            return *this;
        }

        /// <summary>
        /// 用给定的轴对齐仿射变换变换矩形。
        /// </summary>
        /// <remarks>
        /// 请确保传入的变换是轴对齐的(旋转均为 90 度的整数倍),否则得到的
        /// 矩形将无法正确包围。
        /// </remarks>
        Rect Transform(const mat2x3& m) const
        {
            Rect rect;
            rect.min = m * vec3(min, 1);
            rect.max = m * vec3(max, 1);
            return rect;
        }
    };

    /// <summary>
    /// 布尔运算类型:Add(并集)、Subtract(差集)和 Intersect(交集)。
    /// </summary>
    enum class OpType
    {
        Add,
        Subtract,
        Intersect
    };

    constexpr int    DEFAULT_SEGMENTS = 0;
    constexpr double DEFAULT_ANGLE    = 10.0;
    constexpr double DEFAULT_LENGTH   = 1.0;
    /// <summary>
    /// 这些静态属性控制构造时默认如何对圆形进行量化。
    /// </summary>
    /// <remarks>
    /// 若指定了 circularSegments,则以它为准。若其为 0,则取按边长和角度计算出的
    /// 分段数中的较小值,并向上取整到 4 的整数倍。要得到不能被 4 整除的数值,
    /// 必须指定 circularSegments。
    /// </remarks>
    class Quality
    {
    private:
        inline static int    _circularSegments   = DEFAULT_SEGMENTS;
        inline static double _circularAngle      = DEFAULT_ANGLE;
        inline static double _circularEdgeLength = DEFAULT_LENGTH;

    public:
        /// <summary>
        /// 为 FECrossSection::Circle()、FEManifold::Cylinder()、FEManifold::Sphere() 和
        /// FEManifold::Revolve() 构造函数默认的圆弧分段数设置角度约束。分段数会向上取整
        /// 到 4 的整数倍。
        /// </summary>
        /// <param name="angle">相邻分段之间的最小角度(度)。若分段触及最小边长,该角度会增大。默认为 10 度。</param>
        static void setMinCircularAngle(double angle)
        {
            if (angle <= 0)
                return;
            _circularAngle = angle;
        }

        /// <summary>
        /// 为 FECrossSection::Circle()、FEManifold::Cylinder()、FEManifold::Sphere() 和
        /// FEManifold::Revolve() 构造函数默认的圆弧分段数设置长度约束。分段数会向上取整
        /// 到 4 的整数倍。
        /// </summary>
        /// <param name="length">分段的最小长度。若分段触及最小角度,该长度会增大。默认为 1.0。</param>
        static void setMinCircularEdgeLength(double length)
        {
            if (length <= 0)
                return;
            _circularEdgeLength = length;
        }

        /// <summary>
        /// 设置 FECrossSection::Circle()、FEManifold::Cylinder()、FEManifold::Sphere() 和
        /// FEManifold::Revolve() 构造函数默认的圆弧分段数。会覆盖边长和角度
        /// 约束,将分段数精确设为该值。
        /// </summary>
        /// <param name="number">圆弧分段数。默认为 0,表示不施加约束。</param>
        static void setCircularSegments(int number)
        {
            if (number < 3 && number != 0)
                return;
            _circularSegments = number;
        }
        /// <summary>
        /// 确定 setMinCircularAngle()、setMinCircularEdgeLength() 和
        /// setCircularSegments() 默认值的结果。
        /// </summary>
        /// <param name="radius">对于给定的圆半径,确定将有多少个默认分段。</param>
        static int getCircularSegments(double radius)
        {
            if (_circularSegments > 0)
                return _circularSegments;
            int nSegA = int(360.0 / _circularAngle);
            int nSegL = int(2.0 * radius * kPi / _circularEdgeLength);
            int nSeg  = std::min(nSegA, nSegL) + 3;
            nSeg -= nSeg % 4;
            return std::max(nSeg, 3);
        }

        /// <summary>
        /// 若已调用 setMinCircularAngle、setMinCircularEdgeLength 或
        /// setCircularSegments,则将圆形构造参数重置为默认值。
        /// </summary>
        static void resetToDefaults()
        {
            _circularSegments   = DEFAULT_SEGMENTS;
            _circularAngle      = DEFAULT_ANGLE;
            _circularEdgeLength = DEFAULT_LENGTH;
        }
    };

    /// <summary>
    /// 控制调试输出的全局参数。仅在以 MANIFOLD_DEBUG 标志编译时
    /// 生效。
    /// </summary>
    struct ExecutionParams
    {
        /// <summary>
        /// 对中间数据结构执行额外的健全性检查和断言。
        /// </summary>
        bool intermediateChecks = false;
        /// <summary>
        /// 主要输出布尔运算的详细日志,包括计时信息和向量
        /// 大小。
        /// </summary>
        bool verbose = false;
        /// <summary>
        /// 若 processOverlaps 为 false,将执行几何检查以断言
        /// 所有三角形均为逆时针。
        /// </summary>
        bool processOverlaps = true;
        /// <summary>
        /// 抑制有关顺时针三角形的错误打印。若
        /// processOverlaps 为 true 则无效。
        /// </summary>
        bool suppressErrors = false;
        /// <summary>
        /// 在 SimplifyTopology() 中执行可选但推荐的三角形清理
        /// </summary>
        bool cleanupTriangles = true;
    };

    // From NVIDIA-Omniverse PhysX - BSD 3-Clause "New" or "Revised" License
    // https://github.com/NVIDIA-Omniverse/PhysX/blob/main/LICENSE.md
    // https://github.com/NVIDIA-Omniverse/PhysX/blob/main/physx/source/geomutils/src/sweep/GuSweepCapsuleCapsule.cpp
    // 略有修改

    /// <summary>
    /// 求两条线段之间的最近点。
    /// </summary>
    /// <param name="x">[出] 线段 pa 上的最近点。</param>
    /// <param name="y">[出] 线段 qb 上的最近点。</param>
    /// <param name="p">[入] 第一条线段的一个端点。</param>
    /// <param name="a">[入] 第一条线段的另一个端点。</param>
    /// <param name="q">[入] 第二条线段的一个端点。</param>
    /// <param name="b">[入] 第二条线段的另一个端点。</param>
    inline void edgeEdgeDist(vec3&       x,
                             vec3&       y, // 最近点
                             const vec3& p,
                             const vec3& a, // 线段 1 的原点、向量
                             const vec3& q,
                             const vec3& b) // 线段 2 的原点、向量
    {
        const vec3 T     = q - p;
        const auto ADotA = glm::dot(a, a);
        const auto BDotB = glm::dot(b, b);
        const auto ADotB = glm::dot(a, b);
        const auto ADotT = glm::dot(a, T);
        const auto BDotT = glm::dot(b, T);

        // t 参数化射线 (p, a)
        // u 参数化射线 (q, b)

        // 计算射线 (p, a) 上距射线 (q, b) 最近的点所对应的 t
        const auto Denom = ADotA * BDotB - ADotB * ADotB;
        // 对结果进行钳制,使 t 落在线段 (p, a) 上
        double t = Denom != 0.0
                       ? glm::clamp((ADotT * BDotB - BDotT * ADotB) / Denom, 0.0, 1.0)
                       : 0.0;

        // 求射线 (q, b) 上距 t 处点最近的点所对应的 u
        double u;
        if (BDotB != 0.0)
        {
            u = (t * ADotB - BDotT) / BDotB;

            // 若 u 落在线段 (q, b) 上,t 和 u 即对应最近点,
            // 否则钳制 u,重新计算并钳制 t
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
    // 略有修改

    /// <summary>
    /// 返回两个三角形之间的最小平方距离。
    /// </summary>
    /// <param name="p">第一个三角形。</param>
    /// <param name="q">第二个三角形。</param>
    inline auto distanceTriangleTriangleSquared(const std::array<vec3, 3>& p, const std::array<vec3, 3>& q)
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
                const vec3 V  = cq - cp;
                const auto dd = glm::dot(V, V);

                if (dd <= mindd)
                {
                    mindd       = dd;
                    uint32_t id = i + 2;
                    if (id >= 3)
                        id -= 3;
                    vec3 Z = p[id] - cp;
                    auto a = glm::dot(Z, V);
                    id     = j + 2;
                    if (id >= 3)
                        id -= 3;
                    Z      = q[id] - cq;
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

        vec3 Sn  = glm::cross(Sv[0], Sv[1]);
        auto Snl = glm::dot(Sn, Sn);

        if (Snl > 1e-15)
        {
            const vec3 Tp(glm::dot(p[0] - q[0], Sn), glm::dot(p[0] - q[1], Sn), glm::dot(p[0] - q[2], Sn));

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

        vec3 Tn  = glm::cross(Tv[0], Tv[1]);
        auto Tnl = glm::dot(Tn, Tn);

        if (Tnl > 1e-15)
        {
            const vec3 Sp(glm::dot(q[0] - p[0], Tn), glm::dot(q[0] - p[1], Tn), glm::dot(q[0] - p[2], Tn));

            int index = -1;
            if ((Sp[0] > 0.0) && (Sp[1] > 0.0) && (Sp[2] > 0.0))
            {
                index = Sp[0] < Sp[1] ? 0 : 1;
                if (Sp[2] < Sp[index])
                    index = 2;
            }
            else if ((Sp[0] < 0.0) && (Sp[1] < 0.0) && (Sp[2] < 0.0))
            {
                index = Sp[0] > Sp[1] ? 0 : 1;
                if (Sp[2] > Sp[index])
                    index = 2;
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
