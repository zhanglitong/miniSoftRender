#include    "./FEBoolean3.h"
#include    "./FEParallel.h"
#include    "../include/FEPolyVert.h"
#include    "../include/FEManifold.h"
#include    "./FECsgNode.h"
#include    "./FEImpl.h"
#include    "./FEParallel.h"
#include    "./FECollider.h"
#include    "./FEHashTable.h"

#include    <atomic>
#include    <set>
#include    <functional>
#include    <map>
#include    <set>
#include    <unordered_set>
#include    <limits>

using namespace FE;

namespace   FE
{

    /// <summary>
    /// 在 pL 与 pR 构成的线段上，按 x 坐标线性插值出交点处的 y、z 分量。
    /// </summary>
    /// <param name="pL">线段的左端点。</param>
    /// <param name="pR">线段的右端点。</param>
    /// <param name="x">目标 x 坐标，须位于两端点的 x 之间。</param>
    /// <returns>交点处的 (y, z) 分量。</returns>
    /// <remarks>
    /// Interpolate 与 Intersect 是整个布尔运算中仅有的浮点运算位置，二者经过精心
    /// 设计以减少舍入误差，并在边界情形下保证结果一致。
    /// </remarks>
    vec2 Interpolate(vec3 pL, vec3 pR, double x)
    {
        const double dxL = x - pL.x;
        const double dxR = x - pR.x;
        DEBUG_ASSERT(dxL * dxR <= 0, logicErr, "Boolean manifold error: not in domain");
        const bool   useL   = fabs(dxL) < fabs(dxR);
        const vec3   dLR    = pR - pL;
        const double lambda = (useL ? dxL : dxR) / dLR.x;
        if (!std::isfinite(lambda) || !std::isfinite(dLR.y) || !std::isfinite(dLR.z))
            return vec2(pL.y, pL.z);
        vec2 yz;
        yz[0] = fma(lambda, dLR.y, useL ? pL.y : pR.y);
        yz[1] = fma(lambda, dLR.z, useL ? pL.z : pR.z);
        return yz;
    }

    /// <summary>
    /// 求两条线段在 XY 投影平面上的交点，并插值出两条线段在交点处的 z 值。
    /// </summary>
    /// <param name="pL">第一条线段的左端点。</param>
    /// <param name="pR">第一条线段的右端点。</param>
    /// <param name="qL">第二条线段的左端点。</param>
    /// <param name="qR">第二条线段的右端点。</param>
    /// <returns>交点的 x、y 坐标以及两条线段在该处的 z 值，形式为 (x, y, zP, zQ)。</returns>
    vec4 Intersect(const vec3& pL, const vec3& pR, const vec3& qL, const vec3& qR)
    {
        const double dyL = qL.y - pL.y;
        const double dyR = qR.y - pR.y;
        DEBUG_ASSERT(dyL * dyR <= 0, logicErr, "Boolean manifold error: no intersection");
        const bool   useL   = fabs(dyL) < fabs(dyR);
        const double dx     = pR.x - pL.x;
        double       lambda = (useL ? dyL : dyR) / (dyL - dyR);
        if (!std::isfinite(lambda))
            lambda = 0.0;
        vec4 xyzz;
        xyzz.x            = fma(lambda, dx, useL ? pL.x : pR.x);
        const double pDy  = pR.y - pL.y;
        const double qDy  = qR.y - qL.y;
        const bool   useP = fabs(pDy) < fabs(qDy);
        xyzz.y            = fma(lambda, useP ? pDy : qDy,
                     useL ? (useP ? pL.y : qL.y) : (useP ? pR.y : qR.y));
        xyzz.z            = fma(lambda, pR.z - pL.z, useL ? pL.z : pR.z);
        xyzz.w            = fma(lambda, qR.z - qL.z, useL ? qL.z : qR.z);
        return xyzz;
    }

    template<const bool inverted>
    /// <summary>
    /// 并行仿函数：把“P 的边对 Q 的面”的碰撞关系展开为 Q 的三角形半边索引，
    /// 写入输出索引数组，供后续去重。
    /// </summary>
    /// <typeparam name="inverted">为 true 时交换两条索引的存放顺序。</typeparam>
    struct CopyFaceEdges
    {
        const FESparseIndices& _p1q1;
        // x 既可能是顶点也可能是边（0 或 1）。
        FESparseIndices&             _pXq1;
        FETArrayView<const Halfedge> _halfedgesQ;
        const size_t               _offset;

        /// <summary>
        /// 处理第 i 条边-面关系，将其对应的 Q 三角形的三条半边写入输出。
        /// </summary>
        /// <param name="i">待处理的索引。</param>
        void operator()(const size_t i)
        {
            int idx = int(3 * (i + _offset));
            int pX  = _p1q1.get(i, inverted);
            int q2  = _p1q1.get(i, !inverted);

            for (const int j : {0, 1, 2})
            {
                const int      q1   = 3 * q2 + j;
                const Halfedge edge = _halfedgesQ[q1];
                int            a    = pX;
                int            b    = edge.isForward() ? q1 : edge._pairedHalfedge;
                if (inverted)
                    std::swap(a, b);
                _pXq1.set(idx + static_cast<size_t>(j), a, b);
            }
        }
    };

    /// <summary>
    /// 从边-面碰撞对 p1q2 与 p2q1 中提取 P、Q 之间实际相交的边对，
    /// 去重后得到 p1q1。
    /// </summary>
    /// <param name="inP">输入流形 P。</param>
    /// <param name="inQ">输入流形 Q。</param>
    /// <param name="p1q2">P 的边与 Q 的面的碰撞对。</param>
    /// <param name="p2q1">Q 的边与 P 的面的碰撞对（反向）。</param>
    /// <returns>去重后的 P 边与 Q 边候选对。</returns>
    FESparseIndices Filter11(const FEManifold::Impl& inP, const FEManifold::Impl& inQ, const FESparseIndices& p1q2, const FESparseIndices& p2q1)
    {
        ZoneScoped;
        FESparseIndices p1q1(3 * p1q2.size() + 3 * p2q1.size());
        for_each_n(autoPolicy(p1q2.size(), size_t(1e5)), countAt(0_uz), p1q2.size(),
                   CopyFaceEdges<false>({p1q2, p1q1, inQ._halfedge, 0_uz}));
        for_each_n(autoPolicy(p2q1.size(), (size_t)1e5), countAt(0_uz), p2q1.size(),
                   CopyFaceEdges<true>({p2q1, p1q1, inP._halfedge, p1q2.size()}));
        p1q1.uniques();
        return p1q1;
    }

    /// <summary>
    /// 判断 p 是否位于 q 的负方向一侧（二者相等时由 dir 的符号决定），
    /// 用于符号扰动下的阴影测试。
    /// </summary>
    /// <param name="p">待判断的坐标值。</param>
    /// <param name="q">参考坐标值。</param>
    /// <param name="dir">相等时用于打破平局的方向。</param>
    /// <returns>p 在 q 的负向一侧时返回 true。</returns>
    inline bool Shadows(double p, double q, double dir)
    {
        return p == q ? dir < 0 : p < q;
    }

    /// <summary>
    /// 计算 P 的顶点 p0 与 Q 的半边 q1 在 XY 投影上的阴影关系，
    /// 并在发生重叠时插值出交点。
    /// </summary>
    /// <param name="p0">P 的顶点索引。</param>
    /// <param name="q1">Q 的半边索引。</param>
    /// <param name="vertPosP">P 的顶点坐标。</param>
    /// <param name="vertPosQ">Q 的顶点坐标。</param>
    /// <param name="halfedgeQ">Q 的半边数组。</param>
    /// <param name="expandP">P 的符号扰动扩张量。</param>
    /// <param name="normalP">P 的顶点法向。</param>
    /// <param name="reverse">是否交换 P 与 Q 的角色。</param>
    /// <returns>阴影计数 s01 与交点处的 (y, z) 分量；不重叠时 y 为 NaN。</returns>
    inline std::pair<int, vec2> Shadow01(const int p0, const int q1, FETArrayView<const vec3> vertPosP, FETArrayView<const vec3> vertPosQ, FETArrayView<const Halfedge> halfedgeQ, const double expandP, FETArrayView<const vec3> normalP, const bool reverse)
    {
        const int    q1s  = halfedgeQ[q1]._startVert;
        const int    q1e  = halfedgeQ[q1]._endVert;
        const double p0x  = vertPosP[p0].x;
        const double q1sx = vertPosQ[q1s].x;
        const double q1ex = vertPosQ[q1e].x;
        int          s01  = reverse ? Shadows(q1sx, p0x, expandP * normalP[q1s].x) - Shadows(q1ex, p0x, expandP * normalP[q1e].x)
                                    : Shadows(p0x, q1ex, expandP * normalP[p0].x) - Shadows(p0x, q1sx, expandP * normalP[p0].x);
        vec2         yz01(NAN);

        if (s01 != 0)
        {
            yz01 = Interpolate(vertPosQ[q1s], vertPosQ[q1e], vertPosP[p0].x);
            if (reverse)
            {
                vec3         diff   = vertPosQ[q1s] - vertPosP[p0];
                const double start2 = glm::dot(diff, diff);
                diff                = vertPosQ[q1e] - vertPosP[p0];
                const double end2   = glm::dot(diff, diff);
                const double dir    = start2 < end2 ? normalP[q1s].y : normalP[q1e].y;
                if (!Shadows(yz01[0], vertPosP[p0].y, expandP * dir))
                    s01 = 0;
            }
            else
            {
                if (!Shadows(vertPosP[p0].y, yz01[0], expandP * normalP[p0].y))
                    s01 = 0;
            }
        }
        return std::make_pair(s01, yz01);
    }

    /// <summary>
    /// 在升序的 int64 数组中做四叉分块查找，返回 key 所在下标。
    /// </summary>
    /// <param name="array">升序排列的键数组。</param>
    /// <param name="key">要查找的键。</param>
    /// <returns>键所在下标；未找到时返回 size_t 的最大值。</returns>
    /// <remarks>
    /// 参考 https://github.com/scandum/binary_search/blob/master/README.md，
    /// 在大数组上比标准二分查找快得多。
    /// </remarks>
    size_t monobound_quaternary_search(FETArrayView<const int64_t> array, int64_t key)
    {
        if (array.size() == 0)
        {
            return std::numeric_limits<size_t>::max();
        }
        size_t bot = 0;
        size_t top = array.size();
        while (top >= 65536)
        {
            size_t mid = top / 4;
            top -= mid * 3;
            if (key < array[bot + mid * 2])
            {
                if (key >= array[bot + mid])
                {
                    bot += mid;
                }
            }
            else
            {
                bot += mid * 2;
                if (key >= array[bot + mid])
                {
                    bot += mid;
                }
            }
        }

        while (top > 3)
        {
            size_t mid = top / 2;
            if (key >= array[bot + mid])
            {
                bot += mid;
            }
            top -= mid;
        }

        while (top--)
        {
            if (key == array[bot + top])
            {
                return bot + top;
            }
        }
        return size_t(-1);
    }

    /// <summary>
    /// 并行仿函数：对每一对相交的 P 边与 Q 边，计算符号计数 s11 与交点 xyzz11。
    /// </summary>
    struct Kernel11
    {
        FETArrayView<vec4>           _xyzz;
        FETArrayView<int>            _s;
        FETArrayView<const vec3>     _vertPosP;
        FETArrayView<const vec3>     _vertPosQ;
        FETArrayView<const Halfedge> _halfedgeP;
        FETArrayView<const Halfedge> _halfedgeQ;
        const double               _expandP;
        FETArrayView<const vec3>     _normalP;
        const FESparseIndices&       _p1q1;

        /// <summary>
        /// 处理第 idx 对边-边关系：统计阴影符号，并在相交时求两条边在 XY
        /// 投影上的交点及其 z 值。
        /// </summary>
        /// <param name="idx">待处理的索引。</param>
        void operator()(const size_t idx)
        {
            const int p1     = _p1q1.get(idx, false);
            const int q1     = _p1q1.get(idx, true);
            vec4&     xyzz11 = _xyzz[idx];
            int&      s11    = _s[idx];

            // 对于 pRL[k]、qRL[k]，k==0 表示左侧，k==1 表示右侧。
            int  k = 0;
            vec3 pRL[2], qRL[2];
            // 左、右两侧必须且只能有一侧形成阴影，这确保了
            // 交点位于左右两侧之间。
            bool shadows = false;
            s11          = 0;

            const int p0[2] = {_halfedgeP[p1]._startVert, _halfedgeP[p1]._endVert};
            for (int i : {0, 1})
            {
                const auto syz01 = Shadow01(p0[i], q1, _vertPosP, _vertPosQ, _halfedgeQ, _expandP, _normalP, false);
                const int  s01   = syz01.first;
                const vec2 yz01  = syz01.second;
                // 若该值为 NaN，则说明二者不重叠。
                if (std::isfinite(yz01[0]))
                {
                    s11 += s01 * (i == 0 ? -1 : 1);
                    if (k < 2 && (k == 0 || (s01 != 0) != shadows))
                    {
                        shadows = s01 != 0;
                        pRL[k]  = _vertPosP[p0[i]];
                        qRL[k]  = vec3(pRL[k].x, yz01.x, yz01.y);
                        ++k;
                    }
                }
            }

            const int q0[2] = {_halfedgeQ[q1]._startVert, _halfedgeQ[q1]._endVert};
            for (int i : {0, 1})
            {
                const auto syz10 = Shadow01(q0[i], p1, _vertPosQ, _vertPosP, _halfedgeP, _expandP, _normalP, true);
                const int  s10   = syz10.first;
                const vec2 yz10  = syz10.second;
                // 若该值为 NaN，则说明二者不重叠。
                if (std::isfinite(yz10[0]))
                {
                    s11 += s10 * (i == 0 ? -1 : 1);
                    if (k < 2 && (k == 0 || (s10 != 0) != shadows))
                    {
                        shadows = s10 != 0;
                        qRL[k]  = _vertPosQ[q0[i]];
                        pRL[k]  = vec3(qRL[k].x, yz10.x, yz10.y);
                        ++k;
                    }
                }
            }
            // 无交点
            if (s11 == 0)
            {
                xyzz11 = vec4(NAN);
            }
            else
            {
                DEBUG_ASSERT(k == 2, logicErr, "Boolean manifold error: s11");
                xyzz11 = Intersect(pRL[0], pRL[1], qRL[0], qRL[1]);

                const int    p1s    = _halfedgeP[p1]._startVert;
                const int    p1e    = _halfedgeP[p1]._endVert;
                vec3         diff   = _vertPosP[p1s] - vec3(xyzz11);
                const double start2 = glm::dot(diff, diff);
                diff                = _vertPosP[p1e] - vec3(xyzz11);
                const double end2   = glm::dot(diff, diff);
                const double dir    = start2 < end2 ? _normalP[p1s].z : _normalP[p1e].z;

                if (!Shadows(xyzz11.z, xyzz11.w, _expandP * dir))
                    s11 = 0;
            }
        }
    };

    /// <summary>
    /// 计算所有相交边对的阴影计数与交点，并剔除无有效交点的项。
    /// </summary>
    /// <param name="p1q1">P 边与 Q 边的候选对，函数会就地剔除无效项。</param>
    /// <param name="inP">输入流形 P。</param>
    /// <param name="inQ">输入流形 Q。</param>
    /// <param name="expandP">P 的符号扰动扩张量。</param>
    /// <returns>符号计数数组与交点数组。</returns>
    std::tuple<FETArray<int>, FETArray<vec4>> Shadow11(FESparseIndices&        p1q1,
                                                   const FEManifold::Impl& inP,
                                                   const FEManifold::Impl& inQ,
                                                   double                expandP)
    {
        ZoneScoped;
        FETArray<int>  s11(p1q1.size());
        FETArray<vec4> xyzz11(p1q1.size());

        for_each_n(autoPolicy(p1q1.size(), (size_t)1e4), countAt(0_uz), p1q1.size(),
                   Kernel11({xyzz11, s11, inP._vertPos, inQ._vertPos, inP._halfedge,
                             inQ._halfedge, expandP, inP._vertNormal, p1q1}));

        p1q1.KeepFinite(xyzz11, s11);

        return std::make_tuple(s11, xyzz11);
    };

    /// <summary>
    /// 并行仿函数：计算 P 的顶点与 Q 的三角形之间的符号计数 s02 与交点 z02。
    /// </summary>
    struct Kernel02
    {
        FETArrayView<int>            _s;
        FETArrayView<double>         _z;
        FETArrayView<const vec3>     _vertPosP;
        FETArrayView<const Halfedge> _halfedgeQ;
        FETArrayView<const vec3>     _vertPosQ;
        const double               _expandP;
        FETArrayView<const vec3>     _vertNormalP;
        const FESparseIndices&       _p0q2;
        const bool                 _forward;

        /// <summary>
        /// 处理第 idx 个顶点-三角形关系，累加各边的阴影符号并插值出交点 z 值。
        /// </summary>
        /// <param name="idx">待处理的索引。</param>
        void operator()(const size_t idx)
        {
            const int p0  = _p0q2.get(idx, !_forward);
            const int q2  = _p0q2.get(idx, _forward);
            int&      s02 = _s[idx];
            double&   z02 = _z[idx];

            // 对于 yzzLR[k]，k==0 表示左侧，k==1 表示右侧。
            int  k = 0;
            vec3 yzzRL[2];
            // 左、右两侧必须且只能有一侧形成阴影，这确保了
            // 交点位于左右两侧之间。
            bool   shadows     = false;
            int    closestVert = -1;
            double minMetric   = std::numeric_limits<double>::infinity();
            s02                = 0;

            const vec3 posP = _vertPosP[p0];
            for (const int i : {0, 1, 2})
            {
                const int      q1   = 3 * q2 + i;
                const Halfedge edge = _halfedgeQ[q1];
                const int      q1F  = edge.isForward() ? q1 : edge._pairedHalfedge;

                if (!_forward)
                {
                    const int    qVert  = _halfedgeQ[q1F]._startVert;
                    const vec3   diff   = posP - _vertPosQ[qVert];
                    const double metric = glm::dot(diff, diff);
                    if (metric < minMetric)
                    {
                        minMetric   = metric;
                        closestVert = qVert;
                    }
                }

                const auto syz01 = Shadow01(p0, q1F, _vertPosP, _vertPosQ, _halfedgeQ, _expandP, _vertNormalP, !_forward);
                const int  s01   = syz01.first;
                const vec2 yz01  = syz01.second;
                // 若该值为 NaN，则说明二者不重叠。
                if (std::isfinite(yz01[0]))
                {
                    s02 += s01 * (_forward == edge.isForward() ? -1 : 1);
                    if (k < 2 && (k == 0 || (s01 != 0) != shadows))
                    {
                        shadows    = s01 != 0;
                        yzzRL[k++] = vec3(yz01[0], yz01[1], yz01[1]);
                    }
                }
            }

            if (s02 == 0)
            { // 无交点
                z02 = NAN;
            }
            else
            {
                DEBUG_ASSERT(k == 2, logicErr, "Boolean manifold error: s02");
                vec3 vertPos = _vertPosP[p0];
                z02          = Interpolate(yzzRL[0], yzzRL[1], vertPos.y)[1];
                if (_forward)
                {
                    if (!Shadows(vertPos.z, z02, _expandP * _vertNormalP[p0].z))
                        s02 = 0;
                }
                else
                {
                    // DEBUG_ASSERT(closestVert != -1, topologyErr, "No closest vert");
                    if (!Shadows(z02, vertPos.z, _expandP * _vertNormalP[closestVert].z))
                        s02 = 0;
                }
            }
        }
    };

    /// <summary>
    /// 计算顶点落在一个三角形内的阴影计数与交点 z 值，并剔除未落在三角形内的项。
    /// </summary>
    /// <param name="inP">提供顶点的输入流形 P。</param>
    /// <param name="inQ">提供三角形的输入流形 Q。</param>
    /// <param name="p0q2">顶点与三角形的候选对，函数会就地剔除无效项。</param>
    /// <param name="forward">是否按正向处理，否则视为反向。</param>
    /// <param name="expandP">P 的符号扰动扩张量。</param>
    /// <returns>符号计数数组与 z 值数组。</returns>
    std::tuple<FETArray<int>, FETArray<double>> Shadow02(const FEManifold::Impl& inP,
                                                     const FEManifold::Impl& inQ,
                                                     FESparseIndices& p0q2, bool forward,
                                                     double expandP)
    {
        ZoneScoped;
        FETArray<int>    s02(p0q2.size());
        FETArray<double> z02(p0q2.size());

        auto vertNormalP = forward ? inP._vertNormal : inQ._vertNormal;
        for_each_n(autoPolicy(p0q2.size(), (size_t)1e4), countAt(0_uz), p0q2.size(),
                   Kernel02({s02, z02, inP._vertPos, inQ._halfedge, inQ._vertPos,
                             expandP, vertNormalP, p0q2, forward}));

        p0q2.KeepFinite(z02, s02);

        return std::make_tuple(s02, z02);
    };

    /// <summary>
    /// 并行仿函数：计算 P 的边与 Q 的三角形的符号计数 x12 及交点 v12。
    /// </summary>
    struct Kernel12
    {
        FETArrayView<int>            x;
        FETArrayView<vec3>           v;
        FETArrayView<const int64_t>  p0q2;
        FETArrayView<const int>      s02;
        FETArrayView<const double>   z02;
        FETArrayView<const int64_t>  p1q1;
        FETArrayView<const int>      s11;
        FETArrayView<const vec4>     xyzz11;
        FETArrayView<const Halfedge> halfedgesP;
        FETArrayView<const Halfedge> halfedgesQ;
        FETArrayView<const vec3>     _vertPosP;
        const bool                 forward;
        const FESparseIndices&       p1q2;

        /// <summary>
        /// 处理第 id 个边-三角形关系：累加符号计数，并在相交时求出三维交点。
        /// </summary>
        /// <param name="id">待处理的索引。</param>
        void operator()(const size_t id)
        {
            int   p1  = p1q2.get(id, !forward);
            int   q2  = p1q2.get(id, forward);
            int&  x12 = x[id];
            vec3& v12 = v[id];

            // 对于 xzyLR-[k]，k==0 表示左侧，k==1 表示右侧。
            int  k = 0;
            vec3 xzyLR0[2];
            vec3 xzyLR1[2];
            // 左、右两侧必须且只能有一侧形成阴影，这确保了
            // 交点位于左右两侧之间。
            bool shadows = false;
            x12          = 0;

            const Halfedge edge0 = halfedgesP[p1];

            for (int vert : {edge0._startVert, edge0._endVert})
            {
                const int64_t key = forward ? FESparseIndices::EncodePQ(vert, q2) : FESparseIndices::EncodePQ(q2, vert);
                const size_t  idx = monobound_quaternary_search(p0q2, key);
                if (idx != std::numeric_limits<size_t>::max())
                {
                    const int s = s02[idx];
                    x12 += s * ((vert == edge0._startVert) == forward ? 1 : -1);
                    if (k < 2 && (k == 0 || (s != 0) != shadows))
                    {
                        shadows   = s != 0;
                        xzyLR0[k] = _vertPosP[vert];
                        std::swap(xzyLR0[k].y, xzyLR0[k].z);
                        xzyLR1[k]    = xzyLR0[k];
                        xzyLR1[k][1] = z02[idx];
                        k++;
                    }
                }
            }

            for (const int i : {0, 1, 2})
            {
                const int      q1   = 3 * q2 + i;
                const Halfedge edge = halfedgesQ[q1];
                const int      q1F  = edge.isForward() ? q1 : edge._pairedHalfedge;
                const int64_t  key  = forward ? FESparseIndices::EncodePQ(p1, q1F) : FESparseIndices::EncodePQ(q1F, p1);
                const size_t   idx  = monobound_quaternary_search(p1q1, key);
                if (idx != std::numeric_limits<size_t>::max())
                {
                    // 对于未找到的项，
                    // s 被隐式视为零
                    const int s = s11[idx];
                    x12 -= s * (edge.isForward() ? 1 : -1);
                    if (k < 2 && (k == 0 || (s != 0) != shadows))
                    {
                        shadows      = s != 0;
                        auto xyzz    = xyzz11[idx];
                        xzyLR0[k][0] = xyzz.x;
                        xzyLR0[k][1] = xyzz.z;
                        xzyLR0[k][2] = xyzz.y;
                        xzyLR1[k]    = xzyLR0[k];
                        xzyLR1[k][1] = xyzz.w;
                        if (!forward)
                            std::swap(xzyLR0[k][1], xzyLR1[k][1]);
                        k++;
                    }
                }
            }

            if (x12 == 0)
            {
                // 无交点
                v12 = vec3(NAN);
            }
            else
            {
                DEBUG_ASSERT(k == 2, logicErr, "Boolean manifold error: v12");
                auto xzyy = Intersect(xzyLR0[0], xzyLR0[1], xzyLR1[0], xzyLR1[1]);
                v12.x     = xzyy[0];
                v12.y     = xzyy[2];
                v12.z     = xzyy[1];
            }
        }
    };

    /// <summary>
    /// 计算所有相交的边与三角形的交点坐标及符号计数，并剔除无有效交点的项。
    /// </summary>
    /// <param name="inP">输入流形 P。</param>
    /// <param name="inQ">输入流形 Q。</param>
    /// <param name="s02">顶点-三角形阴影计数。</param>
    /// <param name="p0q2">顶点-三角形候选对。</param>
    /// <param name="s11">边-边阴影计数。</param>
    /// <param name="p1q1">边-边候选对。</param>
    /// <param name="z02">顶点-三角形交点 z 值。</param>
    /// <param name="xyzz11">边-边交点数据。</param>
    /// <param name="p1q2">边-三角形候选对，函数会就地剔除无效项。</param>
    /// <param name="forward">是否按正向处理，否则视为反向。</param>
    /// <returns>符号计数数组与交点坐标数组。</returns>
    std::tuple<FETArray<int>, FETArray<vec3>> Intersect12(
        const FEManifold::Impl& inP, const FEManifold::Impl& inQ, const FETArray<int>& s02, const FESparseIndices& p0q2, const FETArray<int>& s11, const FESparseIndices& p1q1, const FETArray<double>& z02, const FETArray<vec4>& xyzz11, FESparseIndices& p1q2, bool forward)
    {
        ZoneScoped;
        FETArray<int>  x12(p1q2.size());
        FETArray<vec3> v12(p1q2.size());

        for_each_n(
            autoPolicy(p1q2.size(), (size_t)1e4), countAt(0_uz), p1q2.size(),
            Kernel12({x12, v12, p0q2.asVec64(), s02, z02, p1q1.asVec64(), s11, xyzz11,
                      inP._halfedge, inQ._halfedge, inP._vertPos, forward, p1q2}));

        p1q2.KeepFinite(v12, x12);

        return std::make_tuple(x12, v12);
    };

    /// <summary>
    /// 累加顶点上的符号计数，得到 P 中每个顶点的绕数 w03。
    /// </summary>
    /// <param name="inP">输入流形 P，用于确定顶点数量。</param>
    /// <param name="_vertices">参与统计的顶点索引。</param>
    /// <param name="s02">各顶点对应的符号计数。</param>
    /// <param name="reverse">为 true 时对计数取反。</param>
    /// <returns>每个顶点的绕数数组。</returns>
    FETArray<int> Winding03(const FEManifold::Impl& inP, FETArray<int>& _vertices, FETArray<int>& s02, bool reverse)
    {
        ZoneScoped;
        // 未被阴影覆盖（不在 p0q2 中）的顶点绕数为零。
        FETArray<int> w03(inP.NumVert(), 0);
        if (_vertices.size() <= 1e5)
        {
            for_each_n(ExecutionPolicy::Seq, countAt(0), s02.size(),
                       [&w03, &_vertices, &s02, reverse](const int i)
                       {
                           w03[_vertices[i]] += s02[i] * (reverse ? -1 : 1);
                       });
        }
        else
        {
            for_each_n(ExecutionPolicy::Par, countAt(0), s02.size(),
                       [&w03, &_vertices, &s02, reverse](const int i)
                       {
                           atomicAdd(w03[_vertices[i]], s02[i] * (reverse ? -1 : 1));
                       });
        }
        return w03;
    };

    FEBoolean3::FEBoolean3(const FEManifold::Impl& inP, const FEManifold::Impl& inQ, OpType op)
        : _inP(inP), _inQ(inQ), _expandP(op == OpType::Add ? 1.0 : -1.0)
    {
        // 符号扰动：
        // 并集 -> 扩张 inP
        // 差集、交集 -> 收缩 inP

        if (inP.IsEmpty() || inQ.IsEmpty() || !inP._bBox.DoesOverlap(inQ._bBox))
        {
            PRINT("No overlap, early out");
            _w03.resize(inP.NumVert(), 0);
            _w30.resize(inQ.NumVert(), 0);
            return;
        }

        // 第 3 层
        // 查找边-三角形重叠（粗筛阶段）
        _p1q2 = _inQ.EdgeCollisions(_inP);
        _p2q1 = _inP.EdgeCollisions(_inQ, true); // 反向

        _p1q2.sort();
        PRINT("p1q2 size = " << _p1q2.size());

        _p2q1.sort();
        PRINT("p2q1 size = " << _p2q1.size());

        // 第 2 层
        // 查找在 XY 投影上重叠的 _vertices 与 _faces
        FESparseIndices p0q2 = inQ.VertexCollisionsZ(inP._vertPos);
        p0q2.sort();
        PRINT("p0q2 size = " << p0q2.size());

        FESparseIndices p2q0 = inP.VertexCollisionsZ(inQ._vertPos, true); // 反向
        p2q0.sort();
        PRINT("p2q0 size = " << p2q0.size());

        // 从第 3 层中找出相关的边对
        FESparseIndices p1q1 = Filter11(_inP, _inQ, _p1q2, _p2q1);
        PRINT("p1q1 size = " << p1q1.size());

        // 第 2 层
        // 构建两条边在 XY 投影上的交点，以及每条边在交点处的 z 值，
        // 仅保留确实存在交点的项。
        FETArray<int>  s11;
        FETArray<vec4> xyzz11;
        std::tie(s11, xyzz11) = Shadow11(p1q1, inP, inQ, _expandP);
        PRINT("s11 size = " << s11.size());

        // 构建 _vertices 在三角形上的 Z 投影，
        // 仅保留落在三角形内部的项。
        FETArray<int>    s02;
        FETArray<double> z02;
        std::tie(s02, z02) = Shadow02(inP, inQ, p0q2, true, _expandP);
        PRINT("s02 size = " << s02.size());

        FETArray<int>    s20;
        FETArray<double> z20;
        std::tie(s20, z20) = Shadow02(inQ, inP, p2q0, false, _expandP);
        PRINT("s20 size = " << s20.size());

        // 第 3 层
        // 构建边与三角形的交点，仅保留
        // 确实相交的项，并记录边穿过
        // 三角形的方向。
        std::tie(_x12, _v12) =
            Intersect12(inP, inQ, s02, p0q2, s11, p1q1, z02, xyzz11, _p1q2, true);
        PRINT("x12 size = " << _x12.size());

        std::tie(_x21, _v21) =
            Intersect12(inQ, inP, s20, p2q0, s11, p1q1, z20, xyzz11, _p2q1, false);
        PRINT("x21 size = " << _x21.size());

        s11.clear();
        xyzz11.clear();
        z02.clear();
        z20.clear();

        FETArray<int> p0 = p0q2.copy(false);
        p0q2.resize(0);
        FETArray<int> q0 = p2q0.copy(true);
        p2q0.resize(0);
        // 汇总所有 _vertices 的绕数。
        _w03 = Winding03(inP, p0, s02, false);

        _w30 = Winding03(inQ, q0, s20, true);
    }
}

template<>
/// <summary>
/// std::pair&lt;int, int&gt; 的哈希特化，用于以面索引对为键的并发映射。
/// </summary>
struct std::hash<std::pair<int, int>>
{
    /// <summary>
    /// 计算整数对的哈希值。
    /// </summary>
    /// <param name="p">待哈希的整数对。</param>
    /// <returns>哈希值。</returns>
    size_t operator()(const std::pair<int, int>& p) const
    {
        return std::hash<int>()(p.first) ^ std::hash<int>()(p.second);
    }
};

namespace   FE
{
    /// <summary>
    /// 二元仿函数：返回两个整数绝对值之和，用于前缀和统计顶点重复次数。
    /// </summary>
    struct AbsSum
    {
        /// <summary>
        /// 计算两个整数绝对值之和。
        /// </summary>
        /// <param name="a">第一个整数。</param>
        /// <param name="b">第二个整数。</param>
        /// <returns>两数绝对值之和。</returns>
        inline int operator()(int a, int b) const
        {
            return abs(a) + abs(b);
        }
    };

    /// <summary>
    /// 并行仿函数：按包含数（绕数）复制顶点坐标，生成输出流形的顶点。
    /// </summary>
    struct DuplicateVerts
    {
        FETArrayView<vec3>       _vertPosR;
        FETArrayView<const int>  _inclusion;
        FETArrayView<const int>  _vertR;
        FETArrayView<const vec3> _vertPosP;

        /// <summary>
        /// 把第 vert 个输入顶点复制到输出中的对应位置及后续重复位置。
        /// </summary>
        /// <param name="vert">输入顶点索引。</param>
        inline void operator()(size_t vert)
        {
            const int n = std::abs(_inclusion[vert]);
            for (int i = 0; i < n; ++i)
            {
                _vertPosR[_vertR[vert] + i] = _vertPosP[vert];
            }
        }
    };

    /// <summary>
    /// 并行仿函数：统计每个面上的顶点数（按包含数的绝对值累加）。
    /// </summary>
    /// <typeparam name="atomic">为 true 时使用原子累加。</typeparam>
    template<bool atomic>
    struct CountVerts
    {
        FETArrayView<Halfedge>  _halfedges;
        FETArrayView<int>       _count;
        FETArrayView<const int> _inclusion;

        /// <summary>
        /// 把第 i 条半边的起点包含数累加到所属的面上。
        /// </summary>
        /// <param name="i">半边索引。</param>
        void operator()(size_t i)
        {
            if (atomic)
                atomicAdd(_count[i / 3], std::abs(_inclusion[_halfedges[i]._startVert]));
            else
                _count[i / 3] += std::abs(_inclusion[_halfedges[i]._startVert]);
        }
    };

    /// <summary>
    /// 并行仿函数：把新交点计入其所属的边两侧的面以及对应的三角形。
    /// </summary>
    /// <typeparam name="inverted">为 true 时交换索引的读取顺序。</typeparam>
    /// <typeparam name="atomic">为 true 时使用原子累加。</typeparam>
    template<const bool inverted, const bool atomic>
    struct CountNewVerts
    {
        FETArrayView<int>            _countP;
        FETArrayView<int>            _countQ;
        FETArrayView<const int>      _i12;
        const FESparseIndices&       _pq;
        FETArrayView<const Halfedge> _halfedges;

        /// <summary>
        /// 处理第 idx 个边-三角形关系，把交点数量累加到相关的面计数上。
        /// </summary>
        /// <param name="idx">待处理的索引。</param>
        void operator()(size_t idx)
        {
            int edgeP     = _pq.get(idx, inverted);
            int faceQ     = _pq.get(idx, !inverted);
            int inclusion = std::abs(_i12[idx]);

            if (atomic)
            {
                atomicAdd(_countQ[faceQ], inclusion);
                const Halfedge half = _halfedges[edgeP];
                atomicAdd(_countP[edgeP / 3], inclusion);
                atomicAdd(_countP[half._pairedHalfedge / 3], inclusion);
            }
            else
            {
                _countQ[faceQ] += inclusion;
                const Halfedge half = _halfedges[edgeP];
                _countP[edgeP / 3] += inclusion;
                _countP[half._pairedHalfedge / 3] += inclusion;
            }
        }
    };

    using ArrayInt = FETArray<int>;
    /// <summary>
    /// 统计输出流形中各面的顶点数，分配半边与面的存储空间，
    /// 并生成面索引映射与面法向。
    /// </summary>
    /// <param name="outR">输出流形，函数会为其分配面法向与半边空间。</param>
    /// <param name="inP">输入流形 P。</param>
    /// <param name="inQ">输入流形 Q。</param>
    /// <param name="i03">P 顶点的包含数。</param>
    /// <param name="i30">Q 顶点的包含数。</param>
    /// <param name="i12">P 边与 Q 面交点的包含数。</param>
    /// <param name="i21">Q 边与 P 面交点的包含数。</param>
    /// <param name="p1q2">P 边与 Q 面的碰撞对。</param>
    /// <param name="p2q1">Q 边与 P 面的碰撞对。</param>
    /// <param name="invertQ">是否反转 Q 的面法向（差集运算）。</param>
    /// <returns>每个面的首条半边索引与原始面到输出面的映射。</returns>
    std::tuple<ArrayInt, ArrayInt> SizeOutput(
        FEManifold::Impl& outR, const FEManifold::Impl& inP, const FEManifold::Impl& inQ, const ArrayInt& i03, const ArrayInt& i30, const ArrayInt& i12, const ArrayInt& i21, const FESparseIndices& p1q2, const FESparseIndices& p2q1, bool invertQ)
    {
        ZoneScoped;
        ArrayInt sidesPerFacePQ(inP.NumTri() + inQ.NumTri(), 0);
        // 注意：numFaceR <= facePQ2R.size() = sidesPerFacePQ.size() + 1

        auto sidesPerFaceP = sidesPerFacePQ.view(0, inP.NumTri());
        auto sidesPerFaceQ = sidesPerFacePQ.view(inP.NumTri(), inQ.NumTri());

        if (inP._halfedge.size() >= 1e5)
        {
            for_each(ExecutionPolicy::Par, countAt(0_uz), countAt(inP._halfedge.size()),
                     CountVerts<true>({inP._halfedge, sidesPerFaceP, i03}));
            for_each(ExecutionPolicy::Par, countAt(0_uz), countAt(inQ._halfedge.size()),
                     CountVerts<true>({inQ._halfedge, sidesPerFaceQ, i30}));
        }
        else
        {
            for_each(ExecutionPolicy::Seq, countAt(0_uz), countAt(inP._halfedge.size()),
                     CountVerts<false>({inP._halfedge, sidesPerFaceP, i03}));
            for_each(ExecutionPolicy::Seq, countAt(0_uz), countAt(inQ._halfedge.size()),
                     CountVerts<false>({inQ._halfedge, sidesPerFaceQ, i30}));
        }

        if (i12.size() >= 1e5)
        {
            for_each_n(ExecutionPolicy::Par, countAt(0), i12.size(),
                       CountNewVerts<false, true>(
                           {sidesPerFaceP, sidesPerFaceQ, i12, p1q2, inP._halfedge}));
            for_each_n(ExecutionPolicy::Par, countAt(0), i21.size(),
                       CountNewVerts<true, true>(
                           {sidesPerFaceQ, sidesPerFaceP, i21, p2q1, inQ._halfedge}));
        }
        else
        {
            for_each_n(ExecutionPolicy::Seq, countAt(0), i12.size(), CountNewVerts<false, false>({sidesPerFaceP, sidesPerFaceQ, i12, p1q2, inP._halfedge}));
            for_each_n(ExecutionPolicy::Seq, countAt(0), i21.size(), CountNewVerts<true, false>({sidesPerFaceQ, sidesPerFaceP, i21, p2q1, inQ._halfedge}));
        }

        ArrayInt facePQ2R(inP.NumTri() + inQ.NumTri() + 1, 0);
        auto     keepFace = TransformItr(sidesPerFacePQ.begin(),
                                         [](int x)
                                         { return x > 0 ? 1 : 0; });

        inclusive_scan(keepFace, keepFace + sidesPerFacePQ.size(),
                       facePQ2R.begin() + 1);
        int numFaceR = facePQ2R.back();
        facePQ2R.resize(inP.NumTri() + inQ.NumTri());

        outR._faceNormal.resize(numFaceR);

        FETArray<size_t> tmpBuffer(outR._faceNormal.size());
        auto           faceIds = TransformItr(countAt(0_uz), [&sidesPerFacePQ](size_t i)
                                              {
            if (sidesPerFacePQ[i] > 0) return i;
            return std::numeric_limits<size_t>::max(); });

        auto next = copy_if(faceIds, faceIds + inP._faceNormal.size(), tmpBuffer.begin(),
                            [](size_t v)
                            {
                                return v != std::numeric_limits<size_t>::max();
                            });

        gather(tmpBuffer.begin(), next, inP._faceNormal.begin(), outR._faceNormal.begin());

        auto faceIdsQ = TransformItr(countAt(0_uz), [&sidesPerFacePQ, &inP](size_t i)
                                     {
            if (sidesPerFacePQ[i + inP._faceNormal.size()] > 0) return i;
            return std::numeric_limits<size_t>::max(); });
        auto end =
            copy_if(faceIdsQ, faceIdsQ + inQ._faceNormal.size(), next,
                    [](size_t v)
                    {
                        return v != std::numeric_limits<size_t>::max();
                    });

        if (invertQ)
        {
            gather(next, end, TransformItr(inQ._faceNormal.begin(), Negate<vec3>()), outR._faceNormal.begin() + std::distance(tmpBuffer.begin(), next));
        }
        else
        {
            gather(next, end, inQ._faceNormal.begin(), outR._faceNormal.begin() + std::distance(tmpBuffer.begin(), next));
        }

        auto     newEnd = remove(sidesPerFacePQ.begin(), sidesPerFacePQ.end(), 0);
        ArrayInt faceEdge(newEnd - sidesPerFacePQ.begin() + 1, 0);
        inclusive_scan(sidesPerFacePQ.begin(), newEnd, faceEdge.begin() + 1);
        outR._halfedge.resize(faceEdge.back());

        return std::make_tuple(faceEdge, facePQ2R);
    }

    /// <summary>
    /// 边上的一个点：顶点索引、沿边方向的投影位置以及是否为起点。
    /// </summary>
    struct EdgePos
    {
        int    vert;
        double edgePos;
        bool   isStart;
    };

    // 当互斥锁过多时，thread sanitizer
    // 无法正确完成检查
#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
    __attribute__((no_sanitize("thread")))
#endif
#endif

    /// <summary>
    /// 把 P 每条与被 Q 的面相交的边上的新交点登记到该边的点列表，
    /// 同时登记到由 Q 的面与 P 的两个相邻面构成的两条新边。
    /// </summary>
    /// <param name="edgesP">P 的边到其交点列表的映射，函数会就地追加。</param>
    /// <param name="edgesNew">新边（面索引对）到其交点列表的映射，函数会就地追加。</param>
    /// <param name="p1q2">P 边与 Q 面的碰撞对。</param>
    /// <param name="i12">各交点的包含数。</param>
    /// <param name="v12R">各交点在输出流形中的顶点索引映射。</param>
    /// <param name="_halfedgeP">P 的半边数组。</param>
    /// <param name="forward">为 false 时反转所有方向。</param>
    /// <remarks>
    /// 这里使用 std::map，因为需要并发地插入元素。
    /// </remarks>
    void
    AddNewEdgeVerts(
        std::map<int, std::vector<EdgePos>>& edgesP, std::map<std::pair<int, int>, std::vector<EdgePos>>& edgesNew, const FESparseIndices& p1q2, const ArrayInt& i12, const ArrayInt& v12R, const FETArray<Halfedge>& _halfedgeP, bool forward)
    {
        ZoneScoped;
        // 对于 P 中与 Q 的某个面相交的每条边（p1q2），把该顶点加入
        // P 对应边的向量，以及两条新边，后者是
        // Q 的该面与 P 上依附于该边的两个面之间的
        // 交线。方向与重数由 i12 给出，v12R 则重映射到
        // 输出顶点索引。当 forward 为 false 时，一切方向均反转。
        auto process = [&](std::function<void(size_t)> lock, std::function<void(size_t)> unlock, size_t i)
        {
            const int edgeP     = p1q2.get(i, !forward);
            const int faceQ     = p1q2.get(i, forward);
            const int vert      = v12R[i];
            const int inclusion = i12[i];

            Halfedge            halfedge = _halfedgeP[edgeP];
            std::pair<int, int> keyRight = {halfedge._pairedHalfedge / 3, faceQ};
            if (!forward)
                std::swap(keyRight.first, keyRight.second);

            std::pair<int, int> keyLeft = {edgeP / 3, faceQ};
            if (!forward)
                std::swap(keyLeft.first, keyLeft.second);

            bool                                                           direction = inclusion < 0;
            std::hash<std::pair<int, int>>                                 pairHasher;
            std::array<std::tuple<bool, size_t, std::vector<EdgePos>*>, 3> edges =
                {
                    std::make_tuple(direction, std::hash<int>{}(edgeP), &edgesP[edgeP]),
                    std::make_tuple(direction ^ !forward, // 非正向时反转
                                    pairHasher(keyRight), &edgesNew[keyRight]),
                    std::make_tuple(direction ^ forward, // 正向时反转
                                    pairHasher(keyLeft), &edgesNew[keyLeft])};
            for (const auto& tuple : edges)
            {
                lock(std::get<1>(tuple));
                for (int j = 0; j < std::abs(inclusion); ++j)
                    std::get<2>(tuple)->push_back({vert + j, 0.0, std::get<0>(tuple)});
                unlock(std::get<1>(tuple));
                direction = !direction;
            }
        };
        auto processFun = std::bind(process, [](size_t) {}, [](size_t) {}, std::placeholders::_1);
        for (size_t i = 0; i < p1q2.size(); ++i)
            processFun(i);
    }

    /// <summary>
    /// 将边上的起点与终点两两配对，形成若干条半边。
    /// </summary>
    /// <param name="edgePos">边上的点列表，函数会就地排序并配对。</param>
    /// <returns>配对后得到的半边列表。</returns>
    /// <remarks>
    /// 对配对方式的选择不影响流形性，但必须按几何顺序配对才有效；若点的顺序不是
    /// 起点-终点-起点-终点交替出现，则输入与输出在几何上不合法，此算法退化为启发式。
    /// </remarks>
    std::vector<Halfedge> PairUp(std::vector<EdgePos>& edgePos)
    {
        // 把起点 _vertices 与终点 _vertices 两两配对形成边。配对方式的选择
        // 对流形性保证而言是任意的，但必须按顺序排列才能
        // 在几何上有效。若顺序不是 起点-终点-起点-终点…… 交替出现，
        // 则输入与输出在几何上均不合法，此算法便退化为
        // 一种启发式方法。
        DEBUG_ASSERT(edgePos.size() % 2 == 0, topologyErr,
                     "Non-manifold edge! Not an even number of points.");
        size_t nEdges = edgePos.size() / 2;
        auto   middle = std::partition(edgePos.begin(), edgePos.end(), [](EdgePos x)
                                       { return x.isStart; });
        DEBUG_ASSERT(static_cast<size_t>(middle - edgePos.begin()) == nEdges, topologyErr, "Non-manifold edge!");
        auto cmp = [](EdgePos a, EdgePos b)
        { return a.edgePos < b.edgePos; };
        std::stable_sort(edgePos.begin(), middle, cmp);
        std::stable_sort(middle, edgePos.end(), cmp);
        std::vector<Halfedge> edges;
        for (size_t i = 0; i < nEdges; ++i)
            edges.push_back({edgePos[i].vert, edgePos[i + nEdges].vert, -1});
        return edges;
    }

    /// <summary>
    /// 把被部分保留的边按绕数截取后追加到输出流形，并分配到对应的面。
    /// </summary>
    /// <param name="outR">输出流形。</param>
    /// <param name="wholeHalfedgeP">标记各半边是否被完整保留，函数会就地更新。</param>
    /// <param name="facePtrR">每个面下一条可用半边的写入位置。</param>
    /// <param name="edgesP">P 的边到其交点列表的映射。</param>
    /// <param name="halfedgeRef">半边的三角形引用。</param>
    /// <param name="inP">输入流形 P。</param>
    /// <param name="i03">P 顶点的包含数。</param>
    /// <param name="vP2R">P 顶点到输出顶点的索引映射。</param>
    /// <param name="faceP2R">P 的面到输出面的映射起始迭代器。</param>
    /// <param name="forward">是否按正向处理，否则视为反向。</param>
    void AppendPartialEdges(FEManifold::Impl& outR, FETArray<char>& wholeHalfedgeP,
                            ArrayInt&                            facePtrR,
                            std::map<int, std::vector<EdgePos>>& edgesP,
                            FETArray<TriRef>& halfedgeRef, const FEManifold::Impl& inP,
                            const ArrayInt& i03, const ArrayInt& vP2R,
                            const ArrayInt::IterC faceP2R, bool forward)
    {
        ZoneScoped;
        // 映射中的每条边都被部分保留；对每条这样的边，查找
        // 其原始顶点，并依据绕数（i03）决定是否纳入，
        // 同时用 vP2R 把它们重映射到输出。使用顶点位置
        // 沿边向量的投影来配对，再把这些
        // 边分配到它们所属的 _faces。
        FETArray<Halfedge>&       _halfedgeR = outR._halfedge;
        const FETArray<vec3>&     vertPosP   = inP._vertPos;
        const FETArray<Halfedge>& _halfedgeP = inP._halfedge;

        for (auto& value : edgesP)
        {
            const int             edgeP    = value.first;
            std::vector<EdgePos>& edgePosP = value.second;

            const Halfedge& halfedge                 = _halfedgeP[edgeP];
            wholeHalfedgeP[edgeP]                    = false;
            wholeHalfedgeP[halfedge._pairedHalfedge] = false;

            const int  vStart  = halfedge._startVert;
            const int  vEnd    = halfedge._endVert;
            const vec3 edgeVec = vertPosP[vEnd] - vertPosP[vStart];
            // 填入旧点的边位置。
            for (EdgePos& edge : edgePosP)
            {
                edge.edgePos = glm::dot(outR._vertPos[edge.vert], edgeVec);
            }

            int     _inclusion = i03[vStart];
            EdgePos edgePos =
                {
                    vP2R[vStart], glm::dot(outR._vertPos[vP2R[vStart]], edgeVec), _inclusion > 0};
            for (int j = 0; j < std::abs(_inclusion); ++j)
            {
                edgePosP.push_back(edgePos);
                ++edgePos.vert;
            }

            _inclusion = i03[vEnd];
            edgePos    = {vP2R[vEnd], glm::dot(outR._vertPos[vP2R[vEnd]], edgeVec), _inclusion < 0};
            for (int j = 0; j < std::abs(_inclusion); ++j)
            {
                edgePosP.push_back(edgePos);
                ++edgePos.vert;
            }

            // 沿长度方向把边排序成起点/终点对
            std::vector<Halfedge> edges = PairUp(edgePosP);

            // 把 _halfedges 加入结果
            const int faceLeftP  = edgeP / 3;
            const int faceLeft   = faceP2R[faceLeftP];
            const int faceRightP = halfedge._pairedHalfedge / 3;
            const int faceRight  = faceP2R[faceRightP];
            // 负的 _inclusion 意味着 _halfedges 被反转，此时引用
            // 指向 _endVert 而非 _startVert，即沿
            // isCCW 方向前进了一个位置。仅当该顶点被保留时有效；若
            // 顶点是新建的，稍后会被忽略。
            const TriRef forwardRef  = {forward ? 0 : 1, -1, faceLeftP};
            const TriRef backwardRef = {forward ? 0 : 1, -1, faceRightP};

            for (Halfedge e : edges)
            {
                const int forwardEdge  = facePtrR[faceLeft]++;
                const int backwardEdge = facePtrR[faceRight]++;

                e._pairedHalfedge        = backwardEdge;
                _halfedgeR[forwardEdge]  = e;
                halfedgeRef[forwardEdge] = forwardRef;

                std::swap(e._startVert, e._endVert);
                e._pairedHalfedge         = forwardEdge;
                _halfedgeR[backwardEdge]  = e;
                halfedgeRef[backwardEdge] = backwardRef;
            }
        }
    }

    /// <summary>
    /// 把新生成的边（Q 的面与 P 的相邻面之间）按最长轴排序配对后追加到输出流形。
    /// </summary>
    /// <param name="outR">输出流形。</param>
    /// <param name="facePtrR">每个面下一条可用半边的写入位置。</param>
    /// <param name="edgesNew">新边（面索引对）到其交点列表的映射。</param>
    /// <param name="halfedgeRef">半边的三角形引用。</param>
    /// <param name="facePQ2R">原始 P、Q 面到输出面的映射。</param>
    /// <param name="numFaceP">P 的面数。</param>
    void AppendNewEdges(
        FEManifold::Impl& outR, ArrayInt& facePtrR, std::map<std::pair<int, int>, std::vector<EdgePos>>& edgesNew, FETArray<TriRef>& halfedgeRef, const ArrayInt& facePQ2R, const int numFaceP)
    {
        ZoneScoped;
        // 把每条边的顶点配对，并依据 key 中的索引分配到 _faces。
        FETArray<Halfedge>& _halfedgeR = outR._halfedge;
        FETArray<vec3>&     vertPosR   = outR._vertPos;

        for (auto& value : edgesNew)
        {
            const int             faceP   = value.first.first;
            const int             faceQ   = value.first.second;
            std::vector<EdgePos>& edgePos = value.second;

            Box bbox;
            for (auto& edge : edgePos)
            {
                bbox.Union(vertPosR[edge.vert]);
            }
            const vec3 size = bbox.Size();
            // 沿最长维度给这些点排序。
            const int i = (size.x > size.y && size.x > size.z) ? 0
                          : size.y > size.z                    ? 1
                                                               : 2;
            for (auto& edge : edgePos)
            {
                edge.edgePos = vertPosR[edge.vert][i];
            }

            // 沿长度方向把边排序成起点/终点对。
            std::vector<Halfedge> edges = PairUp(edgePos);

            // 把 _halfedges 加入结果
            const int    faceLeft    = facePQ2R[faceP];
            const int    faceRight   = facePQ2R[numFaceP + faceQ];
            const TriRef forwardRef  = {0, -1, faceP};
            const TriRef backwardRef = {1, -1, faceQ};
            for (Halfedge e : edges)
            {
                const int forwardEdge  = facePtrR[faceLeft]++;
                const int backwardEdge = facePtrR[faceRight]++;

                e._pairedHalfedge        = backwardEdge;
                _halfedgeR[forwardEdge]  = e;
                halfedgeRef[forwardEdge] = forwardRef;

                std::swap(e._startVert, e._endVert);
                e._pairedHalfedge         = forwardEdge;
                _halfedgeR[backwardEdge]  = e;
                halfedgeRef[backwardEdge] = backwardRef;
            }
        }
    }

    /// <summary>
    /// 并行仿函数：把完整保留的半边按包含数复制到输出流形，并填入配对关系。
    /// </summary>
    struct DuplicateHalfedges
    {
        FETArrayView<Halfedge>       halfedgesR;
        FETArrayView<TriRef>         halfedgeRef;
        FETArrayView<int>            facePtr;
        FETArrayView<const char>     wholeHalfedgeP;
        FETArrayView<const Halfedge> halfedgesP;
        FETArrayView<const int>      i03;
        FETArrayView<const int>      vP2R;
        FETArrayView<const int>      faceP2R;
        const bool                 forward;

        /// <summary>
        /// 处理第 idx 条半边：若被完整保留，则复制并重映射到输出。
        /// </summary>
        /// <param name="idx">半边索引。</param>
        void operator()(const int idx)
        {
            if (!wholeHalfedgeP[idx])
                return;
            Halfedge halfedge = halfedgesP[idx];
            if (!halfedge.isForward())
                return;

            const int _inclusion = i03[halfedge._startVert];
            if (_inclusion == 0)
                return;
            if (_inclusion < 0)
            { // 反转
                std::swap(halfedge._startVert, halfedge._endVert);
            }
            halfedge._startVert  = vP2R[halfedge._startVert];
            halfedge._endVert    = vP2R[halfedge._endVert];
            const int faceLeftP  = idx / 3;
            const int newFace    = faceP2R[faceLeftP];
            const int faceRightP = halfedge._pairedHalfedge / 3;
            const int faceRight  = faceP2R[faceRightP];
            // 负的 _inclusion 意味着 _halfedges 被反转，此时引用
            // 指向 _endVert 而非 _startVert，即沿
            // isCCW 方向前进了一个位置。
            const TriRef forwardRef  = {forward ? 0 : 1, -1, faceLeftP};
            const TriRef backwardRef = {forward ? 0 : 1, -1, faceRightP};

            for (int i = 0; i < std::abs(_inclusion); ++i)
            {
                int forwardEdge          = atomicAdd(facePtr[newFace], 1);
                int backwardEdge         = atomicAdd(facePtr[faceRight], 1);
                halfedge._pairedHalfedge = backwardEdge;

                halfedgesR[forwardEdge]   = halfedge;
                halfedgesR[backwardEdge]  = {halfedge._endVert, halfedge._startVert, forwardEdge};
                halfedgeRef[forwardEdge]  = forwardRef;
                halfedgeRef[backwardEdge] = backwardRef;

                ++halfedge._startVert;
                ++halfedge._endVert;
            }
        }
    };

    /// <summary>
    /// 把所有被完整保留的半边追加到输出流形。
    /// </summary>
    /// <param name="outR">输出流形。</param>
    /// <param name="facePtrR">每个面下一条可用半边的写入位置。</param>
    /// <param name="halfedgeRef">半边的三角形引用。</param>
    /// <param name="inP">输入流形 P。</param>
    /// <param name="wholeHalfedgeP">标记各半边是否被完整保留。</param>
    /// <param name="i03">P 顶点的包含数。</param>
    /// <param name="vP2R">P 顶点到输出顶点的索引映射。</param>
    /// <param name="faceP2R">P 的面到输出面的映射。</param>
    /// <param name="forward">是否按正向处理，否则视为反向。</param>
    void AppendWholeEdges(FEManifold::Impl& outR, ArrayInt& facePtrR,
                          FETArray<TriRef>& halfedgeRef, const FEManifold::Impl& inP,
                          const FETArray<char> wholeHalfedgeP, const ArrayInt& i03,
                          const ArrayInt& vP2R, FETArrayView<const int> faceP2R,
                          bool forward)
    {
        ZoneScoped;
        for_each_n(
            autoPolicy(inP._halfedge.size()), countAt(0), inP._halfedge.size(),
            DuplicateHalfedges({outR._halfedge, halfedgeRef, facePtrR, wholeHalfedgeP, inP._halfedge, i03, vP2R, faceP2R, forward}));
    }

    /// <summary>
    /// 并行仿函数：把输出三角形的引用映射回原始 P 或 Q 的三角形引用。
    /// </summary>
    struct MapTriRef
    {
        FETArrayView<const TriRef> triRefP;
        FETArrayView<const TriRef> triRefQ;
        const int                offsetQ;

        /// <summary>
        /// 就地重映射一个三角形引用；Q 的引用需加上网格 ID 偏移。
        /// </summary>
        /// <param name="triRef">待重映射的三角形引用。</param>
        void operator()(TriRef& triRef)
        {
            const int  tri = triRef.tri;
            const bool PQ  = triRef.meshID == 0;
            triRef         = PQ ? triRefP[tri] : triRefQ[tri];
            if (!PQ)
                triRef.meshID += offsetQ;
        }
    };

    /// <summary>
    /// 更新输出流形的网格引用关系，合并 P、Q 的网格 ID 变换。
    /// </summary>
    /// <param name="outR">输出流形。</param>
    /// <param name="inP">输入流形 P。</param>
    /// <param name="inQ">输入流形 Q。</param>
    /// <param name="invertQ">是否翻转 Q 的背面标记（差集运算）。</param>
    void UpdateReference(FEManifold::Impl& outR, const FEManifold::Impl& inP, const FEManifold::Impl& inQ, bool invertQ)
    {
        const int offsetQ = FEManifold::Impl::_meshIDCounter;
        for_each_n(
            autoPolicy(outR.NumTri(), (size_t)1e5), outR._meshRelation.triRef.begin(),
            outR.NumTri(),
            MapTriRef({inP._meshRelation.triRef, inQ._meshRelation.triRef, offsetQ}));

        for (const auto& pair : inP._meshRelation.meshIDtransform)
        {
            outR._meshRelation.meshIDtransform[pair.first] = pair.second;
        }
        for (const auto& pair : inQ._meshRelation.meshIDtransform)
        {
            outR._meshRelation.meshIDtransform[pair.first + offsetQ] = pair.second;
            outR._meshRelation.meshIDtransform[pair.first + offsetQ].backSide ^= invertQ;
        }
    }

    /// <summary>
    /// 并行仿函数：计算输出三角形各顶点相对于其原始三角形的重心坐标。
    /// </summary>
    struct BarycentricTri
    {
        FETArrayView<vec3>           _uvw;
        FETArrayView<const TriRef>   _ref;
        FETArrayView<const vec3>     _vertPosP;
        FETArrayView<const vec3>     _vertPosQ;
        FETArrayView<const vec3>     _vertPosR;
        FETArrayView<const Halfedge> _halfedgeP;
        FETArrayView<const Halfedge> _halfedgeQ;
        FETArrayView<const Halfedge> _halfedgeR;
        const double               epsilon;

        /// <summary>
        /// 计算第 tri 个输出三角形的三个顶点的重心坐标。
        /// </summary>
        /// <param name="tri">输出三角形索引。</param>
        void operator()(const int tri)
        {
            const TriRef refPQ = _ref[tri];
            if (_halfedgeR[3 * tri]._startVert < 0)
                return;

            const int   triPQ    = refPQ.tri;
            const bool  PQ       = refPQ.meshID == 0;
            const auto& vertPos  = PQ ? _vertPosP : _vertPosQ;
            const auto& halfedge = PQ ? _halfedgeP : _halfedgeQ;

            mat3d triPos;
            for (const int j : {0, 1, 2})
                triPos[j] = vertPos[halfedge[3 * triPQ + j]._startVert];

            for (const int i : {0, 1, 2})
            {
                const int vert    = _halfedgeR[3 * tri + i]._startVert;
                _uvw[3 * tri + i] = GetBarycentric(_vertPosR[vert], triPos, epsilon);
            }
        }
    };

    /// <summary>
    /// 根据重心坐标插值原始顶点属性，为输出流形创建顶点属性数据。
    /// </summary>
    /// <param name="outR">输出流形，函数会填充其属性数据。</param>
    /// <param name="inP">输入流形 P。</param>
    /// <param name="inQ">输入流形 Q。</param>
    void CreateProperties(FEManifold::Impl& outR, const FEManifold::Impl& inP, const FEManifold::Impl& inQ)
    {
        using Entry   = std::pair<ivec3, int>;
        using Entrys  = std::vector<Entry>;
        using Entry2s = std::vector<Entrys>;
        using ints    = std::vector<int>;

        ZoneScoped;
        const int numPropP         = (int)inP.NumProp();
        const int numPropQ         = (int)inQ.NumProp();
        const int numProp          = (int)std::max(numPropP, numPropQ);
        outR._meshRelation.numProp = numProp;
        if (numProp == 0)
            return;

        const int numTri = (int)outR.NumTri();
        outR._meshRelation.triProperties.resize(numTri);

        FETArray<vec3> bary(outR._halfedge.size());
        for_each_n(autoPolicy(numTri, (size_t)1e4), countAt(0), numTri,
                   BarycentricTri({bary, outR._meshRelation.triRef, inP._vertPos,
                                   inQ._vertPos, outR._vertPos, inP._halfedge,
                                   inQ._halfedge, outR._halfedge, outR._epsilon}));

        int     idMissProp = (int)outR.NumVert();
        Entry2s propIdx(outR.NumVert() + 1);
        ints    propMissIdx[2];
        propMissIdx[0].resize(inQ.NumPropVert(), -1);
        propMissIdx[1].resize(inP.NumPropVert(), -1);

        outR._meshRelation.properties.reserve(outR.NumVert() * numProp);
        int idx = 0;

        for (int tri = 0; tri < numTri; ++tri)
        {
            // 跳过已塌缩的三角形
            if (outR._halfedge[3 * tri]._startVert < 0)
                continue;

            const TriRef ref        = outR._meshRelation.triRef[tri];
            const bool   PQ         = ref.meshID == 0;
            const int    oldNumProp = PQ ? numPropP : numPropQ;
            const auto&  properties = PQ ? inP._meshRelation.properties : inQ._meshRelation.properties;
            const ivec3& triProp    = oldNumProp == 0 ? ivec3(-1)
                                      : PQ            ? inP._meshRelation.triProperties[ref.tri]
                                                      : inQ._meshRelation.triProperties[ref.tri];

            for (const int i : {0, 1, 2})
            {
                const int   vert = outR._halfedge[3 * tri + i]._startVert;
                const vec3& _uvw = bary[3 * tri + i];

                ivec4 key(PQ, idMissProp, -1, -1);
                if (oldNumProp > 0)
                {
                    int edge = -2;
                    for (const int j : {0, 1, 2})
                    {
                        if (_uvw[j] == 1)
                        {
                            // 在被保留的顶点上，propVert 也必须匹配
                            key[2] = triProp[j];
                            edge   = -1;
                            break;
                        }
                        if (_uvw[j] == 0)
                            edge = j;
                    }
                    if (edge >= 0)
                    {
                        // 在边上，两个 propVert 都必须匹配
                        const int p0 = triProp[next3(edge)];
                        const int p1 = triProp[prev3(edge)];
                        key[1]       = vert;
                        key[2]       = std::min(p0, p1);
                        key[3]       = std::max(p0, p1);
                    }
                    else if (edge == -2)
                    {
                        key[1] = vert;
                    }
                }

                if (key.y == idMissProp && key.z >= 0)
                {
                    // 只有 key.x/key.z 有意义
                    auto& entry = propMissIdx[key.x][key.z];
                    if (entry >= 0)
                    {
                        outR._meshRelation.triProperties[tri][i] = entry;
                        continue;
                    }
                    entry = idx;
                }
                else
                {
                    auto& bin    = propIdx[key.y];
                    bool  bFound = false;
                    for (const auto& b : bin)
                    {
                        if (b.first == ivec3(key.x, key.z, key.w))
                        {
                            bFound                                   = true;
                            outR._meshRelation.triProperties[tri][i] = b.second;
                            break;
                        }
                    }
                    if (bFound)
                        continue;
                    bin.push_back(std::make_pair(ivec3(key.x, key.z, key.w), idx));
                }

                outR._meshRelation.triProperties[tri][i] = idx++;
                for (int p = 0; p < numProp; ++p)
                {
                    if (p < oldNumProp)
                    {
                        vec3 oldProps;
                        for (const int j : {0, 1, 2})
                            oldProps[j] = properties[oldNumProp * triProp[j] + p];
                        outR._meshRelation.properties.push_back(glm::dot(_uvw, oldProps));
                    }
                    else
                    {
                        outR._meshRelation.properties.push_back(0);
                    }
                }
            }
        }
    }

    FEManifold::Impl FEBoolean3::Result(OpType op) const
    {
        DEBUG_ASSERT((_expandP > 0) == (op == OpType::Add), logicErr, "Result op type not compatible with constructor op type.");
        const int c1 = op == OpType::Intersect ? 0 : 1;
        const int c2 = op == OpType::Add ? 1 : 0;
        const int c3 = op == OpType::Intersect ? 1 : -1;

        if (_inP._status != FEManifold::Error::NoError)
        {
            auto _impl    = FEManifold::Impl();
            _impl._status = _inP._status;
            return _impl;
        }
        if (_inQ._status != FEManifold::Error::NoError)
        {
            auto _impl    = FEManifold::Impl();
            _impl._status = _inQ._status;
            return _impl;
        }

        if (_inP.IsEmpty())
        {
            if (!_inQ.IsEmpty() && op == OpType::Add)
            {
                return _inQ;
            }
            return FEManifold::Impl();
        }
        else if (_inQ.IsEmpty())
        {

            if (op == OpType::Intersect)
            {
                return FEManifold::Impl();
            }
            return _inP;
        }

        const bool invertQ = op == OpType::Subtract;

        // 依据运算类型把绕数转换为 _inclusion 值。
        ArrayInt i12(_x12.size());
        ArrayInt i21(_x21.size());
        ArrayInt i03(_w03.size());
        ArrayInt i30(_w30.size());

        transform(_x12.begin(), _x12.end(), i12.begin(), [c3](int v)
                  { return c3 * v; });
        transform(_x21.begin(), _x21.end(), i21.begin(), [c3](int v)
                  { return c3 * v; });
        transform(_w03.begin(), _w03.end(), i03.begin(), [c1, c3](int v)
                  { return c1 + c3 * v; });
        transform(_w30.begin(), _w30.end(), i30.begin(), [c2, c3](int v)
                  { return c2 + c3 * v; });

        ArrayInt vP2R(_inP.NumVert());
        exclusive_scan(i03.begin(), i03.end(), vP2R.begin(), 0, AbsSum());
        int       numVertR = AbsSum()(vP2R.back(), i03.back());
        const int nPv      = numVertR;

        ArrayInt vQ2R(_inQ.NumVert());
        exclusive_scan(i30.begin(), i30.end(), vQ2R.begin(), numVertR, AbsSum());
        numVertR      = AbsSum()(vQ2R.back(), i30.back());
        const int nQv = numVertR - nPv;

        ArrayInt v12R(_v12.size());
        if (_v12.size() > 0)
        {
            exclusive_scan(i12.begin(), i12.end(), v12R.begin(), numVertR, AbsSum());
            numVertR = AbsSum()(v12R.back(), i12.back());
        }
        const int n12 = numVertR - nPv - nQv;

        ArrayInt v21R(_v21.size());
        if (_v21.size() > 0)
        {
            exclusive_scan(i21.begin(), i21.end(), v21R.begin(), numVertR, AbsSum());
            numVertR = AbsSum()(v21R.back(), i21.back());
        }
        const int n21 = numVertR - nPv - nQv - n12;
        (void*)&n21;
        // 创建输出 FEManifold
        FEManifold::Impl outR;

        if (numVertR == 0)
            return outR;

        outR._epsilon   = std::max(_inP._epsilon, _inQ._epsilon);
        outR._tolerance = std::max(_inP._tolerance, _inQ._tolerance);

        outR._vertPos.resize(numVertR);
        // 添加 _vertices，对不在 [-1, 1] 内的 _inclusion 数值进行复制。
        // 来自 P 和 Q 的保留 _vertices：
        for_each_n(autoPolicy(_inP.NumVert(), (size_t)1e4), countAt(0), _inP.NumVert(),
                   DuplicateVerts({outR._vertPos, i03, vP2R, _inP._vertPos}));
        for_each_n(autoPolicy(_inQ.NumVert(), (size_t)1e4), countAt(0), _inQ.NumVert(),
                   DuplicateVerts({outR._vertPos, i30, vQ2R, _inQ._vertPos}));
        // 由交点新建的 _vertices：
        for_each_n(autoPolicy(i12.size(), (size_t)1e4), countAt(0), i12.size(),
                   DuplicateVerts({outR._vertPos, i12, v12R, _v12}));
        for_each_n(autoPolicy(i21.size(), (size_t)1e4), countAt(0), i21.size(),
                   DuplicateVerts({outR._vertPos, i21, v21R, _v21}));

        PRINT(nPv << " verts from inP");
        PRINT(nQv << " verts from inQ");
        PRINT(n12 << " new verts from edgesP -> facesQ");
        PRINT(n21 << " new verts from facesP -> edgesQ");

        // 由三角形交点构建新的多边形 _faces。此时
        // 计算从并行切换为串行。

        // 第 3 层

        // 该 key 是 P 或 Q 的正向半边索引，仅包含相交的
        // 边。
        std::map<int, std::vector<EdgePos>> edgesP, edgesQ;
        // 该 key 是 <P, Q> 的面索引
        std::map<std::pair<int, int>, std::vector<EdgePos>> edgesNew;

        AddNewEdgeVerts(edgesP, edgesNew, _p1q2, i12, v12R, _inP._halfedge, true);
        AddNewEdgeVerts(edgesQ, edgesNew, _p2q1, i21, v21R, _inQ._halfedge, false);

        v12R.clear();
        v21R.clear();

        // 第 4 层
        ArrayInt faceEdge;
        ArrayInt facePQ2R;
        std::tie(faceEdge, facePQ2R) =
            SizeOutput(outR, _inP, _inQ, i03, i30, i12, i21, _p1q2, _p2q1, invertQ);

        i12.clear();
        i21.clear();

        // 每向某个面添加一条半边就递增一次，以便下一条
        // 知道该插入到何处。
        ArrayInt facePtrR = faceEdge;
        // 相交的 _halfedges 被标记为 false。
        FETArray<char> wholeHalfedgeP(_inP._halfedge.size(), true);
        FETArray<char> wholeHalfedgeQ(_inQ._halfedge.size(), true);
        // halfedgeRef 保存的数据将在 _faces 被三角化后
        // 成为 triRef。
        FETArray<TriRef> halfedgeRef(2 * outR.NumEdge());

        AppendPartialEdges(outR, wholeHalfedgeP, facePtrR, edgesP, halfedgeRef, _inP,
                           i03, vP2R, facePQ2R.begin(), true);
        AppendPartialEdges(outR, wholeHalfedgeQ, facePtrR, edgesQ, halfedgeRef, _inQ,
                           i30, vQ2R, facePQ2R.begin() + _inP.NumTri(), false);

        edgesP.clear();
        edgesQ.clear();

        AppendNewEdges(outR, facePtrR, edgesNew, halfedgeRef, facePQ2R, (int)_inP.NumTri());

        edgesNew.clear();

        AppendWholeEdges(outR, facePtrR, halfedgeRef, _inP, wholeHalfedgeP, i03, vP2R,
                         facePQ2R.cview(0, _inP.NumTri()), true);
        AppendWholeEdges(outR, facePtrR, halfedgeRef, _inQ, wholeHalfedgeQ, i30, vQ2R,
                         facePQ2R.cview(_inP.NumTri(), _inQ.NumTri()), false);

        wholeHalfedgeP.clear();
        wholeHalfedgeQ.clear();
        facePtrR.clear();
        facePQ2R.clear();
        i03.clear();
        i30.clear();
        vP2R.clear();
        vQ2R.clear();

        // 第 6 层

        if (ManifoldParams().intermediateChecks)
        {
            DEBUG_ASSERT(outR.IsManifold(), logicErr, "polygon mesh is not manifold!");
        }
        outR.Face2Tri(faceEdge, halfedgeRef);
        halfedgeRef.clear();
        faceEdge.clear();

        if (ManifoldParams().intermediateChecks)
        {
            DEBUG_ASSERT(outR.IsManifold(), logicErr, "triangulated mesh is not manifold!");
        }
        CreateProperties(outR, _inP, _inQ);

        UpdateReference(outR, _inP, _inQ, invertQ);

        outR.SimplifyTopology();
        outR.RemoveUnreferencedVerts();

        if (ManifoldParams().intermediateChecks)
        {
            DEBUG_ASSERT(outR.Is2Manifold(), logicErr, "simplified mesh is not 2-manifold!");
        }

        outR.Finish();
        outR.IncrementMeshIDs();

        return outR;
    }

}

namespace   FE
{
    using ArrayInt   = FETArray<int>;
    using ArrayIVec3 = FETArray<ivec3>;

    /// <summary>
    /// 通过计算切线来构造输入网格的平滑版本：未指定锐化边的顶点都会得到平滑后的切线。
    /// </summary>
    /// <param name="meshGL">输入的 MeshGL。若其中已包含切线，应改用普通构造函数。</param>
    /// <param name="sharpenedEdges">可选的锐化边列表，每项指定一条边的平滑度（0 到 1）：
    /// 0 表示完全尖锐的折痕，1 表示默认的平滑效果；未指明的边默认为 1。
    /// 边的索引为 3 * 三角形索引 + [0,1,2]，分别对应 triVert 0-1、1-2、2-0 之间的边。</param>
    /// <returns>平滑后的流形。</returns>
    /// <remarks>
    /// 相邻锐化边的平滑度需要彼此协调：若多条锐化边在同一个顶点相交，它们的平滑度
    /// 会被调整为平均值，以保证折痕的连续性。若某条锐化边所在的顶点只有一个，
    /// 该边无法形成折痕，因此会被忽略以避免平滑失效。
    /// 本方法不会对网格进行细分；若需要更高分辨率的平滑结果，可再调用 Refine()。
    /// 当输入已经带有切线时，此方法会抛出 InvalidOperationException。
    /// </remarks>
    /// <exception cref="InvalidOperationException">输入已包含切线时抛出，此时应使用普通构造函数。</exception>
    FEManifold FEManifold::Smooth(const MeshGL& meshGL, const std::vector<Smoothness>& sharpenedEdges)
    {
        DEBUG_ASSERT(meshGL.halfedgeTangent.empty(), std::runtime_error,
                     "when supplying tangents, the normal constructor should be used "
                     "rather than Smooth().");

        std::shared_ptr<Impl> _impl = std::make_shared<Impl>(meshGL);
        _impl->CreateTangents(_impl->UpdateSharpenedEdges(sharpenedEdges));
        return FEManifold(_impl);
    }

    /// <summary>
    /// 通过计算切线来构造输入网格的平滑版本（MeshGL64 版本）。
    /// </summary>
    /// <param name="meshGL64">输入的 MeshGL64。若其中已包含切线，应改用普通构造函数。</param>
    /// <param name="sharpenedEdges">可选的锐化边列表，含义与 MeshGL 版本相同。</param>
    /// <returns>平滑后的流形。</returns>
    FEManifold FEManifold::Smooth(const MeshGL64& meshGL64, const std::vector<Smoothness>& sharpenedEdges)
    {
        DEBUG_ASSERT(meshGL64.halfedgeTangent.empty(), std::runtime_error,
                     "when supplying tangents, the normal constructor should be used "
                     "rather than Smooth().");

        std::shared_ptr<Impl> _impl = std::make_shared<Impl>(meshGL64);
        _impl->CreateTangents(_impl->UpdateSharpenedEdges(sharpenedEdges));
        return FEManifold(_impl);
    }

    /// <summary>
    /// 构造一个四面体流形。
    /// </summary>
    /// <returns>四面体流形。</returns>
    FEManifold FEManifold::Tetrahedron()
    {
        return FEManifold(std::make_shared<Impl>(Impl::Shape::Tetrahedron));
    }

    /// <summary>
    /// 构造一个长方体流形。
    /// </summary>
    /// <param name="size">长方体在 x、y、z 三个轴上的尺寸。</param>
    /// <param name="center">为 true 时以原点为中心，否则以原点为一个角。</param>
    /// <returns>长方体流形；尺寸非法时返回 Invalid()。</returns>
    FEManifold FEManifold::Cube(vec3 size, bool center)
    {
        if (size.x < 0.0 || size.y < 0.0 || size.z < 0.0 || glm::length(size) == 0.)
        {
            return Invalid();
        }
        mat3x4 m(mat3d({{size.x, 0.0, 0.0}, {0.0, size.y, 0.0}, {0.0, 0.0, size.z}}));
        m[3] = center ? (-size / 2.0) : vec3(0.0);
        return FEManifold(std::make_shared<Impl>(FEManifold::Impl::Shape::Cube, m));
    }

    /// <summary>
    /// 构造一个圆柱、圆台或圆锥流形。
    /// </summary>
    /// <param name="height">高度。</param>
    /// <param name="radiusLow">底面半径，必须为正。</param>
    /// <param name="radiusHigh">顶面半径，为负时取与底面相同。</param>
    /// <param name="circularSegments">圆周分段数，不大于 2 时按质量参数自动选择。</param>
    /// <param name="center">为 true 时沿 z 轴居中。</param>
    /// <returns>回转体流形；参数非法时返回 Invalid()。</returns>
    FEManifold FEManifold::Cylinder(double height, double radiusLow, double radiusHigh, int circularSegments, bool center)
    {
        if (height <= 0.0 || radiusLow <= 0.0)
        {
            return Invalid();
        }
        const double scale  = radiusHigh >= 0.0 ? radiusHigh / radiusLow : 1.0;
        const double radius = fmax(radiusLow, radiusHigh);
        const int    n      = circularSegments > 2 ? circularSegments : Quality::getCircularSegments(radius);

        SimplePolygon circle(n);
        const double  dPhi = 360.0 / n;
        for (int i = 0; i < n; ++i)
        {
            circle[i] = {radiusLow * cosd(dPhi * i), radiusLow * sind(dPhi * i)};
        }

        FEManifold cylinder = FEManifold::Extrude({circle}, height, 0, 0.0, vec2(scale));
        if (center)
            cylinder = cylinder.Translate(vec3(0.0, 0.0, -height / 2.0)).AsOriginal();
        return cylinder;
    }

    /// <summary>
    /// 通过细分八面体构造一个球体流形。
    /// </summary>
    /// <param name="radius">球半径，必须为正。</param>
    /// <param name="circularSegments">圆周分段数，不大于 0 时按质量参数自动选择。</param>
    /// <returns>球体流形；半径非法时返回 Invalid()。</returns>
    FEManifold FEManifold::Sphere(double radius, int circularSegments)
    {
        if (radius <= 0.0)
        {
            return Invalid();
        }
        int  n      = circularSegments > 0 ? (circularSegments + 3) / 4 : Quality::getCircularSegments(radius) / 4;
        auto _pImpl = std::make_shared<Impl>(Impl::Shape::Octahedron);
        _pImpl->Subdivide([n](vec3, vec4, vec4)
                          { return n - 1; });
        for_each_n(autoPolicy(_pImpl->NumVert(), (size_t)1e5), _pImpl->_vertPos.begin(), _pImpl->NumVert(), [radius](vec3& v)
                   {
            v = glm::cos(kHalfPi * (1.0 - v));
            v = radius * glm::normalize(v);
            if (std::isnan(v.x)) v = vec3(0.0); });
        _pImpl->Finish();
        // 忽略前面的八面体。
        _pImpl->InitializeOriginal();
        return FEManifold(_pImpl);
    }

    /// <summary>
    /// 将二维多边形截面沿 z 轴挤出为三维流形。
    /// </summary>
    /// <param name="crossSection">截面多边形集合，允许包含孔洞。</param>
    /// <param name="height">挤出高度，必须为正。</param>
    /// <param name="nDivisions">沿高度方向的分段数。</param>
    /// <param name="twistDegrees">顶面相对于底面的扭转角度。</param>
    /// <param name="scaleTop">顶面相对于底面的缩放；两个分量都为 0 时生成锥体。</param>
    /// <returns>挤出得到的流形；输入非法时返回 Invalid()。</returns>
    FEManifold FEManifold::Extrude(const Polygons& crossSection, double height, int nDivisions, double twistDegrees, vec2 scaleTop)
    {
        ZoneScoped;
        if (crossSection.size() == 0 || height <= 0.0)
        {
            return Invalid();
        }

        scaleTop.x = std::max(scaleTop.x, 0.0);
        scaleTop.y = std::max(scaleTop.y, 0.0);

        auto _pImpl = std::make_shared<Impl>();
        ++nDivisions;
        auto&       vertPos = _pImpl->_vertPos;
        ArrayIVec3  triVertsDH;
        auto&       triVerts      = triVertsDH;
        int         nCrossSection = 0;
        bool        isCone        = scaleTop.x == 0.0 && scaleTop.y == 0.0;
        size_t      idx0          = 0;
        PolygonsIdx polygonsIndexed;
        for (auto& poly : crossSection)
        {
            nCrossSection += (int)poly.size();
            SimplePolygonIdx simpleIndexed;
            for (const vec2& polyVert : poly)
            {
                vertPos.push_back({polyVert.x, polyVert.y, 0.0});
                simpleIndexed.push_back({polyVert, static_cast<int>(idx0++)});
            }
            polygonsIndexed.push_back(simpleIndexed);
        }
        for (int i = 1; i < nDivisions + 1; ++i)
        {
            double alpha = i / double(nDivisions);
            double phi   = alpha * twistDegrees;
            vec2   scale = glm::mix(vec2(1.0), scaleTop, alpha);
            mat2   rotation({cosd(phi), sind(phi)}, {-sind(phi), cosd(phi)});
            mat2   transform = mat2({scale.x, 0.0}, {0.0, scale.y}) * rotation;
            size_t j         = 0;
            size_t idx       = 0;
            for (const auto& poly : crossSection)
            {
                for (size_t vert = 0; vert < poly.size(); ++vert)
                {
                    size_t offset   = idx + nCrossSection * i;
                    size_t thisVert = vert + offset;
                    size_t lastVert = (vert == 0 ? poly.size() : vert) - 1 + offset;
                    if (i == nDivisions && isCone)
                    {
                        triVerts.push_back(ivec3(nCrossSection * i + int(j),
                                                 (int)(lastVert - nCrossSection),
                                                 (int)(thisVert - nCrossSection)));
                    }
                    else
                    {
                        vec2 pos = transform * poly[vert];
                        vertPos.push_back({pos.x, pos.y, height * alpha});
                        triVerts.push_back(ivec3((int)thisVert, (int)lastVert, (int)(thisVert - nCrossSection)));
                        triVerts.push_back(ivec3((int)lastVert, (int)(lastVert - nCrossSection), (int)(thisVert - nCrossSection)));
                    }
                }
                ++j;
                idx += poly.size();
            }
        }
        if (isCone)
            for (size_t j = 0; j < crossSection.size(); ++j) // 为亏格复制顶点
                vertPos.push_back({0.0, 0.0, height});
        ArrayIVec3 top = TriangulateIdx(polygonsIndexed, 1e-8);
        for (const ivec3& tri : top)
        {
            triVerts.push_back({tri[0], tri[2], tri[1]});
            if (!isCone)
                triVerts.push_back(tri + nCrossSection * nDivisions);
        }

        _pImpl->CreateHalfedges(triVertsDH);
        _pImpl->Finish();
        _pImpl->InitializeOriginal();
        _pImpl->CreateFaces();
        return FEManifold(_pImpl);
    }

    /// <summary>
    /// 将截面绕 y 轴旋转生成回转体流形。
    /// </summary>
    /// <param name="crossSection">截面多边形集合，x 小于 0 的部分会被裁剪。</param>
    /// <param name="circularSegments">旋转方向的分段数，不大于 2 时自动选择。</param>
    /// <param name="revolveDegrees">旋转角度，超过 360 度时按 360 度处理。</param>
    /// <returns>回转体流形；输入为空时返回 Invalid()。</returns>
    FEManifold FEManifold::Revolve(const Polygons& crossSection, int circularSegments, double revolveDegrees)
    {
        ZoneScoped;

        Polygons polygons;
        double   radius = 0;
        for (const SimplePolygon& poly : crossSection)
        {
            size_t i = 0;
            while (i < poly.size() && poly[i].x < 0)
            {
                ++i;
            }
            if (i == poly.size())
            {
                continue;
            }
            polygons.push_back({});
            const size_t start = i;
            do
            {
                if (poly[i].x >= 0)
                {
                    polygons.back().push_back(poly[i]);
                    radius = std::max(radius, poly[i].x);
                }
                const size_t next = i + 1 == poly.size() ? 0 : i + 1;
                if ((poly[next].x < 0) != (poly[i].x < 0))
                {
                    const double y = poly[next].y + poly[next].x *
                                                        (poly[i].y - poly[next].y) /
                                                        (poly[i].x - poly[next].x);
                    polygons.back().push_back({0, y});
                }
                i = next;
            } while (i != start);
        }

        if (polygons.empty())
        {
            return Invalid();
        }

        if (revolveDegrees > 360.0)
        {
            revolveDegrees = 360.0;
        }
        const bool isFullRevolution = revolveDegrees == 360.0;

        const int nDivisions =
            circularSegments > 2
                ? circularSegments
                : Quality::getCircularSegments(radius) * int(revolveDegrees / 360);

        auto       _pImpl  = std::make_shared<Impl>();
        auto&      vertPos = _pImpl->_vertPos;
        ArrayIVec3 triVertsDH;
        auto&      triVerts = triVertsDH;

        std::vector<int> startPoses;
        std::vector<int> endPoses;

        const double dPhi = revolveDegrees / nDivisions;
        // 若非完整旋转，则首、尾切片需要区分。
        const int nSlices = isFullRevolution ? nDivisions : nDivisions + 1;

        for (const auto& poly : polygons)
        {
            std::size_t nPosVerts         = 0;
            std::size_t nRevolveAxisVerts = 0;
            for (auto& pt : poly)
            {
                if (pt.x > 0)
                {
                    nPosVerts++;
                }
                else
                {
                    nRevolveAxisVerts++;
                }
            }

            for (size_t polyVert = 0; polyVert < poly.size(); ++polyVert)
            {
                const size_t startPosIndex = vertPos.size();

                if (!isFullRevolution)
                    startPoses.push_back((int)startPosIndex);

                const vec2 currPolyVertex = poly[polyVert];
                const vec2 prevPolyVertex =
                    poly[polyVert == 0 ? poly.size() - 1 : polyVert - 1];

                const int prevStartPosIndex =
                    (int)startPosIndex +
                    (polyVert == 0 ? (int)nRevolveAxisVerts + (nSlices * (int)nPosVerts) : 0) +
                    (prevPolyVertex.x == 0.0 ? -1 : -nSlices);

                for (int slice = 0; slice < nSlices; ++slice)
                {
                    const double phi = slice * dPhi;
                    if (slice == 0 || currPolyVertex.x > 0)
                    {
                        vertPos.push_back({currPolyVertex.x * cosd(phi), currPolyVertex.x * sind(phi), currPolyVertex.y});
                    }

                    if (isFullRevolution || slice > 0)
                    {
                        const int lastSlice = (slice == 0 ? nDivisions : slice) - 1;
                        if (currPolyVertex.x > 0.0)
                        {
                            triVerts.push_back(ivec3(
                                (int)(startPosIndex + slice), (int)(startPosIndex + lastSlice),
                                // 若位于旋转轴上，则“复用”第一个切片的顶点
                                (prevPolyVertex.x == 0.0 ? prevStartPosIndex
                                                         : prevStartPosIndex + lastSlice)));
                        }

                        if (prevPolyVertex.x > 0.0)
                        {
                            triVerts.push_back(
                                ivec3(prevStartPosIndex + lastSlice, prevStartPosIndex + slice, (currPolyVertex.x == 0.0 ? (int)startPosIndex : (int)startPosIndex + slice)));
                        }
                    }
                }
                if (!isFullRevolution)
                    endPoses.push_back((int)vertPos.size() - 1);
            }
        }

        // 若非完整旋转，则添加前端与后端的三角形。
        if (!isFullRevolution)
        {
            ArrayIVec3 frontTriangles = Triangulate(polygons, _pImpl->_epsilon);
            for (auto& t : frontTriangles)
            {
                triVerts.push_back({startPoses[t.x], startPoses[t.y], startPoses[t.z]});
            }

            for (auto& t : frontTriangles)
            {
                triVerts.push_back({endPoses[t.z], endPoses[t.y], endPoses[t.x]});
            }
        }

        _pImpl->CreateHalfedges(triVertsDH);
        _pImpl->Finish();
        _pImpl->InitializeOriginal();
        _pImpl->CreateFaces();
        return FEManifold(_pImpl);
    }

    /// <summary>
    /// 将多个流形组合成一个流形：各部分保持独立，不执行布尔运算。
    /// </summary>
    /// <param name="manifolds">待组合的流形列表。</param>
    /// <returns>组合后的流形。</returns>
    FEManifold FEManifold::Compose(const std::vector<FEManifold>& manifolds)
    {
        std::vector<std::shared_ptr<FECsgLeafNode>> children;
        for (const auto& manifold : manifolds)
        {
            children.push_back(manifold.pNode_->ToLeafNode());
        }
        return FEManifold(FECsgLeafNode::Compose(children));
    }

    /// <summary>
    /// 按连通分量将当前流形分解为多个独立的流形。
    /// </summary>
    /// <returns>各连通分量对应的流形列表。</returns>
    std::vector<FEManifold> FEManifold::Decompose() const
    {
        ZoneScoped;
        UnionFind<> uf((int)NumVert());
        // Graph graph;
        auto _pImpl = GetCsgLeafNode().GetImpl();
        for (const Halfedge& halfedge : _pImpl->_halfedge)
        {
            if (halfedge.isForward())
                uf.unionXY(halfedge._startVert, halfedge._endVert);
        }
        std::vector<int> componentIndices;
        const int        numComponents = uf.connectedComponents(componentIndices);

        if (numComponents == 1)
        {
            std::vector<FEManifold> meshes(1);
            meshes[0] = *this;
            return meshes;
        }
        ArrayInt vertLabel(componentIndices);

        const size_t          numVert = NumVert();
        std::vector<FEManifold> meshes;
        for (int i = 0; i < numComponents; ++i)
        {
            auto _impl = std::make_shared<Impl>();
            // 继承原始对象的精度
            _impl->_epsilon   = _pImpl->_epsilon;
            _impl->_tolerance = _pImpl->_tolerance;

            ArrayInt vertNew2Old(numVert);
            auto     nVert = copy_if(countAt(0), countAt(numVert), vertNew2Old.begin(), [i, &vertLabel](int v)
                                     { return vertLabel[v] == i; }) -
                         vertNew2Old.begin();
            _impl->_vertPos.resize(nVert);
            vertNew2Old.resize(nVert);
            gather(vertNew2Old.begin(), vertNew2Old.end(), _pImpl->_vertPos.begin(),
                   _impl->_vertPos.begin());

            ArrayInt    faceNew2Old(NumTri());
            const auto& halfedge = _pImpl->_halfedge;

            const auto nFace = copy_if(countAt(0_uz), countAt(NumTri()), faceNew2Old.begin(),
                                       [i, &vertLabel, &halfedge](int face)
                                       {
                                           return vertLabel[halfedge[3 * face]._startVert] == i;
                                       }) -
                               faceNew2Old.begin();

            if (nFace == 0)
                continue;
            faceNew2Old.resize(nFace);

            _impl->GatherFaces(*_pImpl, faceNew2Old);
            _impl->ReindexVerts(vertNew2Old, _pImpl->NumVert());
            _impl->Finish();

            meshes.push_back(FEManifold(_impl));
        }
        return meshes;
    }
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////
// edge_op.cpp
////////////////////////////////////////////////////////////////////////////////////////////////////////////

namespace   FE
{
    /// <summary>
    /// 返回包含给定半边的三角形的三条半边索引。
    /// </summary>
    /// <param name="edge">三角形内的任一条半边索引。</param>
    /// <returns>该三角形的三条半边索引。</returns>
    ivec3 TriOf(int edge)
    {
        ivec3 triEdge;
        triEdge[0] = edge;
        triEdge[1] = NextHalfedge(triEdge[0]);
        triEdge[2] = NextHalfedge(triEdge[1]);
        return triEdge;
    }

    /// <summary>
    /// 判断三角形中 0-1 边是否为最长边。
    /// </summary>
    /// <param name="v0">第一个顶点。</param>
    /// <param name="v1">第二个顶点。</param>
    /// <param name="v2">第三个顶点。</param>
    /// <returns>0-1 边严格长于另外两条边时返回 true。</returns>
    bool Is01Longest(vec2 v0, vec2 v1, vec2 v2)
    {
        const vec2 e[3] = {v1 - v0, v2 - v1, v0 - v2};
        double     l[3];
        for (int i : {0, 1, 2})
            l[i] = glm::dot(e[i], e[i]);
        return l[0] > l[1] && l[0] > l[2];
    }

    /// <summary>
    /// 判断排序后的半边数组中相邻两条半边是否重复。
    /// </summary>
    struct DuplicateEdge
    {
        const Halfedge* sortedHalfedge;

        /// <summary>
        /// 比较第 edge 条与第 edge+1 条半边是否具有相同的起点与终点。
        /// </summary>
        /// <param name="edge">排序后半边数组中的索引。</param>
        /// <returns>两条半边重复时返回 true。</returns>
        bool operator()(int edge)
        {
            const Halfedge& halfedge     = sortedHalfedge[edge];
            const Halfedge& nextHalfedge = sortedHalfedge[edge + 1];
            return halfedge._startVert == nextHalfedge._startVert &&
                   halfedge._endVert == nextHalfedge._endVert;
        }
    };

    /// <summary>
    /// 判断半边是否短于容差：未配对或两个端点距离小于容差。
    /// </summary>
    struct ShortEdge
    {
        FETArrayView<const Halfedge> halfedge;
        FETArrayView<const vec3>     vertPos;
        const double               tolerance;

        /// <summary>
        /// 判断第 edge 条半边是否为需要塌缩的短边。
        /// </summary>
        /// <param name="edge">半边索引。</param>
        /// <returns>该半边短于容差时返回 true。</returns>
        bool operator()(int edge) const
        {
            if (halfedge[edge]._pairedHalfedge < 0)
                return false;
            // 标记短边
            const vec3 delta =
                vertPos[halfedge[edge]._endVert] - vertPos[halfedge[edge]._startVert];
            return glm::dot(delta, delta) < tolerance * tolerance;
        }
    };

    /// <summary>
    /// 判断半边是否为冗余边：其起点周围仅由两个原始三角形构成。
    /// </summary>
    struct FlagEdge
    {
        FETArrayView<const Halfedge> halfedge;
        FETArrayView<const TriRef>   triRef;

        /// <summary>
        /// 判断第 edge 条半边是否为可塌缩的冗余边。
        /// </summary>
        /// <param name="edge">半边索引。</param>
        /// <returns>该边为冗余边时返回 true。</returns>
        bool operator()(int edge) const
        {
            if (halfedge[edge]._pairedHalfedge < 0)
                return false;
            // 标记冗余边，即其 _startVert 周围仅由
            // 两个原始三角形包围。
            const TriRef ref0    = triRef[edge / 3];
            int          current = NextHalfedge(halfedge[edge]._pairedHalfedge);
            const TriRef ref1    = triRef[current / 3];
            while (current != edge)
            {
                current           = NextHalfedge(halfedge[current]._pairedHalfedge);
                int          tri  = current / 3;
                const TriRef _ref = triRef[tri];
                if (!_ref.SameFace(ref0) && !_ref.SameFace(ref1))
                    return false;
            }
            return true;
        }
    };

    /// <summary>
    /// 判断退化三角形的长边是否可交换，以改善三角化质量。
    /// </summary>
    struct SwappableEdge
    {
        FETArrayView<const Halfedge> halfedge;
        FETArrayView<const vec3>     vertPos;
        FETArrayView<const vec3>     triNormal;
        const double               tolerance;

        /// <summary>
        /// 判断第 edge 条半边是否为可交换的长边。
        /// </summary>
        /// <param name="edge">半边索引。</param>
        /// <returns>该边可交换时返回 true。</returns>
        bool operator()(int edge) const
        {
            if (halfedge[edge]._pairedHalfedge < 0)
                return false;

            int    tri        = edge / 3;
            ivec3  triEdge    = TriOf(edge);
            mat2x3 projection = GetAxisAlignedProjection(triNormal[tri]);
            vec2   v[3];
            for (int i : {0, 1, 2})
                v[i] = projection * vertPos[halfedge[triEdge[i]]._startVert];
            if (isCCW(v[0], v[1], v[2], tolerance) > 0 || !Is01Longest(v[0], v[1], v[2]))
                return false;

            // 切换到相邻三角形的投影。
            edge       = halfedge[edge]._pairedHalfedge;
            tri        = edge / 3;
            triEdge    = TriOf(edge);
            projection = GetAxisAlignedProjection(triNormal[tri]);
            for (int i : {0, 1, 2})
                v[i] = projection * vertPos[halfedge[triEdge[i]]._startVert];
            return isCCW(v[0], v[1], v[2], tolerance) > 0 ||
                   Is01Longest(v[0], v[1], v[2]);
        }
    };

    /// <summary>
    /// 半边排序项：起点、终点与原始索引，按起点、终点升序排列。
    /// </summary>
    struct SortEntry
    {
        int    start;
        int    end;
        size_t index;
        /// <summary>
        /// 比较两个排序项：先比起点，再比终点。
        /// </summary>
        /// <param name="other">另一个排序项。</param>
        /// <returns>本项应排在 other 之前时返回 true。</returns>
        inline bool operator<(const SortEntry& other) const
        {
            return start == other.start ? end < other.end : start < other.start;
        }
    };

    /// <summary>
    /// 复制恰好足够的顶点，把偶流形转换为规范的
    /// 二维流形，并拆分非流形顶点以及三角形过多的边。
    /// </summary>
    void FEManifold::Impl::CleanupTopology()
    {
        if (!_halfedge.size())
            return;

        // 在三角化质量很差的情况下，可能产生被捏合的
        // 顶点。必须在塌边之前移除它们。
        SplitPinchedVerts();

        while (1)
        {
            ZoneScopedN("DedupeEdge");

            const size_t nbEdges    = _halfedge.size();
            size_t       numFlagged = 0;

            FETArray<SortEntry> entries;
            entries.reserve(nbEdges / 2);
            for (size_t i = 0; i < nbEdges; ++i)
            {
                if (_halfedge[i].isForward())
                {
                    entries.push_back({_halfedge[i]._startVert, _halfedge[i]._endVert, i});
                }
            }

            stable_sort(entries.begin(), entries.end());
            for (size_t i = 0; i < entries.size() - 1; ++i)
            {
                const int h0 = (int)entries[i].index;
                const int h1 = (int)entries[i + 1].index;
                if (_halfedge[h0]._startVert == _halfedge[h1]._startVert &&
                    _halfedge[h0]._endVert == _halfedge[h1]._endVert)
                {
                    DedupeEdge((int)entries[i].index);
                    numFlagged++;
                }
            }

            if (numFlagged == 0)
                break;
        }
    }

    /// <summary>
    /// 通过移除短于 _tolerance 的边，以及任意一条前驱边与它连接
    /// 相同两个面关系的边，来塌缩退化三角形。
    /// 它还会对退化三角形的长边执行边交换，不过
    /// 某些退化构型无法用这种方式移除。
    ///
    /// 在塌缩边之前，会检查网格中是否存在重复边（同一对三角形共享
    /// 同一条边的组合不止一组），这些重复边通过
    /// 复制一个顶点并添加两个三角形来移除。这些退化三角形
    /// 很可能在后续的简化中被再次塌缩。
    ///
    /// 注意，当塌缩某条边会导致非流形时，会以
    /// 移除把手或分离网格的方式复制 _vertices，
    /// 从而降低 Genus()。只有当塌缩到只剩一对三角形的网格被整体移除时，
    /// 它的值才会增大。
    ///
    /// 本步骤并不真正移除这些边，而只是把它们标记为
    /// 待移除，即将 vertPos 置为 NaN、halfedge 置为 {-1, -1, -1, -1}。
    /// </summary>
    void FEManifold::Impl::SimplifyTopology()
    {
        if (!_halfedge.size())
            return;

        CleanupTopology();

        if (!ManifoldParams().cleanupTriangles)
        {
            return;
        }

        const size_t    nbEdges    = _halfedge.size();
        auto            policy     = autoPolicy(nbEdges, (size_t)1e5);
        size_t          numFlagged = 0;
        FETArray<uint8_t> bFlags(nbEdges);

        std::vector<int> scratchBuffer;
        scratchBuffer.reserve(10);
        {
            ZoneScopedN("CollapseShortEdge");
            numFlagged = 0;
            ShortEdge se{_halfedge, _vertPos, _epsilon};
            for_each_n(policy, countAt(0_uz), nbEdges, [&](size_t i)
                       { bFlags[i] = se((int)i); });
            for (size_t i = 0; i < nbEdges; ++i)
            {
                if (bFlags[i])
                {
                    CollapseEdge(int(i), scratchBuffer);
                    scratchBuffer.resize(0);
                    numFlagged++;
                }
            }
        }

        {
            ZoneScopedN("CollapseFlaggedEdge");
            numFlagged = 0;
            FlagEdge se{_halfedge, _meshRelation.triRef};
            for_each_n(policy, countAt(0_uz), nbEdges, [&](size_t i)
                       { bFlags[i] = se((int)i); });
            for (size_t i = 0; i < nbEdges; ++i)
            {
                if (bFlags[i])
                {
                    CollapseEdge(int(i), scratchBuffer);
                    scratchBuffer.resize(0);
                    numFlagged++;
                }
            }
        }

        {
            ZoneScopedN("RecursiveEdgeSwap");
            numFlagged = 0;
            SwappableEdge se{_halfedge, _vertPos, _faceNormal, _tolerance};
            for_each_n(policy, countAt(0_uz), nbEdges, [&](size_t i)
                       { bFlags[i] = se((int)i); });
            std::vector<int> edgeSwapStack;
            std::vector<int> visited(_halfedge.size(), -1);
            int              tag = 0;
            for (size_t i = 0; i < nbEdges; ++i)
            {
                if (bFlags[i])
                {
                    numFlagged++;
                    tag++;
                    RecursiveEdgeSwap((int)i, tag, visited, edgeSwapStack, scratchBuffer);
                    while (!edgeSwapStack.empty())
                    {
                        int last = edgeSwapStack.back();
                        edgeSwapStack.pop_back();
                        RecursiveEdgeSwap(last, tag, visited, edgeSwapStack, scratchBuffer);
                    }
                }
            }
        }
    }

    // 通过复制 _endVert 来对给定的四流形边去重，从而使
    // 各边彼此不同。若 _startVert 被捏合，也会复制它。
    void FEManifold::Impl::DedupeEdge(const int edge)
    {
        // 环绕 _endVert
        const int _startVert = _halfedge[edge]._startVert;
        const int _endVert   = _halfedge[edge]._endVert;
        int       current    = _halfedge[NextHalfedge(edge)]._pairedHalfedge;
        while (current != edge)
        {
            const int vert = _halfedge[current]._startVert;
            if (vert == _startVert)
            {
                // 单个拓扑单元需要添加 2 个 _faces 才能被拆分
                const int newVert = (int)_vertPos.size();
                _vertPos.push_back(_vertPos[_endVert]);
                if (_vertNormal.size() > 0)
                    _vertNormal.push_back(_vertNormal[_endVert]);
                current            = _halfedge[NextHalfedge(current)]._pairedHalfedge;
                const int opposite = _halfedge[NextHalfedge(edge)]._pairedHalfedge;

                UpdateVert(newVert, current, opposite);

                int newHalfedge = (int)_halfedge.size();
                int newFace     = newHalfedge / 3;
                int oldFace     = current / 3;
                int outsideVert = _halfedge[current]._startVert;
                _halfedge.push_back({_endVert, newVert, -1});
                _halfedge.push_back({newVert, outsideVert, -1});
                _halfedge.push_back({outsideVert, _endVert, -1});
                PairUp(newHalfedge + 2, _halfedge[current]._pairedHalfedge);
                PairUp(newHalfedge + 1, current);
                if (_meshRelation.triRef.size() > 0)
                    _meshRelation.triRef.push_back(_meshRelation.triRef[oldFace]);
                if (_meshRelation.triProperties.size() > 0)
                    _meshRelation.triProperties.push_back(
                        _meshRelation.triProperties[oldFace]);
                if (_faceNormal.size() > 0)
                    _faceNormal.push_back(_faceNormal[oldFace]);

                newHalfedge += 3;
                ++newFace;
                oldFace     = opposite / 3;
                outsideVert = _halfedge[opposite]._startVert;
                _halfedge.push_back({newVert, _endVert, -1});
                _halfedge.push_back({_endVert, outsideVert, -1});
                _halfedge.push_back({outsideVert, newVert, -1});
                PairUp(newHalfedge + 2, _halfedge[opposite]._pairedHalfedge);
                PairUp(newHalfedge + 1, opposite);
                PairUp(newHalfedge, newHalfedge - 3);
                if (_meshRelation.triRef.size() > 0)
                    _meshRelation.triRef.push_back(_meshRelation.triRef[oldFace]);
                if (_meshRelation.triProperties.size() > 0)
                    _meshRelation.triProperties.push_back(
                        _meshRelation.triProperties[oldFace]);
                if (_faceNormal.size() > 0)
                    _faceNormal.push_back(_faceNormal[oldFace]);

                break;
            }

            current = _halfedge[NextHalfedge(current)]._pairedHalfedge;
        }

        if (current == edge)
        {
            // 分离的拓扑单元无需新增 _faces 即可拆分
            const int newVert = (int)_vertPos.size();
            _vertPos.push_back(_vertPos[_endVert]);
            if (_vertNormal.size() > 0)
                _vertNormal.push_back(_vertNormal[_endVert]);

            ForVert(NextHalfedge(current), [this, newVert](int e)
                    {
                _halfedge[e]._startVert = newVert;
                _halfedge[_halfedge[e]._pairedHalfedge]._endVert = newVert; });
        }

        // 环绕 _startVert
        const int pair = _halfedge[edge]._pairedHalfedge;
        current        = _halfedge[NextHalfedge(pair)]._pairedHalfedge;
        while (current != pair)
        {
            const int vert = _halfedge[current]._startVert;
            if (vert == _endVert)
            {
                break; // 已连接：不是捏合顶点
            }
            current = _halfedge[NextHalfedge(current)]._pairedHalfedge;
        }

        if (current == pair)
        {
            // 拆分上一次拆分所造成的捏合顶点。
            const int newVert = (int)_vertPos.size();
            _vertPos.push_back(_vertPos[_endVert]);
            if (_vertNormal.size() > 0)
                _vertNormal.push_back(_vertNormal[_endVert]);

            ForVert(NextHalfedge(current), [this, newVert](int e)
                    {
                _halfedge[e]._startVert = newVert;
                _halfedge[_halfedge[e]._pairedHalfedge]._endVert = newVert; });
        }
    }

    void FEManifold::Impl::PairUp(int edge0, int edge1)
    {
        _halfedge[edge0]._pairedHalfedge = edge1;
        _halfedge[edge1]._pairedHalfedge = edge0;
    }

    // 围绕 startEdge._endVert 从 startEdge 顺时针遍历到 endEdge
    // （edgeEdge._endVert 必须 == startEdge._endVert），把每条边改为
    // 指向 vert。
    void FEManifold::Impl::UpdateVert(int vert, int startEdge, int endEdge)
    {
        int current = startEdge;
        while (current != endEdge)
        {
            _halfedge[current]._endVert   = vert;
            current                       = NextHalfedge(current);
            _halfedge[current]._startVert = vert;
            current                       = _halfedge[current]._pairedHalfedge;
            DEBUG_ASSERT(current != startEdge, logicErr, "infinite loop in decimator!");
        }
    }

    // 若塌边会产生非流形边，则改为复制这两个顶点，
    // 并以另一种方式让两侧流形
    // 跨过这条边相连。
    void FEManifold::Impl::FormLoop(int current, int end)
    {
        int _startVert = (int)_vertPos.size();
        _vertPos.push_back(_vertPos[_halfedge[current]._startVert]);
        int _endVert = (int)_vertPos.size();
        _vertPos.push_back(_vertPos[_halfedge[current]._endVert]);

        int oldMatch = _halfedge[current]._pairedHalfedge;
        int newMatch = _halfedge[end]._pairedHalfedge;

        UpdateVert(_startVert, oldMatch, newMatch);
        UpdateVert(_endVert, end, current);

        _halfedge[current]._pairedHalfedge  = newMatch;
        _halfedge[newMatch]._pairedHalfedge = current;
        _halfedge[end]._pairedHalfedge      = oldMatch;
        _halfedge[oldMatch]._pairedHalfedge = end;

        RemoveIfFolded(end);
    }

    void FEManifold::Impl::CollapseTri(const ivec3& triEdge)
    {
        if (_halfedge[triEdge[1]]._pairedHalfedge == -1)
            return;
        int pair1                        = _halfedge[triEdge[1]]._pairedHalfedge;
        int pair2                        = _halfedge[triEdge[2]]._pairedHalfedge;
        _halfedge[pair1]._pairedHalfedge = pair2;
        _halfedge[pair2]._pairedHalfedge = pair1;
        for (int i : {0, 1, 2})
        {
            _halfedge[triEdge[i]] = {-1, -1, -1};
        }
    }

    void FEManifold::Impl::RemoveIfFolded(int edge)
    {
        const ivec3 tri0edge = TriOf(edge);
        const ivec3 tri1edge = TriOf(_halfedge[edge]._pairedHalfedge);
        if (_halfedge[tri0edge[1]]._pairedHalfedge == -1)
            return;
        if (_halfedge[tri0edge[1]]._endVert == _halfedge[tri1edge[1]]._endVert)
        {
            if (_halfedge[tri0edge[1]]._pairedHalfedge == tri1edge[2])
            {
                if (_halfedge[tri0edge[2]]._pairedHalfedge == tri1edge[1])
                {
                    for (int i : {0, 1, 2})
                        _vertPos[_halfedge[tri0edge[i]]._startVert] = vec3(NAN);
                }
                else
                {
                    _vertPos[_halfedge[tri0edge[1]]._startVert] = vec3(NAN);
                }
            }
            else
            {
                if (_halfedge[tri0edge[2]]._pairedHalfedge == tri1edge[1])
                {
                    _vertPos[_halfedge[tri1edge[1]]._startVert] = vec3(NAN);
                }
            }
            PairUp(_halfedge[tri0edge[1]]._pairedHalfedge,
                   _halfedge[tri1edge[2]]._pairedHalfedge);
            PairUp(_halfedge[tri0edge[2]]._pairedHalfedge,
                   _halfedge[tri1edge[1]]._pairedHalfedge);
            for (int i : {0, 1, 2})
            {
                _halfedge[tri0edge[i]] = {-1, -1, -1};
                _halfedge[tri1edge[i]] = {-1, -1, -1};
            }
        }
    }

    // 通过移除 _startVert 来塌缩给定的边。若塌缩会导致四流形边，
    // 可能会在拓扑上拆分网格。若 _startVert 被捏合，
    // 则不要塌缩该边——该顶点会被标记为 NaN，
    // 但其他边可能仍指向它。
    void FEManifold::Impl::CollapseEdge(const int edge, std::vector<int>& edges)
    {
        FETArray<TriRef>& triRef  = _meshRelation.triRef;
        FETArray<ivec3>&  triProp = _meshRelation.triProperties;

        const Halfedge toRemove = _halfedge[edge];
        if (toRemove._pairedHalfedge < 0)
            return;

        const int   _endVert = toRemove._endVert;
        const ivec3 tri0edge = TriOf(edge);
        const ivec3 tri1edge = TriOf(toRemove._pairedHalfedge);

        const vec3 pNew      = _vertPos[_endVert];
        const vec3 pOld      = _vertPos[toRemove._startVert];
        const vec3 delta     = pNew - pOld;
        const bool shortEdge = glm::dot(delta, delta) < _tolerance * _tolerance;

        // 环绕 _endVert
        int current = _halfedge[tri0edge[1]]._pairedHalfedge;
        while (current != tri1edge[2])
        {
            current = NextHalfedge(current);
            edges.push_back(current);
            current = _halfedge[current]._pairedHalfedge;
        }

        // 环绕 _startVert
        int start = _halfedge[tri1edge[1]]._pairedHalfedge;
        if (!shortEdge)
        {
            current         = start;
            TriRef refCheck = triRef[toRemove._pairedHalfedge / 3];
            vec3   pLast    = _vertPos[_halfedge[tri1edge[1]]._endVert];
            while (current != tri0edge[2])
            {
                current                 = NextHalfedge(current);
                vec3         pNext      = _vertPos[_halfedge[current]._endVert];
                const int    tri        = current / 3;
                const TriRef _ref       = triRef[tri];
                const mat2x3 projection = GetAxisAlignedProjection(_faceNormal[tri]);
                // 若该边不是冗余边则不塌缩（由于相邻边塌缩，
                // 这一状态可能已经改变）。
                if (!_ref.SameFace(refCheck))
                {
                    refCheck = triRef[edge / 3];
                    if (!_ref.SameFace(refCheck))
                    {
                        return;
                    }
                    else
                    {
                        // 若分隔两个 _faces 的边不共线则不塌缩
                        // （当两个 _faces 共面时可能发生）。
                        if (isCCW(projection * pOld, projection * pLast, projection * pNew,
                                  _epsilon) != 0)
                            return;
                    }
                }

                // 若塌边会导致三角形翻转，则不塌缩该边。
                if (isCCW(projection * pNext, projection * pLast, projection * pNew,
                          _epsilon) < 0)
                    return;

                pLast   = pNext;
                current = _halfedge[current]._pairedHalfedge;
            }
        }

        // 移除 toRemove._startVert 并替换为 _endVert。
        _vertPos[toRemove._startVert] = vec3(NAN);
        CollapseTri(tri1edge);

        // 环绕 _startVert
        const int tri0     = edge / 3;
        const int tri1     = toRemove._pairedHalfedge / 3;
        const int triVert0 = (edge + 1) % 3;
        const int triVert1 = toRemove._pairedHalfedge % 3;
        current            = start;
        while (current != tri0edge[2])
        {
            current = NextHalfedge(current);

            if (triProp.size() > 0)
            {
                // 把被移动的三角形更新为 _endVert 的 vertBary
                const int tri  = current / 3;
                const int vIdx = current - 3 * tri;
                if (triRef[tri].SameFace(triRef[tri0]))
                {
                    triProp[tri][vIdx] = triProp[tri0][triVert0];
                }
                else if (triRef[tri].SameFace(triRef[tri1]))
                {
                    triProp[tri][vIdx] = triProp[tri1][triVert1];
                }
            }

            const int vert = _halfedge[current]._endVert;
            const int next = _halfedge[current]._pairedHalfedge;
            for (size_t i = 0; i < edges.size(); ++i)
            {
                if (vert == _halfedge[edges[i]]._endVert)
                {
                    FormLoop(edges[i], current);
                    start = next;
                    edges.resize(i);
                    break;
                }
            }
            current = next;
        }

        UpdateVert(_endVert, start, tri0edge[2]);
        CollapseTri(tri0edge);
        RemoveIfFolded(start);
    }

    void FEManifold::Impl::RecursiveEdgeSwap(const int edge, int& tag,
                                           std::vector<int>& visited,
                                           std::vector<int>& edgeSwapStack,
                                           std::vector<int>& edges)
    {
        FETArray<TriRef>& triRef = _meshRelation.triRef;

        if (edge < 0)
            return;
        const int pair = _halfedge[edge]._pairedHalfedge;
        if (pair < 0)
            return;

        // 避免无限递归
        if (visited[edge] == tag && visited[pair] == tag)
            return;

        const ivec3 tri0edge = TriOf(edge);
        const ivec3 tri1edge = TriOf(pair);
        const ivec3 perm0    = TriOf(edge % 3);
        const ivec3 perm1    = TriOf(pair % 3);

        mat2x3 projection = GetAxisAlignedProjection(_faceNormal[edge / 3]);
        vec2   v[4];
        for (int i : {0, 1, 2})
            v[i] = projection * _vertPos[_halfedge[tri0edge[i]]._startVert];
        // 只对退化三角形的长边进行操作。
        if (isCCW(v[0], v[1], v[2], _tolerance) > 0 || !Is01Longest(v[0], v[1], v[2]))
            return;

        // 切换到相邻三角形的投影。
        projection = GetAxisAlignedProjection(_faceNormal[pair / 3]);
        for (int i : {0, 1, 2})
            v[i] = projection * _vertPos[_halfedge[tri0edge[i]]._startVert];
        v[3] = projection * _vertPos[_halfedge[tri1edge[2]]._startVert];

        auto SwapEdge = [&]()
        {
            // 将 0-顶点与对侧的 2-顶点交换。
            const int v0                      = _halfedge[tri0edge[2]]._startVert;
            const int v1                      = _halfedge[tri1edge[2]]._startVert;
            _halfedge[tri0edge[0]]._startVert = v1;
            _halfedge[tri0edge[2]]._endVert   = v1;
            _halfedge[tri1edge[0]]._startVert = v0;
            _halfedge[tri1edge[2]]._endVert   = v0;
            PairUp(tri0edge[0], _halfedge[tri1edge[2]]._pairedHalfedge);
            PairUp(tri1edge[0], _halfedge[tri0edge[2]]._pairedHalfedge);
            PairUp(tri0edge[2], tri1edge[2]);
            // 现在两个三角形都是相邻三角形的子集。
            const int tri0    = tri0edge[0] / 3;
            const int tri1    = tri1edge[0] / 3;
            _faceNormal[tri0] = _faceNormal[tri1];
            triRef[tri0]      = triRef[tri1];
            const double l01  = glm::length(v[1] - v[0]);
            const double l02  = glm::length(v[2] - v[0]);
            const double a    = std::max(0.0, std::min(1.0, l02 / l01));
            // 如有属性则更新属性
            if (_meshRelation.properties.size() > 0)
            {
                FETArray<ivec3>&  triProp = _meshRelation.triProperties;
                FETArray<double>& prop    = _meshRelation.properties;
                triProp[tri0]           = triProp[tri1];
                triProp[tri0][perm0[1]] = triProp[tri1][perm1[0]];
                triProp[tri0][perm0[0]] = triProp[tri1][perm1[2]];
                const int numProp       = (int)NumProp();
                const int newProp       = (int)prop.size() / numProp;
                const int propIdx0      = triProp[tri1][perm1[0]];
                const int propIdx1      = triProp[tri1][perm1[1]];
                for (int p = 0; p < numProp; ++p)
                {
                    prop.push_back(a * prop[numProp * propIdx0 + p] + (1 - a) * prop[numProp * propIdx1 + p]);
                }
                triProp[tri1][perm1[0]] = newProp;
                triProp[tri0][perm0[2]] = newProp;
            }

            // 若新边已存在，则复制顶点并拆分网格。
            int       current  = _halfedge[tri1edge[0]]._pairedHalfedge;
            const int _endVert = _halfedge[tri1edge[1]]._endVert;
            while (current != tri0edge[1])
            {
                current = NextHalfedge(current);
                if (_halfedge[current]._endVert == _endVert)
                {
                    FormLoop(tri0edge[2], current);
                    RemoveIfFolded(tri0edge[2]);
                    return;
                }
                current = _halfedge[current]._pairedHalfedge;
            }
        };

        // 仅当其他三角形不退化时才进行操作。
        if (isCCW(v[1], v[0], v[3], _tolerance) <= 0)
        {
            if (!Is01Longest(v[1], v[0], v[3]))
                return;
            // 两个相对的、以长边为退化边的三角形可以交换。
            SwapEdge();
            const vec2 e23 = v[3] - v[2];
            if (glm::dot(e23, e23) < _tolerance * _tolerance)
            {
                tag++;
                CollapseEdge(tri0edge[2], edges);
                edges.resize(0);
            }
            else
            {
                visited[edge] = tag;
                visited[pair] = tag;
                edgeSwapStack.insert(edgeSwapStack.end(), {tri1edge[1], tri1edge[0],
                                                           tri0edge[1], tri0edge[0]});
            }
            return;
        }
        else if (isCCW(v[0], v[3], v[2], _tolerance) <= 0 ||
                 isCCW(v[1], v[2], v[3], _tolerance) <= 0)
        {
            return;
        }
        // 常规路径
        SwapEdge();
        visited[edge] = tag;
        visited[pair] = tag;
        edgeSwapStack.insert(edgeSwapStack.end(),
                             {_halfedge[tri1edge[0]]._pairedHalfedge,
                              _halfedge[tri0edge[1]]._pairedHalfedge});
    }

    void FEManifold::Impl::SplitPinchedVerts()
    {
        ZoneScoped;
        std::vector<bool> vertProcessed(NumVert(), false);
        std::vector<bool> halfedgeProcessed(_halfedge.size(), false);
        for (size_t i = 0; i < _halfedge.size(); ++i)
        {
            if (halfedgeProcessed[i])
                continue;
            int vert = _halfedge[i]._startVert;
            if (vertProcessed[vert])
            {
                _vertPos.push_back(_vertPos[vert]);
                vert = int(NumVert() - 1);
            }
            else
            {
                vertProcessed[vert] = true;
            }
            ForVert(int(i), [this, &halfedgeProcessed, vert](int current)
                    {
                halfedgeProcessed[current] = true;
                _halfedge[current]._startVert = vert;
                _halfedge[_halfedge[current]._pairedHalfedge]._endVert = vert; });
        }
    }
}

/// face_op

namespace   FE
{
    using GeneralTriangulation = std::function<ArrayIVec3(int)>;
    using AddTriangle          = std::function<void(int, ivec3, vec3, TriRef)>;

    void FEManifold::Impl::Face2Tri(const Ints& faceEdge, const TriRefs& halfedgeRef)
    {
        ZoneScoped;
        FETArray<ivec3> triVerts;
        FETArray<vec3>  triNormal;
        TriRefs&      triRef = _meshRelation.triRef;
        triRef.resize(0);
        auto processFace = [&](GeneralTriangulation general, AddTriangle addTri,
                               int face)
        {
            const int firstEdge = faceEdge[face];
            const int lastEdge  = faceEdge[face + 1];
            const int numEdge   = lastEdge - firstEdge;
            DEBUG_ASSERT(numEdge >= 3, topologyErr, "face has less than three edges.");
            const vec3 normal = _faceNormal[face];

            if (numEdge == 3)
            { // 单个三角形
                int   mapping[3] = {_halfedge[firstEdge]._startVert,
                                    _halfedge[firstEdge + 1]._startVert,
                                    _halfedge[firstEdge + 2]._startVert};
                ivec3 tri(_halfedge[firstEdge]._startVert,
                          _halfedge[firstEdge + 1]._startVert,
                          _halfedge[firstEdge + 2]._startVert);
                ivec3 ends(_halfedge[firstEdge]._endVert, _halfedge[firstEdge + 1]._endVert,
                           _halfedge[firstEdge + 2]._endVert);
                if (ends[0] == tri[2])
                {
                    std::swap(tri[1], tri[2]);
                    std::swap(ends[1], ends[2]);
                }
                DEBUG_ASSERT(ends[0] == tri[1] && ends[1] == tri[2] && ends[2] == tri[0], topologyErr, "These 3 edges do not form a triangle!");

                addTri(face, tri, normal, halfedgeRef[firstEdge]);
            }
            else if (numEdge == 4)
            {
                // 一对三角形
                int          mapping[4] = {_halfedge[firstEdge]._startVert,
                                           _halfedge[firstEdge + 1]._startVert,
                                           _halfedge[firstEdge + 2]._startVert,
                                           _halfedge[firstEdge + 3]._startVert};
                const mat2x3 projection = GetAxisAlignedProjection(normal);
                auto         triCCW     = [&projection, this](const ivec3 tri)
                {
                    return isCCW(projection * this->_vertPos[tri[0]],
                                 projection * this->_vertPos[tri[1]],
                                 projection * this->_vertPos[tri[2]], _epsilon) >= 0;
                };

                ivec3 tri0(_halfedge[firstEdge]._startVert, _halfedge[firstEdge]._endVert, -1);
                ivec3 tri1(-1, -1, tri0[0]);
                for (const int i : {1, 2, 3})
                {
                    if (_halfedge[firstEdge + i]._startVert == tri0[1])
                    {
                        tri0[2] = _halfedge[firstEdge + i]._endVert;
                        tri1[0] = tri0[2];
                    }
                    if (_halfedge[firstEdge + i]._endVert == tri0[0])
                    {
                        tri1[1] = _halfedge[firstEdge + i]._startVert;
                    }
                }
                DEBUG_ASSERT(glm::all(glm::greaterThanEqual(tri0, ivec3(0))) && glm::all(glm::greaterThanEqual(tri1, ivec3(0))), topologyErr, "non-manifold quad!");
                bool firstValid  = triCCW(tri0) && triCCW(tri1);
                tri0[2]          = tri1[1];
                tri1[2]          = tri0[1];
                bool secondValid = triCCW(tri0) && triCCW(tri1);

                if (!secondValid)
                {
                    tri0[2] = tri1[0];
                    tri1[2] = tri0[0];
                }
                else if (firstValid)
                {
                    vec3 firstCross  = _vertPos[tri0[0]] - _vertPos[tri1[0]];
                    vec3 secondCross = _vertPos[tri0[1]] - _vertPos[tri1[1]];
                    if (glm::dot(firstCross, firstCross) < glm::dot(secondCross, secondCross))
                    {
                        tri0[2] = tri1[0];
                        tri1[2] = tri0[0];
                    }
                }

                for (const auto& tri : {tri0, tri1})
                {
                    addTri(face, tri, normal, halfedgeRef[firstEdge]);
                }
            }
            else
            {
                // 通用三角化
                for (const auto& tri : general(face))
                {
                    addTri(face, tri, normal, halfedgeRef[firstEdge]);
                }
            }
        };
        auto generalTriangulation = [&](int face)
        {
            const vec3   normal     = _faceNormal[face];
            const mat2x3 projection = GetAxisAlignedProjection(normal);

            const PolygonsIdx polys = Face2Polygons(_halfedge.cbegin() + faceEdge[face], _halfedge.cbegin() + faceEdge[face + 1], projection);
            return TriangulateIdx(polys, _epsilon);
        };

        triVerts.reserve(faceEdge.size());
        triNormal.reserve(faceEdge.size());
        triRef.reserve(faceEdge.size());
        auto processFace2 = std::bind(processFace, generalTriangulation, [&](size_t, ivec3 tri, vec3 normal, TriRef r)
                                      {
            triVerts.push_back(tri);
            triNormal.push_back(normal);
            triRef.push_back(r); }, std::placeholders::_1);
        for (size_t face = 0; face < faceEdge.size() - 1; ++face)
        {
            processFace2(face);
        }

        _faceNormal = std::move(triNormal);
        CreateHalfedges(triVerts);
    }

    /// <summary>
    /// 把一组半边投影到二维平面，并依次连接成若干二维多边形及对应的顶点索引。
    /// </summary>
    /// <param name="start">半边序列的起始迭代器。</param>
    /// <param name="end">半边序列的结束迭代器。</param>
    /// <param name="projection">把三维坐标投影到二维平面的矩阵。</param>
    /// <returns>投影后得到的二维多边形集合。</returns>
    /// <remarks>
    /// 输入必须是 even-manifold，即每个顶点作为起点与终点被引用的次数相同。
    /// </remarks>
    PolygonsIdx FEManifold::Impl::Face2Polygons(FETArrayView<Halfedge>::IterC start, FETArrayView<Halfedge>::IterC end, mat2x3 projection) const
    {
        std::multimap<int, int> vert_edge;
        for (auto edge = start; edge != end; ++edge)
        {
            vert_edge.emplace(
                std::make_pair(edge->_startVert, static_cast<int>(edge - start)));
        }

        PolygonsIdx polys;
        int         startEdge = 0;
        int         thisEdge  = startEdge;
        while (1)
        {
            if (thisEdge == startEdge)
            {
                if (vert_edge.empty())
                    break;
                startEdge = vert_edge.begin()->second;
                thisEdge  = startEdge;
                polys.push_back({});
            }
            int vert = (start + thisEdge)->_startVert;
            polys.back().push_back({projection * _vertPos[vert], vert});
            const auto result = vert_edge.find((start + thisEdge)->_endVert);
            DEBUG_ASSERT(result != vert_edge.end(), topologyErr, "non-manifold edge");
            thisEdge = result->second;
            vert_edge.erase(result);
        }
        return polys;
    }

    Polygons FEManifold::Impl::Slice(double height) const
    {
        Box plane   = _bBox;
        plane.min.z = plane.max.z = height;
        Boxs query;
        query.push_back(plane);
        const FESparseIndices collisions = _collider.Collisions<false, false>(query.cview());

        std::unordered_set<int> tris;
        for (size_t i = 0; i < collisions.size(); ++i)
        {
            const int tri = collisions.get(i, 1);
            double    min = std::numeric_limits<double>::infinity();
            double    max = -std::numeric_limits<double>::infinity();
            for (const int j : {0, 1, 2})
            {
                const double z = _vertPos[_halfedge[3 * tri + j]._startVert].z;
                min            = std::min(min, z);
                max            = std::max(max, z);
            }

            if (min <= height && max > height)
            {
                tris.insert(tri);
            }
        }

        Polygons polys;
        while (!tris.empty())
        {
            const int     startTri = *tris.begin();
            SimplePolygon poly;

            int k = 0;
            for (const int j : {0, 1, 2})
            {
                if (_vertPos[_halfedge[3 * startTri + j]._startVert].z > height &&
                    _vertPos[_halfedge[3 * startTri + next3(j)]._startVert].z <= height)
                {
                    k = next3(j);
                    break;
                }
            }

            int tri = startTri;
            do
            {
                tris.erase(tris.find(tri));
                if (_vertPos[_halfedge[3 * tri + k]._endVert].z <= height)
                {
                    k = next3(k);
                }

                Halfedge     up    = _halfedge[3 * tri + k];
                const vec3   below = _vertPos[up._startVert];
                const vec3   above = _vertPos[up._endVert];
                const double a     = (height - below.z) / (above.z - below.z);
                poly.push_back(vec2(glm::mix(below, above, a)));

                const int pair = up._pairedHalfedge;
                tri            = pair / 3;
                k              = next3(pair % 3);
            } while (tri != startTri);

            polys.push_back(poly);
        }

        return polys;
    }

    Polygons FEManifold::Impl::Project() const
    {
        const mat2x3     projection = GetAxisAlignedProjection({0, 0, 1});
        FETArray<Halfedge> cusps(NumEdge());
        cusps.resize(
            copy_if(
                _halfedge.cbegin(), _halfedge.cend(), cusps.begin(),
                [&](Halfedge edge)
                {
                    return _faceNormal[_halfedge[edge._pairedHalfedge]._pairedHalfedge / 3].z >= 0 && _faceNormal[edge._pairedHalfedge / 3].z < 0;
                }) -
            cusps.begin());

        PolygonsIdx polysIndexed =
            Face2Polygons(cusps.cbegin(), cusps.cend(), projection);

        Polygons polys;
        for (const auto& poly : polysIndexed)
        {
            SimplePolygon simple;
            for (const FEPolyVert& polyVert : poly)
            {
                simple.push_back(polyVert.pos);
            }
            polys.push_back(simple);
        }

        return polys;
    }
}

/// sdf.cpp

namespace   FE
{
    /// <summary>
    /// 返回四面体在给定顶点内外符号组合下需要输出的第一个三角形。
    /// </summary>
    /// <param name="i">由四个顶点符号位组成的 4 位索引。</param>
    /// <returns>三角形顶点编号，无效组合为 (-1, -1, -1)。</returns>
    ivec3 TetTri0(int i)
    {
        const ivec3 tetTri0[16] = {{-1, -1, -1}, //
                                   {0, 3, 4},    //
                                   {0, 1, 5},    //
                                   {1, 5, 3},    //
                                   {1, 4, 2},    //
                                   {1, 0, 3},    //
                                   {2, 5, 0},    //
                                   {5, 3, 2},    //
                                   {2, 3, 5},    //
                                   {0, 5, 2},    //
                                   {3, 0, 1},    //
                                   {2, 4, 1},    //
                                   {3, 5, 1},    //
                                   {5, 1, 0},    //
                                   {4, 3, 0},    //
                                   {-1, -1, -1}};
        return tetTri0[i];
    }

    /// <summary>
    /// 返回四面体在给定顶点内外符号组合下需要输出的第二个三角形。
    /// </summary>
    /// <param name="i">由四个顶点符号位组成的 4 位索引。</param>
    /// <returns>三角形顶点编号，无效组合为 (-1, -1, -1)。</returns>
    ivec3 TetTri1(int i)
    {
        const ivec3 tetTri1[16] = {{-1, -1, -1}, //
                                   {-1, -1, -1}, //
                                   {-1, -1, -1}, //
                                   {3, 4, 1},    //
                                   {-1, -1, -1}, //
                                   {3, 2, 1},    //
                                   {0, 4, 2},    //
                                   {-1, -1, -1}, //
                                   {-1, -1, -1}, //
                                   {2, 4, 0},    //
                                   {1, 2, 3},    //
                                   {-1, -1, -1}, //
                                   {1, 4, 3},    //
                                   {-1, -1, -1}, //
                                   {-1, -1, -1}, //
                                   {-1, -1, -1}};
        return tetTri1[i];
    }

    /// <summary>
    /// 返回网格顶点 base 的第 i 个邻居（共 14 个方向）。
    /// </summary>
    /// <param name="base">网格顶点索引。</param>
    /// <param name="i">邻居方向编号。</param>
    /// <returns>邻居网格顶点索引。</returns>
    ivec4 Neighbor(ivec4 base, int i)
    {
        const ivec4 neighbors[14] = {{0, 0, 0, 1},    //
                                     {1, 0, 0, 0},    //
                                     {0, 1, 0, 0},    //
                                     {0, 0, 1, 0},    //
                                     {-1, 0, 0, 1},   //
                                     {0, -1, 0, 1},   //
                                     {0, 0, -1, 1},   //
                                     {-1, -1, -1, 1}, //
                                     {-1, 0, 0, 0},   //
                                     {0, -1, 0, 0},   //
                                     {0, 0, -1, 0},   //
                                     {0, -1, -1, 1},  //
                                     {-1, 0, -1, 1},  //
                                     {-1, -1, 0, 1}};
        ivec4       neighborIndex = base + neighbors[i];
        if (neighborIndex.w == 2)
        {
            neighborIndex += 1;
            neighborIndex.w = 0;
        }
        return neighborIndex;
    }

    /// <summary>
    /// 把网格坐标编码为 Morton 码形式的线性索引。
    /// </summary>
    /// <param name="gridPos">网格坐标，w 分量为内外标记。</param>
    /// <param name="gridPow">各轴网格尺寸以 2 为底的对数。</param>
    /// <returns>线性索引。</returns>
    Uint64 EncodeIndex(ivec4 gridPos, ivec3 gridPow)
    {
        return static_cast<Uint64>(gridPos.w) | static_cast<Uint64>(gridPos.z) << 1 |
               static_cast<Uint64>(gridPos.y) << (1 + gridPow.z) |
               static_cast<Uint64>(gridPos.x) << (1 + gridPow.z + gridPow.y);
    }

    /// <summary>
    /// 把线性索引解码为网格坐标。
    /// </summary>
    /// <param name="idx">线性索引。</param>
    /// <param name="gridPow">各轴网格尺寸以 2 为底的对数。</param>
    /// <returns>网格坐标。</returns>
    ivec4 DecodeIndex(Uint64 idx, ivec3 gridPow)
    {
        ivec4 gridPos;
        gridPos.w = idx & 1;
        idx       = idx >> 1;
        gridPos.z = idx & ((1 << gridPow.z) - 1);
        idx       = idx >> gridPow.z;
        gridPos.y = idx & ((1 << gridPow.y) - 1);
        idx       = idx >> gridPow.y;
        gridPos.x = idx & ((1 << gridPow.x) - 1);
        return gridPos;
    }

    /// <summary>
    /// 计算网格顶点对应的空间坐标。
    /// </summary>
    /// <param name="gridIndex">网格坐标。</param>
    /// <param name="origin">包围盒原点。</param>
    /// <param name="spacing">网格间距。</param>
    /// <returns>网格顶点坐标。</returns>
    vec3 Position(ivec4 gridIndex, vec3 origin, vec3 spacing)
    {
        return origin + spacing * (vec3(gridIndex) + (gridIndex.w == 1 ? 0.0 : -0.5));
    }

    /// <summary>
    /// 把坐标限制在包围盒范围内。
    /// </summary>
    /// <param name="pos">待限制的坐标。</param>
    /// <param name="origin">包围盒原点。</param>
    /// <param name="spacing">网格间距。</param>
    /// <param name="gridSize">网格尺寸。</param>
    /// <returns>限制后的坐标。</returns>
    vec3 Bound(vec3 pos, vec3 origin, vec3 spacing, ivec3 gridSize)
    {
        return min(max(pos, origin), origin + spacing * (vec3(gridSize) - 1.0));
    }

    /// <summary>
    /// 计算受边界约束的 SDF 值：远离边界的网格点才使用真实场值。
    /// </summary>
    /// <param name="gridIndex">网格坐标。</param>
    /// <param name="origin">包围盒原点。</param>
    /// <param name="spacing">网格间距。</param>
    /// <param name="gridSize">网格尺寸。</param>
    /// <param name="level">等值面水平。</param>
    /// <param name="sdf">场函数。</param>
    /// <returns>受约束的场值。</returns>
    double BoundedSDF(ivec4 gridIndex, vec3 origin, vec3 spacing, ivec3 gridSize,
                      double level, std::function<double(vec3)> sdf)
    {
        const ivec3 xyz(gridIndex);
        const int   lowerBoundDist = std::min(xyz.x, std::min(xyz.y, xyz.z));
        const ivec3 upper          = gridSize - xyz;
        const int   upperBoundDist = std::min(upper.x, std::min(upper.y, upper.z));
        const int   boundDist      = std::min(lowerBoundDist, upperBoundDist - gridIndex.w);

        if (boundDist < 0)
        {
            return 0.0;
        }
        const double d = sdf(Position(gridIndex, origin, spacing)) - level;
        return boundDist == 0 ? std::min(d, 0.0) : d;
    }

    /// <summary>
    /// 求场函数在两点之间的零点，返回交点坐标。
    /// </summary>
    /// <param name="pos0">第一个端点。</param>
    /// <param name="d0">第一个端点处的场值（相对 level）。</param>
    /// <param name="pos1">第二个端点。</param>
    /// <param name="d1">第二个端点处的场值（相对 level）。</param>
    /// <param name="tol">容差。</param>
    /// <param name="level">等值面水平。</param>
    /// <param name="sdf">场函数。</param>
    /// <returns>零点坐标。</returns>
    /// <remarks>
    /// 简化版 ITP 求根算法，最坏情况与二分法相同，平均性能更好。
    /// </remarks>
    inline vec3 FindSurface(vec3 pos0, double d0, vec3 pos1, double d1, double tol, double level, std::function<double(vec3)> sdf)
    {
        if (d0 == 0)
        {
            return pos0;
        }
        else if (d1 == 0)
        {
            return pos1;
        }

        // 唯一的调参量 k：(0, 1) —— 取值越小，中位情形性能越好，
        // 但更频繁地触发最坏情况。
        const double k      = 0.1;
        const double check  = 2 * tol / glm::length(pos0 - pos1);
        double       frac   = 1;
        double       biFrac = 1;
        while (frac > check)
        {
            const double t = glm::mix(d0 / (d0 - d1), 0.5, k);
            const double r = biFrac / frac - 0.5;
            const double x = glm::abs(t - 0.5) < r ? t : 0.5 - r * (t < 0.5 ? 1 : -1);

            const vec3   mid = glm::mix(pos0, pos1, x);
            const double d   = sdf(mid) - level;

            if ((d > 0) == (d0 > 0))
            {
                d0   = d;
                pos0 = mid;
                frac *= 1 - x;
            }
            else
            {
                d1   = d;
                pos1 = mid;
                frac *= x;
            }
            biFrac /= 2;
        }

        return glm::mix(pos0, pos1, d0 / (d0 - d1));
    }

    /// <summary>
    /// 网格顶点：记录到表面的距离、合并后的顶点索引，以及它负责的 7 条边上的交点。
    /// </summary>
    /// <remarks>
    /// 每个 GridVert 与 14 个邻居相连，但只负责其中 7 条边（见 Neighbor）。每条变号
    /// 的边贡献一个顶点；若该顶点足够靠近表面，则只生成一个合并顶点，所有穿越该
    /// 顶点的边都引用它。
    /// </remarks>
    struct GridVert
    {
        double distance     = NAN;
        int    movedVert    = kNone;
        int    edgeVerts[7] = {kNone, kNone, kNone, kNone, kNone, kNone, kNone};

        inline bool HasMoved() const
        {
            return movedVert >= 0;
        }

        inline bool SameSide(double dist) const
        {
            return (dist > 0) == (distance > 0);
        }

        inline int Inside() const
        {
            return distance > 0 ? 1 : -1;
        }

        inline int NeighborInside(int i) const
        {
            return Inside() * (edgeVerts[i] == kNone ? 1 : -1);
        }
    };

    /// <summary>
    /// 并行仿函数：找出靠近表面的网格顶点，并尽量把相邻交点合并到单个顶点。
    /// </summary>
    struct NearSurface
    {
        FETArrayView<vec3>                  vertPos;
        FETArrayView<int>                   vertIndex;
        FEHashTableD<GridVert>              gridVerts;
        FETArrayView<const double>          voxels;
        const std::function<double(vec3)> sdf;
        const vec3                        origin;
        const ivec3                       gridSize;
        const ivec3                       gridPow;
        const vec3                        spacing;
        const double                      level;
        const double                      tol;

        /// <summary>
        /// 处理线性索引对应的网格顶点，判定是否保留以及是否需要生成合并顶点。
        /// </summary>
        /// <param name="index">网格顶点的线性索引。</param>
        inline void operator()(Uint64 index)
        {
            ZoneScoped;
            if (gridVerts.full())
                return;

            const ivec4 gridIndex = DecodeIndex(index, gridPow);

            if (glm::any(glm::greaterThan(ivec3(gridIndex), gridSize)))
                return;

            GridVert gridVert;
            gridVert.distance = voxels[EncodeIndex(gridIndex + kVoxelOffset, gridPow)];

            bool   keep            = false;
            double vMax            = 0;
            int    closestNeighbor = -1;
            int    opposedVerts    = 0;
            for (int i = 0; i < 7; ++i)
            {
                const double val =
                    voxels[EncodeIndex(Neighbor(gridIndex, i) + kVoxelOffset, gridPow)];
                const double valOp = voxels[EncodeIndex(
                    Neighbor(gridIndex, i + 7) + kVoxelOffset, gridPow)];

                if (!gridVert.SameSide(val))
                {
                    gridVert.edgeVerts[i] = kCrossing;
                    keep                  = true;
                    if (!gridVert.SameSide(valOp))
                    {
                        ++opposedVerts;
                    }
                    // 顶点移动量的近似上界。
                    if (glm::abs(val) > kD * glm::abs(gridVert.distance) &&
                        glm::abs(val) > glm::abs(vMax))
                    {
                        vMax            = val;
                        closestNeighbor = i;
                    }
                }
                else if (!gridVert.SameSide(valOp) &&
                         glm::abs(valOp) > kD * glm::abs(gridVert.distance) &&
                         glm::abs(valOp) > glm::abs(vMax))
                {
                    vMax            = valOp;
                    closestNeighbor = i + 7;
                }
            }

            // 在这里把所有穿越边的顶点合并进这个 GridVert，
            // 以加速算法并避免产生低质量三角形。没有
            // 这一步，结果保证是二维流形；有了这一步，结果可能
            // 变成带相切顶点的偶流形。这些必须通过后处理
            // 移除：CleanupTopology()。
            if (closestNeighbor >= 0 && opposedVerts <= kMaxOpposed)
            {
                const vec3  gridPos       = Position(gridIndex, origin, spacing);
                const ivec4 neighborIndex = Neighbor(gridIndex, closestNeighbor);
                const vec3  pos           = FindSurface(gridPos, gridVert.distance,
                                                        Position(neighborIndex, origin, spacing),
                                                        vMax, tol, level, sdf);
                // 限制每个顶点的偏移量，以确保四面体不会翻转。
                if (glm::all(glm::lessThan(glm::abs(pos - gridPos), kS * spacing)))
                {
                    const int idx      = atomicAdd(vertIndex[0], 1);
                    vertPos[idx]       = Bound(pos, origin, spacing, gridSize);
                    gridVert.movedVert = idx;
                    for (int j = 0; j < 7; ++j)
                    {
                        if (gridVert.edgeVerts[j] == kCrossing)
                            gridVert.edgeVerts[j] = idx;
                    }
                    keep = true;
                }
            }
            else
            {
                for (int j = 0; j < 7; ++j)
                    gridVert.edgeVerts[j] = kNone;
            }

            if (keep)
                gridVerts.insert(index, gridVert);
        }
    };

    /// <summary>
    /// 并行仿函数：为每条穿越表面的边计算交点顶点。
    /// </summary>
    struct ComputeVerts
    {
        FETArrayView<vec3>                  vertPos;
        FETArrayView<int>                   vertIndex;
        FEHashTableD<GridVert>              gridVerts;
        FETArrayView<const double>          voxels;
        const std::function<double(vec3)> sdf;
        const vec3                        origin;
        const ivec3                       gridSize;
        const ivec3                       gridPow;
        const vec3                        spacing;
        const double                      level;
        const double                      tol;

        /// <summary>
        /// 处理哈希表中的第 idx0 个网格顶点，为其负责的 7 条边生成交点。
        /// </summary>
        /// <param name="idx0">哈希表中的槽位索引。</param>
        void operator()(int idx0)
        {
            ZoneScoped;
            Uint64 baseKey = gridVerts.keyAt(idx0);
            if (baseKey == kOpen)
                return;

            GridVert& gridVert = gridVerts.at(idx0);

            if (gridVert.HasMoved())
                return;

            const ivec4 gridIndex = DecodeIndex(baseKey, gridPow);

            const vec3 position = Position(gridIndex, origin, spacing);

            // 这七条边由该 gridVert 独占；其中任意一条
            // 与表面相交都会生成一个顶点。
            for (int i = 0; i < 7; ++i)
            {
                const ivec4     neighborIndex = Neighbor(gridIndex, i);
                const GridVert& neighbor      = gridVerts[EncodeIndex(neighborIndex, gridPow)];

                const double val = std::isfinite(neighbor.distance) ? neighbor.distance : voxels[EncodeIndex(neighborIndex + kVoxelOffset, gridPow)];
                if (gridVert.SameSide(val))
                    continue;

                if (neighbor.HasMoved())
                {
                    gridVert.edgeVerts[i] = neighbor.movedVert;
                    continue;
                }

                const int  idx        = atomicAdd(vertIndex[0], 1);
                const vec3 pos        = FindSurface(position, gridVert.distance, Position(neighborIndex, origin, spacing), val, tol, level, sdf);
                vertPos[idx]          = Bound(pos, origin, spacing, gridSize);
                gridVert.edgeVerts[i] = idx;
            }
        }
    };

    /// <summary>
    /// 并行仿函数：根据各网格顶点的交点头生成三角化的三角形。
    /// </summary>
    struct BuildTris
    {
        FETArrayView<ivec3>          triVerts;
        FETArrayView<int>            triIndex;
        const FEHashTableD<GridVert> gridVerts;
        const ivec3                gridPow;

        /// <summary>
        /// 尝试输出一个三角形，跳过退化或重复顶点的三角形。
        /// </summary>
        /// <param name="tri">三角形三条边在 edges 中的编号。</param>
        /// <param name="edges">六条边的交点顶点索引。</param>
        void CreateTri(const ivec3& tri, const int edges[6])
        {
            if (tri[0] < 0)
                return;
            const ivec3 verts(edges[tri[0]], edges[tri[1]], edges[tri[2]]);
            if (verts[0] == verts[1] || verts[1] == verts[2] || verts[2] == verts[0])
                return;
            int idx       = atomicAdd(triIndex[0], 1);
            triVerts[idx] = verts;
        }

        /// <summary>
        /// 根据四面体四个顶点的内外符号输出其等值面三角形。
        /// </summary>
        /// <param name="tet">四面体四个顶点的内外标记。</param>
        /// <param name="edges">六条边的交点顶点索引。</param>
        void CreateTris(const ivec4& tet, const int edges[6])
        {
            const int i = (tet[0] > 0 ? 1 : 0) + (tet[1] > 0 ? 2 : 0) +
                          (tet[2] > 0 ? 4 : 0) + (tet[3] > 0 ? 8 : 0);
            CreateTri(TetTri0(i), edges);
            CreateTri(TetTri1(i), edges);
        }

        /// <summary>
        /// 处理哈希表中的第 idx 个网格顶点，生成其周围 6 个四面体的三角形。
        /// </summary>
        /// <param name="idx">哈希表中的槽位索引。</param>
        void operator()(int idx)
        {
            ZoneScoped;
            Uint64 baseKey = gridVerts.keyAt(idx);
            if (baseKey == kOpen)
                return;

            const GridVert& base      = gridVerts.at(idx);
            const ivec4     baseIndex = DecodeIndex(baseKey, gridPow);

            ivec4 leadIndex = baseIndex;
            if (leadIndex.w == 0)
                leadIndex.w = 1;
            else
            {
                leadIndex += 1;
                leadIndex.w = 0;
            }

            // 该 GridVert 负责其沿 (1,1,1) 方向（边 0）的
            // 那条边周围的 6 个四面体。
            ivec4 tet(base.NeighborInside(0), base.Inside(), -2, -2);
            ivec4 thisIndex = baseIndex;
            thisIndex.x += 1;

            GridVert thisVert = gridVerts[EncodeIndex(thisIndex, gridPow)];

            tet[2] = base.NeighborInside(1);
            for (const int i : {0, 1, 2})
            {
                thisIndex = leadIndex;
                --thisIndex[prev3(i)];
                // 索引接收无符号输入，因此要考虑递减后为负的情况。
                // 若为负，说明该顶点在外部，且只与其他外部
                // 顶点相连——没有 edgeVerts。
                GridVert nextVert = thisIndex[prev3(i)] < 0
                                        ? GridVert()
                                        : gridVerts[EncodeIndex(thisIndex, gridPow)];
                tet[3]            = base.NeighborInside(prev3(i) + 4);

                const int edges1[6] = {base.edgeVerts[0],
                                       base.edgeVerts[i + 1],
                                       nextVert.edgeVerts[next3(i) + 4],
                                       nextVert.edgeVerts[prev3(i) + 1],
                                       thisVert.edgeVerts[i + 4],
                                       base.edgeVerts[prev3(i) + 4]};
                thisVert            = nextVert;
                CreateTris(tet, edges1);

                thisIndex = baseIndex;
                ++thisIndex[next3(i)];
                nextVert = gridVerts[EncodeIndex(thisIndex, gridPow)];
                tet[2]   = tet[3];
                tet[3]   = base.NeighborInside(next3(i) + 1);

                const int edges2[6] = {base.edgeVerts[0],
                                       edges1[5],
                                       thisVert.edgeVerts[i + 4],
                                       nextVert.edgeVerts[next3(i) + 4],
                                       edges1[3],
                                       base.edgeVerts[next3(i) + 1]};
                thisVert            = nextVert;
                CreateTris(tet, edges2);

                tet[2] = tet[3];
            }
        }
    };

    /// <summary>
    /// 根据场函数的等值面生成流形（Marching Tetrahedra）。
    /// </summary>
    /// <param name="sdf">场函数。</param>
    /// <param name="bounds">采样包围盒。</param>
    /// <param name="edgeLength">网格边长。</param>
    /// <param name="level">等值面水平。</param>
    /// <param name="tolerance">顶点合并容差，不大于 0 时使用无限容差。</param>
    /// <param name="canParallel">是否允许并行执行。</param>
    /// <returns>生成的流形。</returns>
    FEManifold FEManifold::LevelSet(std::function<double(vec3)> sdf, Box bounds,
                                double edgeLength, double level, double tolerance,
                                bool canParallel)
    {
        if (tolerance <= 0)
        {
            tolerance = std::numeric_limits<double>::infinity();
        }

        auto  _pImpl  = std::make_shared<Impl>();
        auto& vertPos = _pImpl->_vertPos;

        const vec3  dim = bounds.Size();
        const ivec3 gridSize(dim / edgeLength + 1.0);
        const vec3  spacing = dim / (vec3(gridSize - 1));

        const ivec3  gridPow(glm::ivec3(glm::log2(glm::dvec3(gridSize + 2))) + 1);
        const Uint64 maxIndex = EncodeIndex(ivec4(gridSize + 2, 1), gridPow);

        // 并行策略会违反运行时锁的约定，导致语言运行时崩溃，
        // 因为这些锁期望不会被未注册的线程回调。这样便允许
        // 绑定层在编译时启用了 MANIFOLD_PAR 的情况下
        // 仍然使用 LevelSet。
        const auto pol = canParallel ? autoPolicy(maxIndex) : ExecutionPolicy::Seq;

        const vec3     origin = bounds.min;
        FETArray<double> voxels(maxIndex);
        for_each_n(
            pol, countAt(0_uz), maxIndex,
            [&voxels, sdf, level, origin, spacing, gridSize, gridPow](Uint64 idx)
            {
                voxels[idx] = BoundedSDF(DecodeIndex(idx, gridPow) - kVoxelOffset,
                                         origin, spacing, gridSize, level, sdf);
            });

        size_t tableSize = std::min(
            2 * maxIndex, static_cast<Uint64>(10 * glm::pow(maxIndex, 0.667)));
        FEHashTable<GridVert> gridVerts(tableSize);
        vertPos.resize(gridVerts.size() * 7);

        while (1)
        {
            FETArray<int> index(1, 0);
            for_each_n(pol, countAt(0_uz), EncodeIndex(ivec4(gridSize, 1), gridPow),
                       NearSurface({vertPos, index, gridVerts.D(), voxels, sdf, origin,
                                    gridSize, gridPow, spacing, level, tolerance}));

            if (gridVerts.full())
            { // 扩容哈希表
                const vec3   lastVert = vertPos[index[0] - 1];
                const Uint64 lastIndex =
                    EncodeIndex(ivec4(ivec3((lastVert - origin) / spacing), 1), gridPow);
                const double ratio = static_cast<double>(maxIndex) / lastIndex;

                if (ratio > 1000) // 比例过大时不可信
                    tableSize *= 2;
                else
                    tableSize *= (size_t)ratio;
                gridVerts = FEHashTable<GridVert>(tableSize);
                vertPos   = FETArray<vec3>(gridVerts.size() * 7);
            }
            else
            { // 成功
                for_each_n(
                    pol, countAt(0), gridVerts.size(),
                    ComputeVerts({vertPos, index, gridVerts.D(), voxels, sdf, origin,
                                  gridSize, gridPow, spacing, level, tolerance}));
                vertPos.resize(index[0]);
                break;
            }
        }

        FETArray<ivec3> triVerts(gridVerts.entries() * 12); // 最坏情况

        FETArray<int> index(1, 0);
        for_each_n(pol, countAt(0), gridVerts.size(),
                   BuildTris({triVerts, index, gridVerts.D(), gridPow}));
        triVerts.resize(index[0]);

        _pImpl->CreateHalfedges(triVerts);
        _pImpl->CleanupTopology();
        _pImpl->RemoveUnreferencedVerts();
        _pImpl->Finish();
        _pImpl->InitializeOriginal();
        return FEManifold(_pImpl);
    }
}

/// polygon.cpp

namespace   FE
{
    static ExecutionParams params;

    constexpr double kBest = -std::numeric_limits<double>::infinity();

    /// <summary>
    /// 计算由两个二维向量构成的 2x2 矩阵行列式。
    /// </summary>
    /// <param name="a">第一个向量。</param>
    /// <param name="b">第二个向量。</param>
    /// <returns>行列式值。</returns>
    /// <remarks>
    /// MSVC 似乎无法优化 glm::determinant(mat2(a, b))，因此手写实现。
    /// </remarks>
    double determinant2x2(vec2 a, vec2 b)
    {
        return a.x * b.y - a.y * b.x;
    }

    /// <summary>
    /// 判断输入多边形集合是否为凸：搜索其中是否存在凹顶点。
    /// </summary>
    /// <param name="polys">待检测的二维多边形集合。</param>
    /// <param name="epsilon">容差，用于判断边是否共线或长度是否为零。</param>
    /// <returns>所有多边形均为凸时返回 true，否则返回 false。</returns>
    /// <remarks>
    /// 完全共线的边与长度为零的边会被保守地视为凹；本函数不检查多边形是否重叠。
    /// </remarks>
    bool IsConvex(const PolygonsIdx& polys, double epsilon)
    {
        for (const SimplePolygonIdx& poly : polys)
        {
            const vec2 firstEdge = poly[0].pos - poly[poly.size() - 1].pos;
            // 长度为零的边会得到 NaN，不会触发提前返回，但
            // 没关系，因为那条零长度边也会被
            // 非归一化地测试，并触发 det == 0。
            vec2 lastEdge = glm::normalize(firstEdge);
            for (size_t v = 0; v < poly.size(); ++v)
            {
                vec2   edge = v + 1 < poly.size() ? poly[v + 1].pos - poly[v].pos : firstEdge;
                double det  = determinant2x2(lastEdge, edge);
                if (det <= 0 || (std::abs(det) < epsilon && glm::dot(lastEdge, edge) < 0))
                    return false;
                lastEdge = glm::normalize(edge);
            }
        }
        return true;
    }

    /// <summary>
    /// 对多组凸多边形做交替式三角化（而非扇形），以避免产生高阶顶点。
    /// </summary>
    /// <param name="polys">凸多边形集合。</param>
    /// <returns>三角化得到的三角形索引。</returns>
    std::vector<ivec3> TriangulateConvex(const PolygonsIdx& polys)
    {
        size_t             numTri = FE::transform_reduce(polys.begin(), polys.end(), 0_uz, [](size_t a, size_t b)
                                                               { return a + b; }, [](const SimplePolygonIdx& poly)
                                                               { return poly.size() - 2; });
        std::vector<ivec3> triangles;
        triangles.reserve(numTri);
        for (const SimplePolygonIdx& poly : polys)
        {
            size_t i     = 0;
            size_t k     = poly.size() - 1;
            bool   right = true;
            while (i + 1 < k)
            {
                const size_t j = right ? i + 1 : k - 1;
                triangles.push_back({poly[i].idx, poly[j].idx, poly[k].idx});
                if (right)
                {
                    i = j;
                }
                else
                {
                    k = j;
                }
                right = !right;
            }
        }
        return triangles;
    }

    /// <summary>
    /// 基于 David Eberly《Geometric Tools》的 Ear-clipping 三角化器，针对
    /// epsilon 有效多边形做了调整，并提供回退处理，确保即使多边形自重叠也能
    /// 得到流形三角化结果。
    /// </summary>
    /// <remarks>
    /// 算法复杂度为 O(n^2)；但多边形的边数通常远小于网格三角形数，且只有少数
    /// 面需要三角化，因此一般可以接受。
    ///
    /// 为保证鲁棒性所做的主要调整包括：优先裁剪最尖的耳朵（可提高三角形质量），
    /// 以及当首次几何判定落在 epsilon 范围内时，穷举搜索以精确判定耳朵凸性。
    ///
    /// 类内部还使用 FECollider 加速耳朵有效性检查，使大多数大多边形上的总开销
    /// 从 O(n^2) 降到 O(nlogn)。
    /// </remarks>
    class EarClip
    {
    public:
        /// <summary>
        /// 构造三角化器：初始化环形链表、裁剪退化耳朵，并找出每个多边形的起始点。
        /// </summary>
        /// <param name="polys">待三角化的二维多边形集合。</param>
        /// <param name="epsilon">输入的不确定度；为负时按包围盒尺度自动确定。</param>
        EarClip(const PolygonsIdx& polys, double epsilon)
            : _epsilon(epsilon)
        {
            ZoneScoped;
            size_t numVert = 0;
            for (const SimplePolygonIdx& poly : polys)
            {
                numVert += poly.size();
            }
            _polygon.reserve(numVert + 2 * polys.size());

            std::vector<VertItr> starts = Initialize(polys);

            for (VertItr v = _polygon.begin(); v != _polygon.end(); ++v)
            {
                ClipIfDegenerate(v);
            }

            for (const VertItr first : starts)
            {
                FindStart(first);
            }
        }

        /// <summary>
        /// 执行三角化：先为孔洞打通 keyhole，再对每个简单多边形做 Ear-clipping。
        /// </summary>
        /// <returns>三角化得到的三角形索引。</returns>
        std::vector<ivec3> Triangulate()
        {
            ZoneScoped;
            for (const VertItr start : _holes)
            {
                CutKeyhole(start);
            }

            for (const VertItr start : _simples)
            {
                TriangulatePoly(start);
            }
            return triangles_;
        }

        /// <summary>
        /// 返回实际使用的工作精度 epsilon。
        /// </summary>
        /// <returns>工作精度 epsilon。</returns>
        double GetPrecision() const
        {
            return _epsilon;
        }

    private:
        struct Vert;
        typedef std::vector<Vert>::iterator       VertItr;
        typedef std::vector<Vert>::const_iterator VertItrC;
        /// <summary>
        /// 按 x 坐标从大到小比较顶点，用于找出最右侧的孔洞起点。
        /// </summary>
        struct MaxX
        {
            bool operator()(const VertItr& a, const VertItr& b) const
            {
                return a->pos.x > b->pos.x;
            }
        };
        /// <summary>
        /// 按 cost 从小到大比较顶点，用于耳朵优先队列。
        /// </summary>
        struct MinCost
        {
            bool operator()(const VertItr& a, const VertItr& b) const
            {
                return a->cost < b->cost;
            }
        };
        typedef std::set<VertItr, MinCost>::iterator qItr;

        // 存放所有顶点的扁平列表，遍历时较少使用。
        std::vector<Vert> _polygon;
        // 最右侧起点集合，每条负面积轮廓各有一个。
        std::multiset<VertItr, MaxX> _holes;
        // 起点集合，每条正面积轮廓各有一个。
        std::vector<VertItr> _outers;
        // 起点集合，每个简单多边形各有一个。
        std::vector<VertItr> _simples;
        // 把每个孔洞（通过其起点）映射到其包围盒。
        std::map<VertItr, Rect> _hole2BBox;
        // 有效耳朵的优先队列——使用 multiset 以便更新。
        std::multiset<VertItr, MinCost> _earsQueue;
        // 输出的三角化结果。
        std::vector<ivec3> triangles_;
        // 整组多边形的包围盒
        Rect _bBox;
        // 工作精度：浮点误差与输入值中的较大者。
        double _epsilon;

        /// <summary>
        /// 顶点加速器：包装 FECollider 与顶点迭代器，用于快速查找耳朵附近的顶点。
        /// </summary>
        struct IdxCollider
        {
            FECollider             collider;
            std::vector<VertItr> itr;
            FESparseIndices        ind;
        };

        /// <summary>
        /// 环形双向链表中的顶点：保存代价、位置、方向以及左右邻居。
        /// </summary>
        /// <remarks>
        /// 该链表在裁剪耳朵的过程中不断缩小，最终退化为两个点后终止。
        /// </remarks>
        struct Vert
        {
            int     mesh_idx;
            double  cost;
            qItr    ear;
            vec2    pos, rightDir;
            VertItr left, right;

            /// <summary>
            /// 判断当前顶点到右侧顶点的边是否短于 epsilon 的一半，以保守地判定退化边。
            /// </summary>
            /// <param name="epsilon">容差。</param>
            /// <returns>该边过短时返回 true。</returns>
            bool IsShort(double epsilon) const
            {
                const vec2 edge = right->pos - pos;
                return glm::dot(edge, edge) * 4 < epsilon * epsilon;
            }

            /// <summary>
            /// 判断点 v 位于当前顶点角的内侧还是外侧。
            /// </summary>
            /// <param name="v">待判断的点。</param>
            /// <param name="epsilon">容差。</param>
            /// <returns>内侧返回 1，外侧返回 -1，落在 epsilon 边界内返回 0。</returns>
            int Interior(vec2 v, double epsilon) const
            {
                const vec2 diff = v - pos;
                if (glm::dot(diff, diff) < epsilon * epsilon)
                {
                    return 0;
                }
                return isCCW(pos, left->pos, right->pos, epsilon) +
                       isCCW(pos, right->pos, v, epsilon) + isCCW(pos, v, left->pos, epsilon);
            }

            /// <summary>
            /// 判断当前顶点是否位于 tail 到 tail 右侧邻点这条边的内侧；必要时沿边走
            /// 直到得到超出 epsilon 的明确结论。
            /// </summary>
            /// <param name="tail">边的起点。</param>
            /// <param name="epsilon">容差。</param>
            /// <param name="toLeft">为 true 时当前顶点向左行走，否则向右。</param>
            /// <returns>位于内侧时返回 true；整个多边形退化时也返回 true。</returns>
            bool InsideEdge(VertItr tail, double epsilon, bool toLeft) const
            {
                const double p2     = epsilon * epsilon;
                VertItr      nextL  = left->right;
                VertItr      nextR  = tail->right;
                VertItr      center = tail;
                VertItr      last   = center;

                while (nextL != nextR && tail != nextR &&
                       nextL != (toLeft ? right : left))
                {
                    const vec2   edgeL = nextL->pos - center->pos;
                    const double l2    = glm::dot(edgeL, edgeL);
                    if (l2 <= p2)
                    {
                        nextL = toLeft ? nextL->left : nextL->right;
                        continue;
                    }

                    const vec2   edgeR = nextR->pos - center->pos;
                    const double r2    = glm::dot(edgeR, edgeR);
                    if (r2 <= p2)
                    {
                        nextR = nextR->right;
                        continue;
                    }

                    const vec2   vecLR = nextR->pos - nextL->pos;
                    const double lr2   = glm::dot(vecLR, vecLR);
                    if (lr2 <= p2)
                    {
                        last   = center;
                        center = nextL;
                        nextL  = toLeft ? nextL->left : nextL->right;
                        if (nextL == nextR)
                            break;
                        nextR = nextR->right;
                        continue;
                    }

                    int convexity = isCCW(nextL->pos, center->pos, nextR->pos, epsilon);
                    if (center != last)
                    {
                        convexity += isCCW(last->pos, center->pos, nextL->pos, epsilon) +
                                     isCCW(nextR->pos, center->pos, last->pos, epsilon);
                    }
                    if (convexity != 0)
                        return convexity > 0;

                    if (l2 < r2)
                    {
                        center = nextL;
                        nextL  = toLeft ? nextL->left : nextL->right;
                    }
                    else
                    {
                        center = nextR;
                        nextR  = nextR->right;
                    }
                    last = center;
                }
                // 整个多边形退化——将其视为凸。
                return true;
            }

            /// <summary>
            /// 判断当前顶点是否为凸顶点；遇到自身折返的退化边时沿折角继续查找明确结果。
            /// </summary>
            /// <remarks>
            /// 只有裁剪凸耳朵才能保证鲁棒性；当边自身折返时，本函数会沿折角继续前进，
            /// 直到得到明确的几何结果。绝大多数情况下循环只需一到两次。
            /// </remarks>
            /// <param name="epsilon">容差。</param>
            /// <returns>凸顶点返回 true。</returns>
            bool IsConvex(double epsilon) const
            {
                const int convexity = isCCW(left->pos, pos, right->pos, epsilon);
                if (convexity != 0)
                {
                    return convexity > 0;
                }
                if (glm::dot(left->pos - pos, right->pos - pos) <= 0)
                {
                    return true;
                }
                return left->InsideEdge(left->right, epsilon, true);
            }

            /// <summary>
            /// 判断当前顶点是否为凹顶点；与 IsConvex 不同，会一直检查到得出确定结论。
            /// </summary>
            /// <remarks>
            /// IsConvex 对共线但未折返的顶点也返回 true，因此凹判定不能简单取反，
            /// 必须一直检查到得出确定结果。
            /// </remarks>
            /// <param name="epsilon">容差。</param>
            /// <returns>凹顶点返回 true。</returns>
            bool IsReflex(double epsilon) const
            {
                return !left->InsideEdge(left->right, epsilon, true);
            }

            /// <summary>
            /// 求本条边上与 start.y 对应的 x 值，仅在边自下而上穿越该值且位于 start
            /// 右侧时有效。
            /// </summary>
            /// <param name="start">参考点。</param>
            /// <param name="onTop">非 0 时限制哪一端可以落在 epsilon 带内。</param>
            /// <param name="epsilon">容差。</param>
            /// <returns>对应的 x 值；边不穿越时返回 NaN。</returns>
            double InterpY2X(vec2 start, int onTop, double epsilon) const
            {
                if (glm::abs(pos.y - start.y) <= epsilon)
                {
                    if (right->pos.y <= start.y + epsilon || onTop == 1)
                    {
                        return NAN;
                    }
                    else
                    {
                        return pos.x;
                    }
                }
                else if (pos.y < start.y - epsilon)
                {
                    if (right->pos.y > start.y + epsilon)
                    {
                        return pos.x + (start.y - pos.y) * (right->pos.x - pos.x) /
                                           (right->pos.y - pos.y);
                    }
                    else if (right->pos.y < start.y - epsilon || onTop == -1)
                    {
                        return NAN;
                    }
                    else
                    {
                        return right->pos.x;
                    }
                }
                else
                {
                    return NAN;
                }
            }

            /// <summary>
            /// 计算顶点 v 相对于耳朵某条封闭边的有符号距离，用于评估耳朵代价。
            /// </summary>
            /// <remarks>
            /// 顶点即使与边接触也视为有效，只要其边指向外侧；由于所有顶点都会在 EarCost
            /// 中处理，无需在此检查另一侧。
            /// </remarks>
            /// <param name="v">待评估的顶点。</param>
            /// <param name="unit">封闭边的单位方向。</param>
            /// <param name="epsilon">容差。</param>
            /// <returns>有符号距离。</returns>
            double SignedDist(VertItr v, vec2 unit, double epsilon) const
            {
                double d = determinant2x2(unit, v->pos - pos);
                if (std::abs(d) < epsilon)
                {
                    double dR = determinant2x2(unit, v->right->pos - pos);
                    if (std::abs(dR) > epsilon)
                        return dR;
                    double dL = determinant2x2(unit, v->left->pos - pos);
                    if (std::abs(dL) > epsilon)
                        return dL;
                }
                return d;
            }

            /// <summary>
            /// 计算顶点 v 落在当前耳朵内部时的代价。
            /// </summary>
            /// <param name="v">待评估的顶点。</param>
            /// <param name="openSide">耳朵开口边的单位方向。</param>
            /// <param name="epsilon">容差。</param>
            /// <returns>该顶点对应的代价。</returns>
            double Cost(VertItr v, vec2 openSide, double epsilon) const
            {
                double cost1 = std::min(SignedDist(v, rightDir, epsilon), SignedDist(v, left->rightDir, epsilon));

                const double openCost = determinant2x2(openSide, v->pos - right->pos);
                return std::min(cost1, openCost);
            }

            /// <summary>
            /// 按 Delaunay 条件为耳朵外的顶点计算代价，用于提高三角化质量。
            /// </summary>
            /// <param name="diff">顶点相对于耳朵中心的偏移。</param>
            /// <param name="scale">外接圆半径的缩放系数。</param>
            /// <param name="epsilon">容差。</param>
            /// <returns>代价，恒小于负 epsilon，不会影响有效性判断。</returns>
            static double DelaunayCost(vec2 diff, double scale, double epsilon)
            {
                return -epsilon - scale * glm::dot(diff, diff);
            }

            /// <summary>
            /// 计算当前耳朵的代价：检查是否有其他顶点落在耳朵内，并优先选择更尖的角。
            /// </summary>
            /// <remarks>
            /// 代价可看作一种距离度量：大于 epsilon 必定无效，小于负 epsilon 必定有效；
            /// 各类改进项被设计为总是小于负 epsilon，因此只影响优先级而不影响有效性。
            /// </remarks>
            /// <param name="epsilon">容差。</param>
            /// <param name="collider">用于快速筛选附近顶点的加速器。</param>
            /// <returns>耳朵代价；负值且远离 0 表示越安全。</returns>
            double EarCost(double epsilon, IdxCollider& collider) const
            {
                vec2         openSide = left->pos - right->pos;
                const vec2   center   = 0.5 * (left->pos + right->pos);
                const double scale    = 4 / glm::dot(openSide, openSide);
                const double radius   = glm::length(openSide) / 2;
                openSide              = glm::normalize(openSide);

                double totalCost = glm::dot(left->rightDir, rightDir) - 1 - epsilon;
                if (isCCW(pos, left->pos, right->pos, epsilon) == 0)
                {
                    // 先裁剪折角上的耳朵
                    return totalCost;
                }

                Box earBox = Box{vec3(center.x - radius, center.y - radius, 0),
                                 vec3(center.x + radius, center.y + radius, 0)};
                earBox.Union(vec3(pos, 0));
                collider.collider.Collisions(FETArrayView<const Box>(&earBox, 1),
                                             collider.ind);

                const int lid = left->mesh_idx;
                const int rid = right->mesh_idx;

                totalCost = transform_reduce(
                    countAt(0), countAt(collider.ind.size()), totalCost,
                    [](double a, double b)
                    { return std::max(a, b); },
                    [&](size_t i)
                    {
                        const VertItr test = collider.itr[collider.ind.get(i, true)];
                        if (!Clipped(test) && test->mesh_idx != mesh_idx &&
                            test->mesh_idx != lid &&
                            test->mesh_idx != rid)
                        { // 跳过重复顶点
                            double cost = Cost(test, openSide, epsilon);
                            if (cost < -epsilon)
                            {
                                cost = DelaunayCost(test->pos - center, scale, epsilon);
                            }
                            return cost;
                        }
                        return std::numeric_limits<double>::lowest();
                    });
                collider.ind.clear();
                return totalCost;
            }

            /// <summary>
            /// 调试用的空实现，用于在调试器中观察顶点。
            /// </summary>
            void PrintVert() const
            {
            }
        };

        /// <summary>
        /// 归一化向量；零长度时返回零向量而非 NaN。
        /// </summary>
        /// <param name="v">待归一化的向量。</param>
        /// <returns>单位向量或零向量。</returns>
        static vec2 SafeNormalize(vec2 v)
        {
            vec2 n = glm::normalize(v);
            return std::isfinite(n.x) ? n : vec2(0, 0);
        }

        /// <summary>
        /// 把两个顶点左右相连，并更新 left 的右方向。
        /// </summary>
        /// <remarks>
        /// Link 与 JoinPolygons 是仅有的修改环形链表结构的函数，因此能保证链表始终闭合。
        /// </remarks>
        /// <param name="left">左侧顶点。</param>
        /// <param name="right">右侧顶点。</param>
        static void Link(VertItr left, VertItr right)
        {
            left->right    = right;
            right->left    = left;
            left->rightDir = SafeNormalize(right->pos - left->pos);
        }

        /// <summary>
        /// 判断顶点是否已被裁剪：其右邻的左指针不再指向自己。
        /// </summary>
        /// <param name="v">待判断的顶点。</param>
        /// <returns>已裁剪时返回 true。</returns>
        static bool Clipped(VertItr v)
        {
            return v->right->left != v;
        }

        /// <summary>
        /// 遍历多边形中未被裁剪的顶点并对其执行 func。
        /// </summary>
        /// <param name="first">起始顶点。</param>
        /// <param name="func">对每个顶点执行的操作。</param>
        /// <returns>遍历结束后的顶点；多边形已退化时返回 end()。</returns>
        VertItrC Loop(VertItr first, std::function<void(VertItr)> func) const
        {
            VertItr v = first;
            do
            {
                if (Clipped(v))
                {
                    // 把 first 更新为未被裁剪的顶点，以便我们返回到它而不是
                    // 陷入无限循环。
                    first = v->right->left;
                    if (!Clipped(first))
                    {
                        v = first;
                        if (v->right == v->left)
                        {
                            return _polygon.end();
                        }
                        func(v);
                    }
                }
                else
                {
                    if (v->right == v->left)
                    {
                        return _polygon.end();
                    }
                    func(v);
                }
                v = v->right;
            } while (v != first);
            return v;
        }

        /// <summary>
        /// 裁剪一个耳朵：从环形链表中移除该顶点，并输出对应三角形。
        /// </summary>
        /// <param name="ear">待裁剪的耳朵顶点。</param>
        void ClipEar(VertItrC ear)
        {
            Link(ear->left, ear->right);
            if (ear->left->mesh_idx != ear->mesh_idx &&
                ear->mesh_idx != ear->right->mesh_idx &&
                ear->right->mesh_idx != ear->left->mesh_idx)
            {
                // 过滤掉拓扑退化项，它们可能在带孔多边形的劣质
                // 三角化中因顶点复制而形成。
                triangles_.push_back(
                    {ear->left->mesh_idx, ear->mesh_idx, ear->right->mesh_idx});
            }
            else
            {
                PRINT("Topological degenerate!");
            }
        }

        /// <summary>
        /// 若耳朵会产生退化三角形则提前裁剪；该函数递归处理因此退化的相邻顶点。
        /// </summary>
        /// <remarks>
        /// 裁剪可能使相邻顶点也退化，因此需要递归处理；凹的退化顶点不能被裁剪，
        /// 除非它具有短边。
        /// </remarks>
        /// <param name="ear">待检查的耳朵顶点。</param>
        void ClipIfDegenerate(VertItr ear)
        {
            if (Clipped(ear))
            {
                return;
            }
            if (ear->left == ear->right)
            {
                return;
            }
            if (ear->IsShort(_epsilon) ||
                (isCCW(ear->left->pos, ear->pos, ear->right->pos, _epsilon) == 0 &&
                 glm::dot(ear->left->pos - ear->pos, ear->right->pos - ear->pos) > 0 &&
                 ear->IsConvex(_epsilon)))
            {
                ClipEar(ear);
                ClipIfDegenerate(ear->left);
                ClipIfDegenerate(ear->right);
            }
        }

        /// <summary>
        /// 为输入多边形建立环形双向链表结构，并返回每个多边形的起始顶点。
        /// </summary>
        /// <param name="polys">输入多边形集合。</param>
        /// <returns>每个多边形的起始顶点。</returns>
        std::vector<VertItr> Initialize(const PolygonsIdx& polys)
        {
            std::vector<VertItr> starts;
            for (const SimplePolygonIdx& poly : polys)
            {
                auto vert = poly.begin();
                _polygon.push_back({vert->idx, 0.0, _earsQueue.end(), vert->pos});
                const VertItr first = std::prev(_polygon.end());

                _bBox.Union(first->pos);
                VertItr last = first;
                // 这不是真正的最右起点，而只是一个临时的
                // 任意顶点，用于标识每个多边形。
                starts.push_back(first);

                for (++vert; vert != poly.end(); ++vert)
                {
                    _bBox.Union(vert->pos);

                    _polygon.push_back({vert->idx, 0.0, _earsQueue.end(), vert->pos});
                    VertItr next = std::prev(_polygon.end());

                    Link(last, next);
                    last = next;
                }
                Link(last, first);
            }

            if (_epsilon < 0)
                _epsilon = _bBox.Scale() * kPrecision;

            // 略微多一些，因为每个孔洞可能额外产生两个三角形。
            triangles_.reserve(_polygon.size() + 2 * starts.size());
            return starts;
        }

        /// <summary>
        /// 在退化顶点被裁剪后，寻找每个多边形真正的起点，并计算其包围盒与面积。
        /// </summary>
        /// <param name="first">多边形的初始顶点。</param>
        void FindStart(VertItr first)
        {
            const vec2 origin = first->pos;

            VertItr start = first;
            double  maxX  = -std::numeric_limits<double>::infinity();
            Rect    bBox;
            // Kahan 求和
            double area             = 0;
            double areaCompensation = 0;

            auto AddPoint = [&](VertItr v)
            {
                bBox.Union(v->pos);
                const double area1 =
                    determinant2x2(v->pos - origin, v->right->pos - origin);
                const double t1 = area + area1;
                areaCompensation += (area - t1) + area1;
                area = t1;

                if (v->pos.x > maxX)
                {
                    maxX  = v->pos.x;
                    start = v;
                }
            };

            if (Loop(first, AddPoint) == _polygon.end())
            {
                // 若所有耳朵都已退化并被裁剪，则没有多边形剩余。
                return;
            }

            area += areaCompensation;
            const vec2   size    = bBox.Size();
            const double minArea = _epsilon * std::max(size.x, size.y);

            if (std::isfinite(maxX) && area < -minArea)
            {
                _holes.insert(start);
                _hole2BBox.insert({start, bBox});
            }
            else
            {
                _simples.push_back(start);
                if (area > minArea)
                {
                    _outers.push_back(start);
                }
            }
        }

        /// <summary>
        /// 为孔洞打通 keyhole，把它连接到某个外轮廓上。
        /// </summary>
        /// <param name="start">孔洞的起始顶点。</param>
        void CutKeyhole(const VertItr start)
        {
            const Rect bBox      = _hole2BBox[start];
            const int  onTop     = start->pos.y >= bBox.max.y - _epsilon   ? 1
                                   : start->pos.y <= bBox.min.y + _epsilon ? -1
                                                                           : 0;
            VertItr    connector = _polygon.end();

            auto CheckEdge = [&](VertItr edge)
            {
                const double x = edge->InterpY2X(start->pos, onTop, _epsilon);
                if (std::isfinite(x) && start->InsideEdge(edge, _epsilon, true) &&
                    (connector == _polygon.end() ||
                     isCCW({x, start->pos.y}, connector->pos, connector->right->pos,
                           _epsilon) == 1 ||
                     (connector->pos.y < edge->pos.y
                          ? edge->InsideEdge(connector, _epsilon, false)
                          : !connector->InsideEdge(edge, _epsilon, false))))
                {
                    connector = edge;
                }
            };

            for (const VertItr first : _outers)
            {
                Loop(first, CheckEdge);
            }

            if (connector == _polygon.end())
            {
                PRINT("hole did not find an outer contour!");
                _simples.push_back(start);
                return;
            }

            connector = FindCloserBridge(start, connector);

            JoinPolygons(start, connector);
        }

        /// <summary>
        /// 把 keyhole 的初始连接点细化为最终连接点：在包含最佳连线的三角形内
        /// 搜索凹顶点。
        /// </summary>
        /// <param name="start">孔洞的起始顶点。</param>
        /// <param name="edge">初始连接边。</param>
        /// <returns>更合适的连接顶点。</returns>
        VertItr FindCloserBridge(VertItr start, VertItr edge)
        {
            VertItr connector =
                edge->pos.x < start->pos.x          ? edge->right
                : edge->right->pos.x < start->pos.x ? edge
                : edge->right->pos.y - start->pos.y > start->pos.y - edge->pos.y
                    ? edge
                    : edge->right;
            if (glm::abs(connector->pos.y - start->pos.y) <= _epsilon)
            {
                return connector;
            }
            const double above = connector->pos.y > start->pos.y ? 1 : -1;

            auto CheckVert = [&](VertItr vert)
            {
                const double inside =
                    above * isCCW(start->pos, vert->pos, connector->pos, _epsilon);
                if (vert->pos.x > start->pos.x - _epsilon &&
                    vert->pos.y * above > start->pos.y * above - _epsilon &&
                    (inside > 0 || (inside == 0 && vert->pos.x < connector->pos.x)) &&
                    vert->InsideEdge(edge, _epsilon, true) && vert->IsReflex(_epsilon))
                {
                    connector = vert;
                }
            };

            for (const VertItr first : _outers)
            {
                Loop(first, CheckVert);
            }

            return connector;
        }

        /// <summary>
        /// 在孔洞起点与外轮廓连接点之间建立 keyhole：复制两个顶点并重新连接。
        /// </summary>
        /// <param name="start">孔洞的起始顶点。</param>
        /// <param name="connector">外轮廓上的连接顶点。</param>
        void JoinPolygons(VertItr start, VertItr connector)
        {
            _polygon.push_back(*start);
            const VertItr newStart = std::prev(_polygon.end());
            _polygon.push_back(*connector);
            const VertItr newConnector = std::prev(_polygon.end());

            start->right->left     = newStart;
            connector->left->right = newConnector;
            Link(start, connector);
            Link(newConnector, newStart);

            ClipIfDegenerate(start);
            ClipIfDegenerate(newStart);
            ClipIfDegenerate(connector);
            ClipIfDegenerate(newConnector);
        }

        /// <summary>
        /// 重新计算顶点 v 作为耳朵的代价，并把它更新到优先队列中。
        /// </summary>
        /// <param name="v">待处理的顶点。</param>
        /// <param name="collider">用于加速代价计算的顶点加速器。</param>
        void ProcessEar(VertItr v, IdxCollider& collider)
        {
            if (v->ear != _earsQueue.end())
            {
                _earsQueue.erase(v->ear);
                v->ear = _earsQueue.end();
            }
            if (v->IsShort(_epsilon))
            {
                v->cost = kBest;
                v->ear  = _earsQueue.insert(v);
            }
            else if (v->IsConvex(2 * _epsilon))
            {
                v->cost = v->EarCost(_epsilon, collider);
                v->ear  = _earsQueue.insert(v);
            }
            else
            {
                v->cost = 1; // 不使用，仅用于在调试中标记凹顶点
            }
        }

        /// <summary>
        /// 为当前多边形的所有顶点建立 FECollider，并让每个包围盒外扩 epsilon。
        /// </summary>
        /// <param name="start">多边形的起始顶点。</param>
        /// <returns>顶点加速器。</returns>
        IdxCollider VertCollider(VertItr start) const
        {
            Boxs                 vertBox;
            FETArray<uint32_t>     vertMorton;
            std::vector<VertItr> itr;
            const Box            box(vec3(_bBox.min, 0), vec3(_bBox.max, 0));

            Loop(start, [&vertBox, &vertMorton, &itr, &box, this](VertItr v)
                 {
                itr.push_back(v);
                const vec3 pos(v->pos, 0);
                vertBox.push_back({pos - _epsilon, pos + _epsilon});
                vertMorton.push_back(FECollider::MortonCode(pos, box)); });

            if (itr.empty())
            {
                return {FECollider(), itr};
            }

            const int   numVert = (int)itr.size();
            FETArray<int> vertNew2Old(numVert);
            sequence(vertNew2Old.begin(), vertNew2Old.end());

            stable_sort(vertNew2Old.begin(), vertNew2Old.end(),
                        [&vertMorton](const int a, const int b)
                        {
                            return vertMorton[a] < vertMorton[b];
                        });
            permute(vertMorton, vertNew2Old);
            permute(vertBox, vertNew2Old);
            permute(itr, vertNew2Old);

            return {FECollider(vertBox, vertMorton), itr};
        }

        /// <summary>
        /// 单个简单多边形的主 Ear-clipping 循环；调用前所有孔洞均已打通。
        /// </summary>
        /// <param name="start">多边形的起始顶点。</param>
        void TriangulatePoly(VertItr start)
        {
            ZoneScoped;

            IdxCollider vertCollider = VertCollider(start);

            if (vertCollider.itr.empty())
            {
                PRINT("Empty poly");
                return;
            }

            // 简单多边形生成的三角形数总比顶点数少两个。
            int numTri = -2;
            _earsQueue.clear();

            auto QueueVert = [&](VertItr v)
            {
                ProcessEar(v, vertCollider);
                ++numTri;
                v->PrintVert();
            };

            VertItrC v = Loop(start, QueueVert);
            if (v == _polygon.end())
                return;
            dump(v);

            while (numTri > 0)
            {
                const qItr ear = _earsQueue.begin();
                if (ear != _earsQueue.end())
                {
                    v = *ear;
                    // 代价应始终为负，通常小于 -epsilon。
                    v->PrintVert();
                    _earsQueue.erase(ear);
                }
                else
                {
                    PRINT("No ear found!");
                }

                ClipEar(v);
                --numTri;

                ProcessEar(v->left, vertCollider);
                ProcessEar(v->right, vertCollider);
                // 这是一个备用顶点，在队列为空（多边形几何上非法）
                // 时使用，以保证流形性。
                v = v->right;
            }

            DEBUG_ASSERT(v->right == v->left, logicErr, "Triangulator error!");
            PRINT("Finished poly");
        }

        /// <summary>
        /// 调试用的空实现，用于在调试器中放置断点。
        /// </summary>
        /// <param name="start">调试观察的顶点。</param>
        void dump(VertItrC start) const
        {
            (void*)&start;
        }
    };

    /// <summary>
    /// 三角化一组 epsilon 有效多边形；若输入不满足 epsilon 有效性，结果可能重叠，
    /// 但始终返回与输入边方向一致的流形结果。
    /// </summary>
    /// <param name="polys">多边形集合，按逆时针绕向组织，可包含多个多边形与孔洞；
    /// 其中带有二维投影坐标以及指回原始顶点的索引。</param>
    /// <param name="epsilon">epsilon 值，界定输入的不确定度。</param>
    /// <returns>引用原始顶点索引的三角形。</returns>
    ArrayIVec3 TriangulateIdx(const PolygonsIdx& polys, double epsilon)
    {
        std::vector<ivec3> triangles;
        double             updatedEpsilon = epsilon;

        // 快速路径
        if (IsConvex(polys, epsilon))
        {
            triangles = TriangulateConvex(polys);
        }
        else
        {
            EarClip triangulator(polys, epsilon);
            triangles      = triangulator.Triangulate();
            updatedEpsilon = triangulator.GetPrecision();
        }
        return triangles;
    }

    /// <summary>
    /// 三角化一组 epsilon 有效多边形；若输入不满足 epsilon 有效性，结果可能重叠，
    /// 但始终返回与输入边方向一致的流形结果。
    /// </summary>
    /// <param name="polygons">多边形集合，按逆时针绕向组织，可包含多个多边形与孔洞。</param>
    /// <param name="epsilon">epsilon 值，界定输入的不确定度。</param>
    /// <returns>引用原始多边形点顺序的三角形。</returns>
    ArrayIVec3 Triangulate(const Polygons& polygons, double epsilon)
    {
        int         idx = 0;
        PolygonsIdx polygonsIndexed;
        for (const auto& poly : polygons)
        {
            SimplePolygonIdx simpleIndexed;
            for (const vec2& polyVert : poly)
            {
                simpleIndexed.push_back({polyVert, idx++});
            }
            polygonsIndexed.push_back(simpleIndexed);
        }
        return TriangulateIdx(polygonsIndexed, epsilon);
    }

    /// <summary>
    /// 返回二维多边形算法的全局执行参数。
    /// </summary>
    /// <returns>执行参数的引用。</returns>
    ExecutionParams& PolygonParams()
    {
        return params;
    }

}

/// sort

namespace   FE
{
    constexpr uint32_t kNoCode = 0xFFFFFFFFu;

    /// <summary>
    /// 计算顶点相对于包围盒的 Morton code；NaN 顶点返回 kNoCode 以排到末尾。
    /// </summary>
    /// <param name="position">顶点坐标。</param>
    /// <param name="bBox">参考包围盒。</param>
    /// <returns>Morton code。</returns>
    uint32_t MortonCode(vec3 position, Box bBox)
    {
        // 未被引用的 _vertices 被标记为 NaN，这会把它们排到末尾
        // （Morton code 只使用 32 位中的前 30 位）。
        if (std::isnan(position.x))
            return kNoCode;

        return FECollider::MortonCode(position, bBox);
    }

    /// <summary>
    /// 并行仿函数：按索引映射就地重映射半边的两个端点。
    /// </summary>
    struct Reindex
    {
        FETArrayView<const int> indexInv;

        /// <summary>
        /// 重映射单条半边的起点与终点；已删除的半边直接返回。
        /// </summary>
        /// <param name="edge">待重映射的半边。</param>
        void operator()(Halfedge& edge)
        {
            if (edge._startVert < 0)
                return;
            edge._startVert = indexInv[edge._startVert];
            edge._endVert   = indexInv[edge._endVert];
        }
    };

    /// <summary>
    /// 并行仿函数：标记被三角形引用的属性顶点，保留供后续压缩。
    /// </summary>
    struct MarkProp
    {
        FETArrayView<int> keep;
        /// <summary>
        /// 把该三角形的三个属性顶点标记为保留。
        /// </summary>
        /// <param name="triProp">三角形的属性顶点索引。</param>
        void operator()(ivec3 triProp)
        {
            for (const int i : {0, 1, 2})
            {
                reinterpret_cast<std::atomic<int>*>(&keep[triProp[i]])->store(1, std::memory_order_relaxed);
            }
        }
    };

    /// <summary>
    /// 并行仿函数：按映射就地重映射三角形的属性顶点索引。
    /// </summary>
    struct ReindexProps
    {
        FETArrayView<const int> old2new;

        /// <summary>
        /// 重映射一个三角形的三个属性顶点索引。
        /// </summary>
        /// <param name="triProp">待重映射的属性顶点索引。</param>
        void operator()(ivec3& triProp)
        {
            for (const int i : {0, 1, 2})
            {
                triProp[i] = old2new[triProp[i]];
            }
        }
    };

    /// <summary>
    /// 并行仿函数：把旧网格中的一个面复制到新面，并重映射其配对半边关系。
    /// </summary>
    struct ReindexFace
    {
        FETArrayView<Halfedge>       halfedge;
        FETArrayView<vec4>           halfedgeTangent;
        FETArrayView<const Halfedge> oldHalfedge;
        FETArrayView<const vec4>     oldHalfedgeTangent;
        FETArrayView<const int>      faceNew2Old;
        FETArrayView<const int>      faceOld2New;

        /// <summary>
        /// 复制并重映射第 newFace 个面及其切线数据。
        /// </summary>
        /// <param name="newFace">新网格中的面索引。</param>
        void operator()(int newFace)
        {
            const int oldFace = faceNew2Old[newFace];
            for (const int i : {0, 1, 2})
            {
                const int oldEdge    = 3 * oldFace + i;
                Halfedge  edge       = oldHalfedge[oldEdge];
                const int pairedFace = edge._pairedHalfedge / 3;
                const int offset     = edge._pairedHalfedge - 3 * pairedFace;
                edge._pairedHalfedge = 3 * faceOld2New[pairedFace] + offset;
                const int newEdge    = 3 * newFace + i;
                halfedge[newEdge]    = edge;
                if (!oldHalfedgeTangent.empty())
                {
                    halfedgeTangent[newEdge] = oldHalfedgeTangent[oldEdge];
                }
            }
        }
    };

    template<typename Precision, typename I>
    /// <summary>
    /// 通过合并容差内的开放边顶点，尽量把 MeshGL 变为流形。
    /// </summary>
    /// <typeparam name="Precision">顶点坐标精度。</typeparam>
    /// <typeparam name="I">索引类型。</typeparam>
    /// <param name="mesh">待处理的网格，函数会更新其 mergeFromVert 与 mergeToVert。</param>
    /// <returns>发生了合并时返回 true，网格原本就是流形时返回 false。</returns>
    /// <remarks>
    /// 这是尽力而为的辅助函数，结果不保证是流形；主要用于多材质网格在文件格式往返
    /// 中丢失合并信息的情形。
    /// </remarks>
    bool MergeMeshGLP(MeshGLP<Precision, I>& mesh)
    {
        ZoneScoped;
        std::multiset<std::pair<int, int>> openEdges;

        std::vector<int> merge(mesh.NumVert());
        std::iota(merge.begin(), merge.end(), 0);
        for (size_t i = 0; i < mesh.mergeFromVert.size(); ++i)
        {
            merge[mesh.mergeFromVert[i]] = (int)mesh.mergeToVert[i];
        }

        const auto numVert = (int)mesh.NumVert();
        const auto numTri  = (int)mesh.NumTri();
        const int  next[3] = {1, 2, 0};
        for (int tri = 0; tri < numTri; ++tri)
        {
            for (int i : {0, 1, 2})
            {
                auto edge = std::make_pair(merge[mesh.triVerts[3 * tri + next[i]]],
                                           merge[mesh.triVerts[3 * tri + i]]);
                auto it   = openEdges.find(edge);
                if (it == openEdges.end())
                {
                    std::swap(edge.first, edge.second);
                    openEdges.insert(edge);
                }
                else
                {
                    openEdges.erase(it);
                }
            }
        }
        if (openEdges.empty())
        {
            return false;
        }
        const auto numOpenVert = openEdges.size();
        Ints       openVerts(numOpenVert);
        int        ix = 0;
        for (const auto& edge : openEdges)
        {
            const int vert  = edge.first;
            openVerts[ix++] = vert;
        }
        FETArray<Precision> vertPropD(mesh.vertProperties);
        Box               bBox;
        for (const int i : {0, 1, 2})
        {
            auto iPos =
                StridedRange(vertPropD.begin() + i, vertPropD.end(), mesh.numProp);
            auto minMax = FE::transform_reduce(
                iPos.begin(), iPos.end(),
                std::make_pair(std::numeric_limits<double>::infinity(),
                               -std::numeric_limits<double>::infinity()),
                [](auto a, auto b)
                {
                    return std::make_pair(std::min(a.first, b.first), std::max(a.second, b.second));
                },
                [](double f)
                {
                    return std::make_pair(f, f);
                });
            bBox.min[i] = minMax.first;
            bBox.max[i] = minMax.second;
        }

        const double tolerance = std::max(static_cast<double>(mesh.tolerance),
                                          (std::is_same<Precision, float>::value
                                               ? std::numeric_limits<float>::epsilon()
                                               : kPrecision) *
                                              bBox.Scale());

        auto             policy = autoPolicy(numOpenVert, (size_t)1e5);
        Boxs             vertBox(numOpenVert);
        FETArray<uint32_t> vertMorton(numOpenVert);

        for_each_n(policy, countAt(0), numOpenVert,
                   [&vertMorton, &vertBox, &openVerts, &bBox, &mesh, tolerance](size_t i)
                   {
                       int vert = openVerts[i];

                       const vec3 center(mesh.vertProperties[mesh.numProp * vert],
                                         mesh.vertProperties[mesh.numProp * vert + 1],
                                         mesh.vertProperties[mesh.numProp * vert + 2]);

                       vertBox[i].min = center - tolerance / 2.0;
                       vertBox[i].max = center + tolerance / 2.0;

                       vertMorton[i] = MortonCode(center, bBox);
                   });

        Ints vertNew2Old(numOpenVert);
        sequence(vertNew2Old.begin(), vertNew2Old.end());

        stable_sort(vertNew2Old.begin(), vertNew2Old.end(),
                    [&vertMorton](const int& a, const int& b)
                    {
                        return vertMorton[a] < vertMorton[b];
                    });

        permute(vertMorton, vertNew2Old);
        permute(vertBox, vertNew2Old);
        permute(openVerts, vertNew2Old);
        FECollider      collider(vertBox, vertMorton);
        FESparseIndices toMerge = collider.Collisions<true>(vertBox.cview());

        UnionFind<> uf(numVert);
        for (size_t i = 0; i < mesh.mergeFromVert.size(); ++i)
        {
            uf.unionXY(static_cast<int>(mesh.mergeFromVert[i]),
                       static_cast<int>(mesh.mergeToVert[i]));
        }
        for (size_t i = 0; i < toMerge.size(); ++i)
        {
            uf.unionXY(openVerts[toMerge.get(i, false)],
                       openVerts[toMerge.get(i, true)]);
        }

        mesh.mergeToVert.clear();
        mesh.mergeFromVert.clear();
        for (size_t v = 0; v < numVert; ++v)
        {
            const UnionFind<>::IType mergeTo = uf.find((UnionFind<>::IType)v);
            if (mergeTo != v)
            {
                mesh.mergeFromVert.push_back((I)v);
                mesh.mergeToVert.push_back(mergeTo);
            }
        }

        return true;
    }

    /// <summary>
    /// 在 _halfedge 填充完成后，可调用此函数来创建
    /// 其余内部数据结构。此函数还会移除被标记为
    /// 待移除的顶点与 _halfedges（NaN 顶点和 -1 _halfedges）。
    /// </summary>
    void FEManifold::Impl::Finish()
    {
        if (_halfedge.size() == 0)
            return;

        CalculateBBox();
        SetEpsilon(_epsilon);
        if (!_bBox.IsFinite())
        {
            /// bbox 非有限:区分"输入含 NaN/Inf"(应上报错误)与"几何退化到空"(正常)
            MarkFailure(IsFinite() ? Error::NoError : Error::NonFiniteVertex);
            return;
        }

        SortVerts();
        Boxs             faceBox;
        FETArray<uint32_t> faceMorton;
        GetFaceBoxMorton(faceBox, faceMorton);
        SortFaces(faceBox, faceMorton);
        if (_halfedge.size() == 0)
            return;
        CompactProps();

        DEBUG_ASSERT(_halfedge.size() % 6 == 0, topologyErr,
                     "Not an even number of faces after sorting faces!");

        DEBUG_ASSERT(_meshRelation.triRef.size() == NumTri() ||
                         _meshRelation.triRef.size() == 0,
                     logicErr, "Mesh Relation doesn't fit!");
        DEBUG_ASSERT(_faceNormal.size() == NumTri() || _faceNormal.size() == 0,
                     logicErr,
                     "faceNormal size = " + std::to_string(_faceNormal.size()) +
                         ", NumTri = " + std::to_string(NumTri()));
        CalculateNormals();
        _collider = FECollider(faceBox, faceMorton);

        DEBUG_ASSERT(Is2Manifold(), logicErr, "mesh is not 2-manifold!");
    }

    /// <summary>
    /// 依据 Morton code 对 _vertices 排序。
    /// </summary>
    void FEManifold::Impl::SortVerts()
    {
        ZoneScoped;
        const auto       numVert = NumVert();
        FETArray<uint32_t> vertMorton(numVert);
        auto             policy = autoPolicy(numVert, (size_t)1e5);
        for_each_n(policy, countAt(0), numVert, [this, &vertMorton](size_t vert)
                   { vertMorton[vert] = MortonCode(_vertPos[vert], _bBox); });

        Ints vertNew2Old(numVert);
        sequence(vertNew2Old.begin(), vertNew2Old.end());

        stable_sort(vertNew2Old.begin(), vertNew2Old.end(),
                    [&vertMorton](const int& a, const int& b)
                    {
                        return vertMorton[a] < vertMorton[b];
                    });

        ReindexVerts(vertNew2Old, numVert);

        // 顶点通过 NaN 被标记为待移除，并赋予 kNoCode 以排到
        // 末尾，从而可以被移除。
        const auto newNumVert = std::find_if(vertNew2Old.begin(), vertNew2Old.end(),
                                             [&vertMorton](const int vert)
                                             {
                                                 return vertMorton[vert] == kNoCode;
                                             }) -
                                vertNew2Old.begin();

        vertNew2Old.resize(newNumVert);
        permute(_vertPos, vertNew2Old);

        if (_vertNormal.size() == numVert)
        {
            permute(_vertNormal, vertNew2Old);
        }
    }

    /// <summary>
    /// 依据映射 vertNew2Old 把 _halfedges 更新为指向新的顶点索引。
    /// 该映射可能是子集，因此同时给出了
    /// 原始顶点总数。
    /// </summary>
    void FEManifold::Impl::ReindexVerts(const Ints& vertNew2Old,
                                      size_t      oldNumVert)
    {
        ZoneScoped;
        Ints vertOld2New(oldNumVert);
        scatter(countAt(0), countAt(NumVert()), vertNew2Old.begin(), vertOld2New.begin());
        for_each(autoPolicy(oldNumVert, (size_t)1e5), _halfedge.begin(), _halfedge.end(), Reindex({vertOld2New}));
    }

    /// <summary>
    /// 移除未被引用的属性顶点并重新索引 triProperties。
    /// </summary>
    void FEManifold::Impl::CompactProps()
    {
        ZoneScoped;
        if (_meshRelation.numProp == 0)
            return;

        const auto numVerts = _meshRelation.properties.size() / _meshRelation.numProp;
        Ints       keep(numVerts, 0);
        auto       policy = autoPolicy(numVerts, (size_t)1e5);

        for_each(policy, _meshRelation.triProperties.cbegin(), _meshRelation.triProperties.cend(), MarkProp({keep}));
        Ints propOld2New(numVerts + 1, 0);
        inclusive_scan(keep.begin(), keep.end(), propOld2New.begin() + 1);

        FETArray<double> oldProp     = _meshRelation.properties;
        const int      numVertsNew = propOld2New[numVerts];
        const int      numProp     = _meshRelation.numProp;
        auto&          properties  = _meshRelation.properties;
        properties.resize(numProp * numVertsNew);
        for_each_n(
            policy, countAt(0), numVerts, [&properties, &oldProp, &propOld2New, &keep, &numProp](const int oldIdx)
            {
            if (keep[oldIdx] == 0) return;
            for (int p = 0; p < numProp; ++p)
            {
                properties[propOld2New[oldIdx] * numProp + p] =   oldProp[oldIdx * numProp + p];
            } });
        for_each_n(policy, _meshRelation.triProperties.begin(), NumTri(), ReindexProps({propOld2New}));
    }

    /// <summary>
    /// 分别用 _faces 的包围盒和 Morton code 填充
    /// 输入的 faceBox 与 faceMorton。Morton code 基于
    /// 包围盒的中心计算。
    /// </summary>
    void FEManifold::Impl::GetFaceBoxMorton(Boxs& faceBox, FETArray<uint32_t>& faceMorton) const
    {
        ZoneScoped;
        faceBox.resize(NumTri());
        faceMorton.resize(NumTri());
        for_each_n(autoPolicy(NumTri(), (size_t)1e5), countAt(0), NumTri(),
                   [this, &faceBox, &faceMorton](size_t face)
                   {
                       // 被移除的三角形通过其所有 _halfedges 的 _pairedHalfedge
                       // = -1 来标记，这会把它们排到末尾（Morton code 只
                       // 使用 32 位中的前 30 位）。
                       if (_halfedge[3 * face]._pairedHalfedge < 0)
                       {
                           faceMorton[face] = kNoCode;
                           return;
                       }

                       vec3 center(0.0);

                       for (const int i : {0, 1, 2})
                       {
                           const vec3 pos = _vertPos[_halfedge[3 * face + i]._startVert];
                           center += pos;
                           faceBox[face].Union(pos);
                       }
                       center /= 3;

                       faceMorton[face] = MortonCode(center, _bBox);
                   });
    }

    /// <summary>
    /// 依据输入的 Morton code 对本流形的 _faces 排序。
    /// 包围盒与 Morton code 数组也会相应地一起排序。
    /// </summary>
    void FEManifold::Impl::SortFaces(Boxs& faceBox, FETArray<uint32_t>& faceMorton)
    {
        ZoneScoped;
        Ints faceNew2Old(NumTri());
        sequence(faceNew2Old.begin(), faceNew2Old.end());

        stable_sort(faceNew2Old.begin(), faceNew2Old.end(),
                    [&faceMorton](const int& a, const int& b)
                    {
                        return faceMorton[a] < faceMorton[b];
                    });

        // 三角形通过 _pairedHalfedge = -1 被标记为待移除，并赋予 kNoCode
        // 以排到末尾，从而可以被移除。
        const auto newNumTri = std::find_if(faceNew2Old.begin(), faceNew2Old.end(),
                                            [&faceMorton](const int face)
                                            {
                                                return faceMorton[face] == kNoCode;
                                            }) -
                               faceNew2Old.begin();
        faceNew2Old.resize(newNumTri);

        permute(faceMorton, faceNew2Old);
        permute(faceBox, faceNew2Old);
        GatherFaces(faceNew2Old);
    }

    /// <summary>
    /// 通过从另一个流形（由 oldHalfedge 给出）复制一组 _faces，
    /// 为本流形创建 _halfedge 向量。输入的 faceNew2Old 指定了
    /// 要收集进来的旧 _faces。
    /// </summary>
    void FEManifold::Impl::GatherFaces(const Ints& faceNew2Old)
    {
        ZoneScoped;
        const auto numTri = faceNew2Old.size();
        if (_meshRelation.triRef.size() == NumTri())
            permute(_meshRelation.triRef, faceNew2Old);
        if (_meshRelation.triProperties.size() == NumTri())
            permute(_meshRelation.triProperties, faceNew2Old);
        if (_faceNormal.size() == NumTri())
            permute(_faceNormal, faceNew2Old);

        FETArray<Halfedge> oldHalfedge(std::move(_halfedge));
        FETArray<vec4>     oldHalfedgeTangent(std::move(_halfedgeTangent));
        Ints             faceOld2New(oldHalfedge.size() / 3);
        auto             policy = autoPolicy(numTri, (size_t)1e5);
        scatter(countAt(0_uz), countAt(numTri), faceNew2Old.begin(), faceOld2New.begin());

        _halfedge.resize(3 * numTri);
        if (oldHalfedgeTangent.size() != 0)
            _halfedgeTangent.resize(3 * numTri);
        for_each_n(policy, countAt(0), numTri, ReindexFace({_halfedge, _halfedgeTangent, oldHalfedge, oldHalfedgeTangent, faceNew2Old, faceOld2New}));
    }

    void FEManifold::Impl::GatherFaces(const Impl& old, const Ints& faceNew2Old)
    {
        ZoneScoped;
        const auto numTri = faceNew2Old.size();

        _meshRelation.triRef.resize(numTri);
        gather(faceNew2Old.begin(), faceNew2Old.end(),
               old._meshRelation.triRef.begin(), _meshRelation.triRef.begin());

        for (const auto& pair : old._meshRelation.meshIDtransform)
        {
            _meshRelation.meshIDtransform[pair.first] = pair.second;
        }

        if (old._meshRelation.triProperties.size() > 0)
        {
            _meshRelation.triProperties.resize(numTri);
            gather(faceNew2Old.begin(), faceNew2Old.end(),
                   old._meshRelation.triProperties.begin(),
                   _meshRelation.triProperties.begin());
            _meshRelation.numProp    = old._meshRelation.numProp;
            _meshRelation.properties = old._meshRelation.properties;
        }

        if (old._faceNormal.size() == old.NumTri())
        {
            _faceNormal.resize(numTri);
            gather(faceNew2Old.begin(), faceNew2Old.end(), old._faceNormal.begin(),
                   _faceNormal.begin());
        }

        Ints faceOld2New(old.NumTri());
        scatter(countAt(0_uz), countAt(numTri), faceNew2Old.begin(),
                faceOld2New.begin());

        _halfedge.resize(3 * numTri);
        if (old._halfedgeTangent.size() != 0)
            _halfedgeTangent.resize(3 * numTri);
        for_each_n(autoPolicy(numTri, (size_t)1e5), countAt(0), numTri,
                   ReindexFace({_halfedge, _halfedgeTangent, old._halfedge,
                                old._halfedgeTangent, faceNew2Old, faceOld2New}));
    }

    /// <summary>
    /// 更新 mergeFromVert 与 mergeToVert，以尽量生成流形实体。
    /// </summary>
    /// <returns>发生了合并时返回 true，原本就是流形时返回 false。</returns>
    /// <remarks>
    /// 在容差内合并开放边顶点，并保留已有的合并向量。结果不保证是流形：
    /// 若构造出的 FEManifold 不是流形，会报告错误状态。
    /// </remarks>
    template<>
    bool MeshGL::Merge()
    {
        return MergeMeshGLP(*this);
    }

    /// <summary>
    /// 更新 mergeFromVert 与 mergeToVert，以尽量生成流形实体（MeshGL64 版本）。
    /// </summary>
    /// <returns>发生了合并时返回 true，原本就是流形时返回 false。</returns>
    template<>
    bool MeshGL64::Merge()
    {
        return MergeMeshGLP(*this);
    }
}
