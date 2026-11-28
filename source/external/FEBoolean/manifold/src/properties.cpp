
#include    <limits>

#include    "./impl.h"
#include    "./parallel.h"

namespace manifold
{  
    using   CViewVec3       =   TArrayView<const vec3>;
    using   ViewIVec3       =   TArrayView<ivec3> ;            
    using   ViewDouble      =   TArrayView<double> ;           
    using   ViewUint8       =   TArrayView<uint8_t>;         
    using   CViewDouble     =   TArrayView<const double> ;     
    using   CViewHalfedge   =   TArrayView<const Halfedge>;

    struct CurvatureAngles 
    {
        ViewDouble        meanCurvature;
        ViewDouble        gaussianCurvature;
        ViewDouble        area;
        ViewDouble        degree;
        CViewHalfedge     halfedge;
        CViewVec3         vertPos;
        CViewVec3         triNormal;

        void operator()(size_t tri) 
        {
            vec3 edge[3];
            vec3 edgeLength(0.0);
            for (int i : {0, 1, 2}) 
            {
                const int _startVert  =   halfedge[3 * tri + i]._startVert;
                const int _endVert    =   halfedge[3 * tri + i]._endVert;
                edge[i]               =   vertPos[_endVert] - vertPos[_startVert];
                edgeLength[i]         =   glm::length(edge[i]);
                edge[i]               /=  edgeLength[i];
                const int     neighborTri =   halfedge[3 * tri + i]._pairedHalfedge / 3;
                const double  dihedral    =   0.25 * edgeLength[i] * std::asin(glm::dot(glm::cross(triNormal[tri], triNormal[neighborTri]),edge[i]));
                atomicAdd(meanCurvature[_startVert], dihedral);
                atomicAdd(meanCurvature[_endVert], dihedral);
                atomicAdd(degree[_startVert], 1.0);
            }

            vec3 phi;
            phi[0] = std::acos(-glm::dot(edge[2], edge[0]));
            phi[1] = std::acos(-glm::dot(edge[0], edge[1]));
            phi[2] = kPi - phi[0] - phi[1];
            const double area3 = edgeLength[0] * edgeLength[1] * glm::length(glm::cross(edge[0], edge[1])) / 6;

            for (int i : {0, 1, 2}) 
            {
                const int vert = halfedge[3 * tri + i]._startVert;
                atomicAdd(gaussianCurvature[vert], -phi[i]);
                atomicAdd(area[vert], area3);
            }
        }
    };

    struct UpdateProperties 
    {
        ViewIVec3         triProp;
        ViewDouble        properties;
        ViewUint8         counters;

        CViewDouble       oldProperties;
        CViewHalfedge     halfedge;
        CViewDouble       meanCurvature;
        CViewDouble       gaussianCurvature;
        const int         oldNumProp;
        const int         numProp;
        const int         gaussianIdx;
        const int         meanIdx;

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
                if (old == 1) continue;

                for (int p = 0; p < oldNumProp; ++p) 
                {
                    properties[numProp * propVert + p] =    oldProperties[oldNumProp * propVert + p];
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

    struct CheckHalfedges 
    {
        CViewHalfedge _halfedges;

        bool operator()(size_t edge) const 
        {
            const Halfedge halfedge = _halfedges[edge];
            if (halfedge._startVert == -1 || halfedge._endVert == -1) 
                return true;
            if (halfedge._pairedHalfedge == -1) 
                return false;

            const Halfedge paired = _halfedges[halfedge._pairedHalfedge];
            bool good = true;
            good &= paired._pairedHalfedge == static_cast<int>(edge);
            good &= halfedge._startVert != halfedge._endVert;
            good &= halfedge._startVert == paired._endVert;
            good &= halfedge._endVert == paired._startVert;
            return good;
        }
    };

    struct CheckCCW
    {
        CViewHalfedge _halfedges;
        CViewVec3     _vertPos;
        CViewVec3     _triNormal;
        const double  _tol;

        bool operator()(size_t face) const 
        {
            if (_halfedges[3 * face]._pairedHalfedge < 0) 
                return true;

            const mat2x3 projection = GetAxisAlignedProjection(_triNormal[face]);
            vec2 v[3];
            for (int i : {0, 1, 2})
                v[i] = projection * _vertPos[_halfedges[3 * face + i]._startVert];

            int     ccw     =   isCCW(v[0], v[1], v[2], std::abs(_tol));
            bool    check   =   _tol > 0 ? ccw >= 0 : ccw == 0;

            return check;
        }
    };

    /// <summary>
    ///  Ƿ   3d   νṹ
    /// </summary>
    /// <returns></returns>
    bool Manifold::Impl::IsManifold() const 
    {
        if (_halfedge.size() == 0) 
            return true;
        return all_of(countAt(0_uz), countAt(_halfedge.size()),CheckHalfedges({_halfedge}));
    }
    /// <summary>
    ///  Ƿ   2d   νṹ
    /// </summary>
    /// <returns></returns>
    bool Manifold::Impl::Is2Manifold() const 
    {
        if (_halfedge.size() == 0) 
            return true;
        if (!IsManifold()) 
            return false;

        TArray<Halfedge> halfedge(_halfedge);
        stable_sort(halfedge.begin(), halfedge.end());

        return all_of(
            countAt(0_uz), countAt(2 * NumEdge() - 1), [&halfedge](size_t edge) 
        {
            const Halfedge h = halfedge[edge];
            if (h._startVert == -1 && h._endVert == -1 && h._pairedHalfedge == -1)
                return true;
            return h._startVert != halfedge[edge + 1]._startVert || h._endVert != halfedge[edge + 1]._endVert;
        });
    }
    /// <summary>
    ///     Ƿ    ཻ
    /// </summary>
    /// <returns></returns>
    bool Manifold::Impl::IsSelfIntersecting() const 
    {
        const double epsilonSq = _epsilon * _epsilon;
        Boxs faceBox;
        TArray<uint32_t> faceMorton;
        GetFaceBoxMorton(faceBox, faceMorton);
        SparseIndices collisions = _collider.Collisions<true>(faceBox.cview());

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
            // if triangles x and y share a vertex, return true to skip the
            // check. we relax the sharing criteria a bit to allow for at most
            // distance epsilon squared
            for (int i : {0, 1, 2})
                for (int j : {0, 1, 2})
                    if (distance2(tri_x[i], tri_y[j]) <= epsilonSq) return true;

            if (distanceTriangleTriangleSquared(tri_x, tri_y) == 0.0) 
            {
                // try to move the triangles around the normal of the other face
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
            return true;
        });
    }

    /// <summary>
    ///               Ƿ         ǵ triNormals    ʱ 뷽  ġ     ǣ  򷵻 true
    /// </summary>
    /// <returns></returns>
    bool Manifold::Impl::MatchesTriNormals() const 
    {
        if (_halfedge.size() == 0 || _faceNormal.size() != NumTri()) 
            return true;
        return all_of(countAt(0_uz), countAt(NumTri()),CheckCCW({_halfedge, _vertPos, _faceNormal, 2 * _epsilon}));
    }

    /// <summary>
    ///       _epsilon ݲΧ ڹ  ߵ             
    /// </summary>
    /// <returns></returns>
    int Manifold::Impl::NumDegenerateTris() const 
    {
        if (_halfedge.size() == 0 || _faceNormal.size() != NumTri()) return true;
        return (int)count_if(countAt(0_uz), countAt(NumTri()),CheckCCW({_halfedge, _vertPos, _faceNormal, -1 * _epsilon / 2}));
    }

    double Manifold::Impl::GetProperty(Property prop) const
    {
        ZoneScoped;
        if (IsEmpty()) return 0;

        auto Volume = [this](size_t tri) 
        {
            const vec3 v = _vertPos[_halfedge[3 * tri]._startVert];
            vec3 crossP = glm::cross(_vertPos[_halfedge[3 * tri + 1]._startVert] - v,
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

        // Kahan summation
        double value = 0;
        double valueCompensation = 0;
        for (size_t i = 0; i < NumTri(); ++i) 
        {
            const double value1 = prop == Property::SurfaceArea ? Area(i) : Volume(i);
            const double t = value + value1;
            valueCompensation += (value - t) + value1;
            value = t;
        }
        value += valueCompensation;
        return value;
    }

    void Manifold::Impl::CalculateCurvature(int gaussianIdx, int meanIdx) 
    {
        ZoneScoped;
        if (IsEmpty()) return;
        if (gaussianIdx < 0 && meanIdx < 0) return;
        TArray<double> vertMeanCurvature(NumVert(), 0);
        TArray<double> vertGaussianCurvature(NumVert(), kTwoPi);
        TArray<double> vertArea(NumVert(), 0);
        TArray<double> degree(NumVert(), 0);
        auto policy = autoPolicy(NumTri(), (size_t)1e4);

        for_each( policy
            , countAt(0_uz)
            , countAt(NumTri())
            , CurvatureAngles({vertMeanCurvature, vertGaussianCurvature, vertArea,degree, _halfedge, _vertPos, _faceNormal}));

        for_each_n(   policy
            , countAt(0)
            , NumVert()
            , [&vertMeanCurvature, &vertGaussianCurvature, &vertArea,
            &degree](const int vert) 
        {
            const double factor = degree[vert] / (6 * vertArea[vert]);
            vertMeanCurvature[vert] *= factor;
            vertGaussianCurvature[vert] *= factor;
        });

        const int oldNumProp  =   (int)NumProp();
        const int numProp     =   std::max(oldNumProp, std::max(gaussianIdx, meanIdx) + 1);
        const TArray<double> oldProperties = _meshRelation.properties;
        _meshRelation.properties = TArray<double>(numProp * NumPropVert(), 0);
        _meshRelation.numProp = numProp;
        if (_meshRelation.triProperties.size() == 0) 
        {
            _meshRelation.triProperties.resize(NumTri());
        }

        const TArray<uint8_t> counters(NumPropVert(), 0);
        for_each_n(
            policy
            , countAt(0_uz)
            , NumTri()
            , UpdateProperties({_meshRelation.triProperties, _meshRelation.properties,
                counters, oldProperties, _halfedge, vertMeanCurvature,
                vertGaussianCurvature, oldNumProp, numProp, gaussianIdx,meanIdx}));
    }
    /// <summary>
    ///      Χ  
    /// </summary>
    void Manifold::Impl::CalculateBBox()
    {
        _bBox.min =   reduce(_vertPos.begin(), _vertPos.end(),
            vec3(std::numeric_limits<double>::infinity()), [](auto a, auto b) 
        {
            if (std::isnan(a.x)) return b;
            if (std::isnan(b.x)) return a;
            return glm::min(a, b);
        });
        _bBox.max = reduce(_vertPos.begin(), _vertPos.end(),
            vec3(-std::numeric_limits<double>::infinity()),
            [](auto a, auto b) {
            if (std::isnan(a.x)) return b;
            if (std::isnan(b.x)) return a;
            return glm::max(a, b);
        });
    }

    bool Manifold::Impl::IsFinite() const 
    {
        return transform_reduce(
            _vertPos.begin(), _vertPos.end(), true,
            [](bool a, bool b) { return a && b; },
            [](auto v) { return glm::all(isfinite(v)); });
    }

    /// <summary>
    ///         triVerts     е          Ƿ   vertPos    ķ Χ  
    /// </summary>
    /// <param name="triVerts"></param>
    /// <returns></returns>
    bool Manifold::Impl::IsIndexInBounds(TArrayView<const ivec3> triVerts) const
    {
        ivec2 minmax = transform_reduce(
            triVerts.begin(), triVerts.end(),
            ivec2(std::numeric_limits<int>::max(), std::numeric_limits<int>::min()),
            [](auto a, auto b) {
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
    ///             ֮     С  ϶      ֵ  һ      0  searchLength֮   double      ֵ  
    /// </summary>
    /// <param name="other">    </param>
    /// <param name="searchLength">        󳤶 </param>
    /// <returns></returns>
    double Manifold::Impl::MinGap(const Manifold::Impl& other,double searchLength) const 
    {
        ZoneScoped;
        Boxs faceBoxOther;
        TArray<uint32_t> faceMortonOther;

        other.GetFaceBoxMorton(faceBoxOther, faceMortonOther);

        transform(faceBoxOther.begin(), faceBoxOther.end(), faceBoxOther.begin(),
            [searchLength](const Box& box) {
            return Box(box.min - vec3(searchLength),
                box.max + vec3(searchLength));
        });

        SparseIndices collisions = _collider.Collisions(faceBoxOther.cview());

        double minDistanceSquared = transform_reduce(
            countAt(0_uz), countAt(collisions.size()), searchLength * searchLength,
            [](double a, double b) { return std::min(a, b); },
            [&collisions, this, &other](int i) 
        {
            const int tri       =   collisions.get(i, 1);
            const int triOther  =   collisions.get(i, 0);

            std::array<vec3, 3> p;
            std::array<vec3, 3> q;

            for (const int j : {0, 1, 2}) {
                p[j] = _vertPos[_halfedge[3 * tri + j]._startVert];
                q[j] = other._vertPos[other._halfedge[3 * triOther + j]._startVert];
            }

            return distanceTriangleTriangleSquared(p, q);
        });

        return sqrt(minDistanceSquared);
    };

} 