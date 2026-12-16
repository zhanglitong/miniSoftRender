
#include    <limits>

#include    "./FEImpl.h"
#include    "./FEParallel.h"

namespace   FE
{
    using CViewVec3     = FETArrayView<const vec3>;
    using ViewIVec3     = FETArrayView<ivec3>;
    using ViewDouble    = FETArrayView<double>;
    using ViewUint8     = FETArrayView<uint8_t>;
    using CViewDouble   = FETArrayView<const double>;
    using CViewHalfedge = FETArrayView<const Halfedge>;

    /// <summary>
    /// 为每个三角形累加顶点曲率所需数据的并行仿函数
    /// </summary>
    struct CurvatureAngles
    {
        ViewDouble    meanCurvature;
        ViewDouble    gaussianCurvature;
        ViewDouble    area;
        ViewDouble    degree;
        CViewHalfedge halfedge;
        CViewVec3     vertPos;
        CViewVec3     triNormal;

        /// <summary>
        /// 累加三角形三个顶点处的平均曲率、高斯曲率与面积
        /// </summary>
        /// <param name="tri">三角形索引</param>
        void operator()(size_t tri)
        {
            vec3 edge[3];
            vec3 edgeLength(0.0);
            for (int i : {0, 1, 2})
            {
                const int _startVert = halfedge[3 * tri + i]._startVert;
                const int _endVert   = halfedge[3 * tri + i]._endVert;
                edge[i]              = vertPos[_endVert] - vertPos[_startVert];
                edgeLength[i]        = glm::length(edge[i]);
                edge[i] /= edgeLength[i];
                const int    neighborTri = halfedge[3 * tri + i]._pairedHalfedge / 3;
                const double dihedral    = 0.25 * edgeLength[i] * std::asin(glm::dot(glm::cross(triNormal[tri], triNormal[neighborTri]), edge[i]));
                atomicAdd(meanCurvature[_startVert], dihedral);
                atomicAdd(meanCurvature[_endVert], dihedral);
                atomicAdd(degree[_startVert], 1.0);
            }

            vec3 phi;
            phi[0]             = std::acos(-glm::dot(edge[2], edge[0]));
            phi[1]             = std::acos(-glm::dot(edge[0], edge[1]));
            phi[2]             = kPi - phi[0] - phi[1];
            const double area3 = edgeLength[0] * edgeLength[1] * glm::length(glm::cross(edge[0], edge[1])) / 6;

            for (int i : {0, 1, 2})
            {
                const int vert = halfedge[3 * tri + i]._startVert;
                atomicAdd(gaussianCurvature[vert], -phi[i]);
                atomicAdd(area[vert], area3);
            }
        }
    };

    /// <summary>
    /// 按新的属性布局重建属性顶点并写入曲率结果的并行仿函数
    /// </summary>
    struct UpdateProperties
    {
        ViewIVec3  triProp;
        ViewDouble properties;
        ViewUint8  counters;

        CViewDouble   oldProperties;
        CViewHalfedge halfedge;
        CViewDouble   meanCurvature;
        CViewDouble   gaussianCurvature;
        const int     oldNumProp;
        const int     numProp;
        const int     gaussianIdx;
        const int     meanIdx;

        /// <summary>
        /// 将旧属性与曲率结果写入新的属性顶点数组
        /// </summary>
        /// <param name="tri">三角形索引</param>
        void operator()(const size_t tri)
        {
            for (const int i : {0, 1, 2})
            {
                const int vert = halfedge[3 * tri + i]._startVert;
                if (oldNumProp == 0)
                {
                    triProp[tri][i] = vert;
                }
                const int propVert = triProp[tri][i];

                auto old = std::atomic_exchange(
                    reinterpret_cast<std::atomic<uint8_t>*>(&counters[propVert]),
                    static_cast<uint8_t>(1));
                if (old == 1)
                    continue;

                for (int p = 0; p < oldNumProp; ++p)
                {
                    properties[numProp * propVert + p] = oldProperties[oldNumProp * propVert + p];
                }

                if (gaussianIdx >= 0)
                {
                    properties[numProp * propVert + gaussianIdx] = gaussianCurvature[vert];
                }
                if (meanIdx >= 0)
                {
                    properties[numProp * propVert + meanIdx] = meanCurvature[vert];
                }
            }
        }
    };

    /// <summary>
    /// 校验半边配对关系是否合法的并行仿函数
    /// </summary>
    struct CheckHalfedges
    {
        CViewHalfedge _halfedges;

        /// <summary>
        /// 检查指定半边与其配对半边的顶点关系是否一致
        /// </summary>
        /// <param name="edge">半边索引</param>
        /// <returns>若该半边为占位或配对关系正确则返回 true</returns>
        bool operator()(size_t edge) const
        {
            const Halfedge halfedge = _halfedges[edge];
            if (halfedge._startVert == -1 || halfedge._endVert == -1)
                return true;
            if (halfedge._pairedHalfedge == -1)
                return false;

            const Halfedge paired = _halfedges[halfedge._pairedHalfedge];
            bool           good   = true;
            good &= paired._pairedHalfedge == static_cast<int>(edge);
            good &= halfedge._startVert != halfedge._endVert;
            good &= halfedge._startVert == paired._endVert;
            good &= halfedge._endVert == paired._startVert;
            return good;
        }
    };

    /// <summary>
    /// 校验三角形在其法线投影平面上是否为逆时针绕向的仿函数
    /// </summary>
    struct CheckCCW
    {
        CViewHalfedge _halfedges;
        CViewVec3     _vertPos;
        CViewVec3     _triNormal;
        const double  _tol;

        /// <summary>
        /// 检查指定面在法线投影下是否保持逆时针绕向
        /// </summary>
        /// <param name="face">面索引</param>
        /// <returns>若该面满足绕向条件则返回 true</returns>
        bool operator()(size_t face) const
        {
            if (_halfedges[3 * face]._pairedHalfedge < 0)
                return true;

            const mat2x3 projection = GetAxisAlignedProjection(_triNormal[face]);
            vec2         v[3];
            for (int i : {0, 1, 2})
                v[i] = projection * _vertPos[_halfedges[3 * face + i]._startVert];

            int  ccw   = isCCW(v[0], v[1], v[2], std::abs(_tol));
            bool check = _tol > 0 ? ccw >= 0 : ccw == 0;

            return check;
        }
    };

    /// <summary>
    /// 判断网格是否为三维流形结构，即所有半边均正确配对且数据一致
    /// </summary>
    /// <returns>若边表为空或所有半边均成对配对则返回 true</returns>
    bool FEManifold::Impl::IsManifold() const
    {
        if (_halfedge.size() == 0)
            return true;
        return all_of(countAt(0_uz), countAt(_halfedge.size()), CheckHalfedges({_halfedge}));
    }
    /// <summary>
    /// 判断网格是否为二维流形结构，即所有半边成对且不存在重边
    /// </summary>
    /// <returns>若边表为空或满足二维流形条件则返回 true</returns>
    bool FEManifold::Impl::Is2Manifold() const
    {
        if (_halfedge.size() == 0)
            return true;
        if (!IsManifold())
            return false;

        FETArray<Halfedge> halfedge(_halfedge);
        stable_sort(halfedge.begin(), halfedge.end());

        return all_of(
            countAt(0_uz), countAt(2 * NumEdge() - 1), [&halfedge](size_t edge)
            {
            const Halfedge h = halfedge[edge];
            if (h._startVert == -1 && h._endVert == -1 && h._pairedHalfedge == -1)
                return true;
            return h._startVert != halfedge[edge + 1]._startVert || h._endVert != halfedge[edge + 1]._endVert; });
    }
    /// <summary>
    /// 检查网格中是否存在自相交的三角形对
    /// </summary>
    /// <returns>若检测到自相交的三角形对则返回 true，否则返回 false</returns>
    bool FEManifold::Impl::IsSelfIntersecting() const
    {
        const double     epsilonSq = _epsilon * _epsilon;
        Boxs             faceBox;
        FETArray<uint32_t> faceMorton;
        GetFaceBoxMorton(faceBox, faceMorton);
        FESparseIndices collisions = _collider.Collisions<true>(faceBox.cview());

        /// const bool verbose = ManifoldParams().verbose;
        return !all_of(countAt(0), countAt(collisions.size()), [&](size_t ii)
                       {
            size_t x = collisions.get(ii, false);
            size_t y = collisions.get(ii, true);
            std::array<vec3, 3> tri_x, tri_y;
            for (int i : {0, 1, 2})
            {
                tri_x[i] = _vertPos[_halfedge[3 * x + i]._startVert];
                tri_y[i] = _vertPos[_halfedge[3 * y + i]._startVert];
            }
            // 若三角形 x 与 y 共享顶点,则返回 true 以跳过
            // 检查。我们将共享判据略微放宽,最多允许
            // epsilon 平方的距离
            for (int i : {0, 1, 2})
                for (int j : {0, 1, 2})
                    if (distance2(tri_x[i], tri_y[j]) <= epsilonSq) return true;

            if (distanceTriangleTriangleSquared(tri_x, tri_y) == 0.0)
            {
                // 尝试沿另一个面的法线移动三角形
                std::array<vec3, 3> tmp_x, tmp_y;
                for (int i : {0, 1, 2}) tmp_x[i] = tri_x[i] + _epsilon * _faceNormal[y];
                if (distanceTriangleTriangleSquared(tmp_x, tri_y) > 0.0) return true;
                for (int i : {0, 1, 2}) tmp_x[i] = tri_x[i] - _epsilon * _faceNormal[y];
                if (distanceTriangleTriangleSquared(tmp_x, tri_y) > 0.0) return true;
                for (int i : {0, 1, 2}) tmp_y[i] = tri_y[i] + _epsilon * _faceNormal[x];
                if (distanceTriangleTriangleSquared(tri_x, tmp_y) > 0.0) return true;
                for (int i : {0, 1, 2}) tmp_y[i] = tri_y[i] - _epsilon * _faceNormal[x];
                if (distanceTriangleTriangleSquared(tri_x, tmp_y) > 0.0) return true;

                return false;
            }
            return true; });
    }

    /// <summary>
    /// 判断所有三角形相对其保存的法线是否为逆时针绕向
    /// </summary>
    /// <returns>若边表为空、法线数量不匹配或所有三角形均与法线朝向一致则返回 true</returns>
    bool FEManifold::Impl::MatchesTriNormals() const
    {
        if (_halfedge.size() == 0 || _faceNormal.size() != NumTri())
            return true;
        return all_of(countAt(0_uz), countAt(NumTri()), CheckCCW({_halfedge, _vertPos, _faceNormal, 2 * _epsilon}));
    }

    /// <summary>
    /// 统计在 epsilon 容差内共线的退化三角形数量
    /// </summary>
    /// <returns>在 epsilon 容差内共线的三角形数量</returns>
    int FEManifold::Impl::NumDegenerateTris() const
    {
        if (_halfedge.size() == 0 || _faceNormal.size() != NumTri())
            return true;
        return (int)count_if(countAt(0_uz), countAt(NumTri()), CheckCCW({_halfedge, _vertPos, _faceNormal, -1 * _epsilon / 2}));
    }

    double FEManifold::Impl::GetProperty(Property prop) const
    {
        ZoneScoped;
        if (IsEmpty())
            return 0;

        auto Volume = [this](size_t tri)
        {
            const vec3 v      = _vertPos[_halfedge[3 * tri]._startVert];
            vec3       crossP = glm::cross(_vertPos[_halfedge[3 * tri + 1]._startVert] - v,
                                           _vertPos[_halfedge[3 * tri + 2]._startVert] - v);
            return glm::dot(crossP, v) / 6.0;
        };

        auto Area = [this](size_t tri)
        {
            const vec3 v = _vertPos[_halfedge[3 * tri]._startVert];
            return glm::length(
                       glm::cross(_vertPos[_halfedge[3 * tri + 1]._startVert] - v,
                                  _vertPos[_halfedge[3 * tri + 2]._startVert] - v)) /
                   2.0;
        };

        // Kahan 求和
        double value             = 0;
        double valueCompensation = 0;
        for (size_t i = 0; i < NumTri(); ++i)
        {
            const double value1 = prop == Property::SurfaceArea ? Area(i) : Volume(i);
            const double t      = value + value1;
            valueCompensation += (value - t) + value1;
            value = t;
        }
        value += valueCompensation;
        return value;
    }

    void FEManifold::Impl::CalculateCurvature(int gaussianIdx, int meanIdx)
    {
        ZoneScoped;
        if (IsEmpty())
            return;
        if (gaussianIdx < 0 && meanIdx < 0)
            return;
        FETArray<double> vertMeanCurvature(NumVert(), 0);
        FETArray<double> vertGaussianCurvature(NumVert(), kTwoPi);
        FETArray<double> vertArea(NumVert(), 0);
        FETArray<double> degree(NumVert(), 0);
        auto           policy = autoPolicy(NumTri(), (size_t)1e4);

        for_each(policy, countAt(0_uz), countAt(NumTri()), CurvatureAngles({vertMeanCurvature, vertGaussianCurvature, vertArea, degree, _halfedge, _vertPos, _faceNormal}));

        for_each_n(policy, countAt(0), NumVert(), [&vertMeanCurvature, &vertGaussianCurvature, &vertArea, &degree](const int vert)
                   {
            const double factor = degree[vert] / (6 * vertArea[vert]);
            vertMeanCurvature[vert] *= factor;
            vertGaussianCurvature[vert] *= factor; });

        const int            oldNumProp    = (int)NumProp();
        const int            numProp       = std::max(oldNumProp, std::max(gaussianIdx, meanIdx) + 1);
        const FETArray<double> oldProperties = _meshRelation.properties;
        _meshRelation.properties           = FETArray<double>(numProp * NumPropVert(), 0);
        _meshRelation.numProp              = numProp;
        if (_meshRelation.triProperties.size() == 0)
        {
            _meshRelation.triProperties.resize(NumTri());
        }

        const FETArray<uint8_t> counters(NumPropVert(), 0);
        for_each_n(
            policy, countAt(0_uz), NumTri(), UpdateProperties({_meshRelation.triProperties, _meshRelation.properties, counters, oldProperties, _halfedge, vertMeanCurvature, vertGaussianCurvature, oldNumProp, numProp, gaussianIdx, meanIdx}));
    }
    /// <summary>
    /// 计算整个流形的包围盒并保存，用于加速布尔运算，忽略 NaN
    /// </summary>
    /// <remarks>各坐标轴分别取最小值和最大值，遇到 NaN 时跳过对应取值</remarks>
    void FEManifold::Impl::CalculateBBox()
    {
        _bBox.min = reduce(_vertPos.begin(), _vertPos.end(),
                           vec3(std::numeric_limits<double>::infinity()), [](auto a, auto b)
                           {
            if (std::isnan(a.x)) return b;
            if (std::isnan(b.x)) return a;
            return glm::min(a, b); });
        _bBox.max = reduce(_vertPos.begin(), _vertPos.end(),
                           vec3(-std::numeric_limits<double>::infinity()),
                           [](auto a, auto b)
                           {
                               if (std::isnan(a.x))
                                   return b;
                               if (std::isnan(b.x))
                                   return a;
                               return glm::max(a, b);
                           });
    }

    bool FEManifold::Impl::IsFinite() const
    {
        return transform_reduce(
            _vertPos.begin(), _vertPos.end(), true,
            [](bool a, bool b)
            { return a && b; },
            [](auto v)
            { return glm::all(isfinite(v)); });
    }

    /// <summary>
    /// 检查输入三角形索引数组是否全部落在顶点坐标数组的范围内
    /// </summary>
    /// <param name="triVerts">待检查的三角形索引数组</param>
    /// <returns>若所有索引均位于合法顶点范围内则返回 true</returns>
    bool FEManifold::Impl::IsIndexInBounds(FETArrayView<const ivec3> triVerts) const
    {
        ivec2 minmax = transform_reduce(
            triVerts.begin(), triVerts.end(),
            ivec2(std::numeric_limits<int>::max(), std::numeric_limits<int>::min()),
            [](auto a, auto b)
            {
                a[0] = std::min(a[0], b[0]);
                a[1] = std::max(a[1], b[1]);
                return a;
            },
            [](auto tri)
            {
                return ivec2(std::min(tri[0], std::min(tri[1], tri[2])),
                             std::max(tri[0], std::max(tri[1], tri[2])));
            });

        return minmax[0] >= 0 && minmax[1] < static_cast<int>(NumVert());
    }

    /// <summary>
    /// 计算两个流形之间的最小间距，返回值介于 0 与 searchLength 之间
    /// </summary>
    /// <param name="other">另一个流形</param>
    /// <param name="searchLength">搜索的最大距离</param>
    /// <returns>两流形三角形之间的最小距离，超出搜索范围时返回 searchLength</returns>
    double FEManifold::Impl::MinGap(const FEManifold::Impl& other, double searchLength) const
    {
        ZoneScoped;
        Boxs             faceBoxOther;
        FETArray<uint32_t> faceMortonOther;

        other.GetFaceBoxMorton(faceBoxOther, faceMortonOther);

        transform(faceBoxOther.begin(), faceBoxOther.end(), faceBoxOther.begin(),
                  [searchLength](const Box& box)
                  {
                      return Box(box.min - vec3(searchLength),
                                 box.max + vec3(searchLength));
                  });

        FESparseIndices collisions = _collider.Collisions(faceBoxOther.cview());

        double minDistanceSquared = transform_reduce(
            countAt(0_uz), countAt(collisions.size()), searchLength * searchLength,
            [](double a, double b)
            { return std::min(a, b); },
            [&collisions, this, &other](int i)
            {
                const int tri      = collisions.get(i, 1);
                const int triOther = collisions.get(i, 0);

                std::array<vec3, 3> p;
                std::array<vec3, 3> q;

                for (const int j : {0, 1, 2})
                {
                    p[j] = _vertPos[_halfedge[3 * tri + j]._startVert];
                    q[j] = other._vertPos[other._halfedge[3 * triOther + j]._startVert];
                }

                return distanceTriangleTriangleSquared(p, q);
            });

        return sqrt(minDistanceSquared);
    };

}