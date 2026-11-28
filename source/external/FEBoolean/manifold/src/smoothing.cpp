#include    "./impl.h"
#include    "./parallel.h"

namespace   manifold
{
    // Returns a normalized vector orthogonal to _ref, in the plane of _ref and in,
    // unless in and _ref are colinear, in which case it falls back to the plane of
    // _ref and altIn.
    vec3 OrthogonalTo(vec3 in, vec3 altIn, vec3 _ref) {
        vec3 out = in - glm::dot(in, _ref) * _ref;
        if (glm::dot(out, out) < kPrecision * glm::dot(in, in)) {
            out = altIn - glm::dot(altIn, _ref) * _ref;
        }
        return SafeNormalize(out);
    }

    double Wrap(double radians) {
        return radians < -kPi  ? radians + kTwoPi
            : radians > kPi ? radians - kTwoPi
            : radians;
    }

    // Get the angle between two unit-vectors.
    double AngleBetween(vec3 a, vec3 b) {
        const double dot = glm::dot(a, b);
        return dot >= 1 ? 0 : (dot <= -1 ? kPi : glm::acos(dot));
    }

    // Calculate a tangent vector in the form of a weighted cubic Bezier taking as
    // input the desired tangent direction (length doesn't matter) and the edge
    // vector to the neighboring vertex. In a symmetric situation where the tangents
    // at each end are mirror images of each other, this will result in a circular
    // arc.
    vec4 CircularTangent(const vec3& tangent, const vec3& edgeVec) {
        const vec3 dir = SafeNormalize(tangent);

        double weight = std::max(0.5, glm::dot(dir, SafeNormalize(edgeVec)));
        // Quadratic weighted bezier for circular interpolation
        const vec4 bz2 = vec4(dir * 0.5 * glm::length(edgeVec), weight);
        // Equivalent cubic weighted bezier
        const vec4 bz3 = glm::mix(vec4(0, 0, 0, 1), bz2, 2 / 3.0);
        // Convert from homogeneous form to geometric form
        return vec4(vec3(bz3) / bz3.w, bz3.w);
    }

    struct InterpTri 
    {
        TArrayView<vec3> vertPos;
        TArrayView<const Barycentric> vertBary;
        const Manifold::Impl* _impl;

        static vec4 Homogeneous(vec4 v) 
        {
            v.x *= v.w;
            v.y *= v.w;
            v.z *= v.w;
            return v;
        }

        static vec4 Homogeneous(vec3 v) { return vec4(v, 1.0); }

        static vec3 HNormalize(vec4 v) 
        {
            return v.w == 0 ? vec3(v) : (vec3(v) / v.w);
        }

        static vec4 Scale(vec4 v, double scale) { return vec4(scale * vec3(v), v.w); }

        static vec4 Bezier(vec3 point, vec4 tangent) 
        {
            return Homogeneous(vec4(point, 0) + tangent);
        }

        static mat4x2 CubicBezier2Linear(vec4 p0, vec4 p1, vec4 p2, vec4 p3,double x) 
        {
            mat4x2 out;
            vec4 p12 = glm::mix(p1, p2, x);
            out[0] = glm::mix(glm::mix(p0, p1, x), p12, x);
            out[1] = glm::mix(p12, glm::mix(p2, p3, x), x);
            return out;
        }

        static vec3 BezierPoint(mat4x2 points, double x) 
        {
            return HNormalize(glm::mix(points[0], points[1], x));
        }

        static vec3 BezierTangent(mat4x2 points) {
            return SafeNormalize(HNormalize(points[1]) - HNormalize(points[0]));
        }

        static vec3 RotateFromTo(vec3 v, quat start, quat end) 
        {
            return glm::rotate(end, glm::rotate(glm::conjugate(start), v));
        }

        static quat Slerp(const quat& x, const quat& y, double a, bool longWay) 
        {
            quat z = y;
            double cosTheta = glm::dot(x, y);

            // Take the long way around the sphere only when requested
            if ((cosTheta < 0) != longWay) 
            {
                z = -y;
                cosTheta = -cosTheta;
            }

            if (cosTheta > 1.0 - std::numeric_limits<double>::epsilon()) 
            {
                return glm::mix(x, z, a);  // for numerical stability
            } 
            else 
            {
                double angle = std::acos(cosTheta);
                return (std::sin((1.0 - a) * angle) * x + std::sin(a * angle) * z) /
                    std::sin(angle);
            }
        }

        static mat4x2 Bezier2Bezier(const mat3x2& corners, const mat4x2& tangentsX,
            const mat4x2& tangentsY, double x,
            const vec3& anchor) 
        {
            const mat4x2 bez = CubicBezier2Linear(
                Homogeneous(corners[0]), Bezier(corners[0], tangentsX[0]),
                Bezier(corners[1], tangentsX[1]), Homogeneous(corners[1]), x);
            const vec3 end = BezierPoint(bez, x);
            const vec3 tangent = BezierTangent(bez);

            const mat3x2 nTangentsX(SafeNormalize(vec3(tangentsX[0])),
                -SafeNormalize(vec3(tangentsX[1])));
            const mat3x2 biTangents = {
                OrthogonalTo(vec3(tangentsY[0]), (anchor - corners[0]), nTangentsX[0]),
                OrthogonalTo(vec3(tangentsY[1]), (anchor - corners[1]), nTangentsX[1])};

            const quat q0 = glm::quat_cast(mat3(
                nTangentsX[0], biTangents[0], glm::cross(nTangentsX[0], biTangents[0])));
            const quat q1 = glm::quat_cast(mat3(
                nTangentsX[1], biTangents[1], glm::cross(nTangentsX[1], biTangents[1])));
            const vec3 edge = corners[1] - corners[0];
            const bool longWay =
                glm::dot(nTangentsX[0], edge) + glm::dot(nTangentsX[1], edge) < 0;
            const quat qTmp = Slerp(q0, q1, x, longWay);
            const quat q = glm::rotation(
                glm::rotate(qTmp, glm::dvec3(1.0, 0.0, 0.0)), tangent) * qTmp;

            const vec3 delta = glm::mix(RotateFromTo(vec3(tangentsY[0]), q0, q),
                RotateFromTo(vec3(tangentsY[1]), q1, q), x);
            const double deltaW = glm::mix(tangentsY[0].w, tangentsY[1].w, x);

            return {Homogeneous(end), vec4(delta, deltaW)};
        }

        static vec3 Bezier2D(const mat3x4& corners, const mat4& tangentsX,
            const mat4& tangentsY, double x, double y,
            const vec3& centroid) 
        {
            mat4x2 bez0 =   Bezier2Bezier({corners[0], corners[1]}
                , {tangentsX[0], tangentsX[1]}
                , {tangentsY[0], tangentsY[1]}
                , x
                , centroid);
            mat4x2 bez1 =   Bezier2Bezier(   {corners[2], corners[3]}
                ,{tangentsX[2], tangentsX[3]}
                ,{tangentsY[2], tangentsY[3]}
                , 1 - x
                , centroid);

            const mat4x2 bez =  CubicBezier2Linear(bez0[0], Bezier(vec3(bez0[0]), bez0[1]),Bezier(vec3(bez1[0]), bez1[1]), bez1[0], y);
            return BezierPoint(bez, y);
        }

        void operator()(const int vert)
        {
            vec3& pos = vertPos[vert];
            const int tri = vertBary[vert].tri;
            const vec4 _uvw = vertBary[vert]._uvw;

            const ivec4 _halfedges = _impl->GetHalfedges(tri);
            const mat3x4 corners = 
            {
                _impl->_vertPos[_impl->_halfedge[_halfedges[0]]._startVert],
                _impl->_vertPos[_impl->_halfedge[_halfedges[1]]._startVert],
                _impl->_vertPos[_impl->_halfedge[_halfedges[2]]._startVert],
                _halfedges[3] < 0
                ? vec3(0.0)
                : _impl->_vertPos[_impl->_halfedge[_halfedges[3]]._startVert]};

            for (const int i : {0, 1, 2, 3})
            {
                if (_uvw[i] == 1) 
                {
                    pos = corners[i];
                    return;
                }
            }

            vec4 posH(0.0);

            if (_halfedges[3] < 0) 
            {  // tri
                const mat4x3 tangentR = {_impl->_halfedgeTangent[_halfedges[0]],
                    _impl->_halfedgeTangent[_halfedges[1]],
                    _impl->_halfedgeTangent[_halfedges[2]]};
                const mat4x3 tangentL = {
                    _impl->_halfedgeTangent[_impl->_halfedge[_halfedges[2]]._pairedHalfedge],
                    _impl->_halfedgeTangent[_impl->_halfedge[_halfedges[0]]._pairedHalfedge],
                    _impl->_halfedgeTangent[_impl->_halfedge[_halfedges[1]]._pairedHalfedge]};
                const vec3 centroid = mat3(corners) * vec3(1.0 / 3);

                for (const int i : {0, 1, 2}) {
                    const int j = next3(i);
                    const int k = prev3(i);
                    const double x = _uvw[k] / (1 - _uvw[i]);

                    const mat4x2 bez =
                        Bezier2Bezier({corners[j], corners[k]}, {tangentR[j], tangentL[k]},
                            {tangentL[j], tangentR[k]}, x, centroid);

                    const mat4x2 bez1 = CubicBezier2Linear(
                        bez[0], Bezier(vec3(bez[0]), bez[1]),
                        Bezier(corners[i], glm::mix(tangentR[i], tangentL[i], x)),
                        Homogeneous(corners[i]), _uvw[i]);
                    const vec3 p = BezierPoint(bez1, _uvw[i]);
                    posH += Homogeneous(vec4(p, _uvw[j] * _uvw[k]));
                }
            } else {  // quad
                const mat4 tangentsX = {
                    _impl->_halfedgeTangent[_halfedges[0]],
                    _impl->_halfedgeTangent[_impl->_halfedge[_halfedges[0]]._pairedHalfedge],
                    _impl->_halfedgeTangent[_halfedges[2]],
                    _impl->_halfedgeTangent[_impl->_halfedge[_halfedges[2]]._pairedHalfedge]};
                const mat4 tangentsY = {
                    _impl->_halfedgeTangent[_impl->_halfedge[_halfedges[3]]._pairedHalfedge],
                    _impl->_halfedgeTangent[_halfedges[1]],
                    _impl->_halfedgeTangent[_impl->_halfedge[_halfedges[1]]._pairedHalfedge],
                    _impl->_halfedgeTangent[_halfedges[3]]};
                const vec3 centroid = corners * vec4(0.25);
                const double x = _uvw[1] + _uvw[2];
                const double y = _uvw[2] + _uvw[3];
                const vec3 pX = Bezier2D(corners, tangentsX, tangentsY, x, y, centroid);
                const vec3 pY =
                    Bezier2D({corners[1], corners[2], corners[3], corners[0]},
                        {tangentsY[1], tangentsY[2], tangentsY[3], tangentsY[0]},
                        {tangentsX[1], tangentsX[2], tangentsX[3], tangentsX[0]}, y,
                        1 - x, centroid);
                posH += Homogeneous(vec4(pX, x * (1 - x)));
                posH += Homogeneous(vec4(pY, y * (1 - y)));
            }
            pos = HNormalize(posH);
        }
    };


    /**
    * Get the property normal associated with the _startVert of this halfedge, where
    * normalIdx shows the beginning of where normals are stored in the properties.
    */
    vec3 Manifold::Impl::GetNormal(int halfedge, int normalIdx) const {
        const int tri = halfedge / 3;
        const int j = halfedge % 3;
        const int prop = _meshRelation.triProperties[tri][j];
        vec3 normal;
        for (const int i : {0, 1, 2}) {
            normal[i] =
                _meshRelation.properties[prop * _meshRelation.numProp + normalIdx + i];
        }
        return normal;
    }

    /**
    * Returns a circular tangent for the requested halfedge, orthogonal to the
    * given normal vector, and avoiding folding.
    */
    vec4 Manifold::Impl::TangentFromNormal(const vec3& normal, int halfedge) const {
        const Halfedge edge = _halfedge[halfedge];
        const vec3 edgeVec = _vertPos[edge._endVert] - _vertPos[edge._startVert];
        const vec3 edgeNormal =
            _faceNormal[halfedge / 3] + _faceNormal[edge._pairedHalfedge / 3];
        vec3 dir = glm::cross(glm::cross(edgeNormal, edgeVec), normal);
        return CircularTangent(dir, edgeVec);
    }

    /**
    * Returns true if this halfedge should be marked as the interior of a quad, as
    * defined by its two triangles referring to the same face, and those triangles
    * having no further face neighbors beyond.
    */
    bool Manifold::Impl::IsInsideQuad(int halfedge) const {
        if (_halfedgeTangent.size() > 0) {
            return _halfedgeTangent[halfedge].w < 0;
        }
        const int tri = halfedge / 3;
        const TriRef _ref = _meshRelation.triRef[tri];
        const int pair = _halfedge[halfedge]._pairedHalfedge;
        const int pairTri = pair / 3;
        const TriRef pairRef = _meshRelation.triRef[pairTri];
        if (!_ref.SameFace(pairRef)) return false;

        auto SameFace = [this](int halfedge, const TriRef& _ref) {
            return _ref.SameFace(
                _meshRelation.triRef[_halfedge[halfedge]._pairedHalfedge / 3]);
        };

        int neighbor = NextHalfedge(halfedge);
        if (SameFace(neighbor, _ref)) return false;
        neighbor = NextHalfedge(neighbor);
        if (SameFace(neighbor, _ref)) return false;
        neighbor = NextHalfedge(pair);
        if (SameFace(neighbor, pairRef)) return false;
        neighbor = NextHalfedge(neighbor);
        if (SameFace(neighbor, pairRef)) return false;
        return true;
    }

    /**
    * Returns true if this halfedge is an interior of a quad, as defined by its
    * halfedge tangent having negative weight.
    */
    bool Manifold::Impl::IsMarkedInsideQuad(int halfedge) const {
        return _halfedgeTangent.size() > 0 && _halfedgeTangent[halfedge].w < 0;
    }

    // sharpenedEdges are referenced to the input Mesh, but the triangles have
    // been sorted in creating the Manifold, so the indices are converted using
    // _meshRelation.
    std::vector<Smoothness> Manifold::Impl::UpdateSharpenedEdges(
        const std::vector<Smoothness>& sharpenedEdges) const {
        std::unordered_map<int, int> oldHalfedge2New;
        for (size_t tri = 0; tri < NumTri(); ++tri) 
        {
            int oldTri = _meshRelation.triRef[tri].tri;
            for (int i : {0, 1, 2}) 
                oldHalfedge2New[3 * oldTri + i] = int(3 * tri + i);
        }
        std::vector<Smoothness> newSharp = sharpenedEdges;
        for (Smoothness& edge : newSharp) 
        {
            edge.halfedge = oldHalfedge2New[int(edge.halfedge)];
        }
        return newSharp;
    }

    // Find _faces containing at least 3 triangles - these will not have
    // interpolated normals - all their vert normals must match their face normal.
    Bools Manifold::Impl::FlatFaces() const 
    {
        const int numTri = (int)NumTri();
        Bools triIsFlatFace(numTri, false);
        for_each_n(autoPolicy(numTri, (size_t)1e5), countAt(0), numTri,
            [this, &triIsFlatFace](const int tri) 
        {
            const TriRef& _ref = _meshRelation.triRef[tri];
            int      faceNeighbors   =   0;
            ivec3    faceTris        =   {-1, -1, -1};
            for (const int j : {0, 1, 2}) 
            {
                const int neighborTri  =   _halfedge[3 * tri + j]._pairedHalfedge / 3;
                const TriRef& jRef     =   _meshRelation.triRef[neighborTri];
                if (jRef.SameFace(_ref)) 
                {
                    ++faceNeighbors;
                    faceTris[j] = neighborTri;
                }
            }
            if (faceNeighbors > 1) {
                triIsFlatFace[tri] = true;
                for (const int j : {0, 1, 2}) {
                    if (faceTris[j] >= 0) {
                        triIsFlatFace[faceTris[j]] = true;
                    }
                }
            }
        });
        return triIsFlatFace;
    }

    // Returns a vector of length numVert that has a tri that is part of a
    // neighboring flat face if there is only one flat face. If there are none it
    // gets -1, and if there are more than one it gets -2.
    Ints Manifold::Impl::VertFlatFace(const Bools& flatFaces) const 
    {
        Ints      vertFlatFace(NumVert(), -1);
        TriRefs   vertRef(NumVert(), {-1, -1, -1});
        for (size_t tri = 0; tri < NumTri(); ++tri)
        {
            if (flatFaces[tri]) 
            {
                for (const int j : {0, 1, 2}) 
                {
                    const int vert = _halfedge[3 * tri + j]._startVert;
                    if (vertRef[vert].SameFace(_meshRelation.triRef[tri])) continue;
                    vertRef[vert] = _meshRelation.triRef[tri];
                    vertFlatFace[vert] = vertFlatFace[vert] == -1 ? int(tri) : -2;
                }
            }
        }
        return vertFlatFace;
    }

    Ints Manifold::Impl::VertHalfedge() const 
    {
        Ints      vertHalfedge(NumVert());
        Uint8s    counters(NumVert(), 0);
        for_each_n(autoPolicy(_halfedge.size(), (size_t)1e5), countAt(0), _halfedge.size(),
            [&vertHalfedge, &counters, this](const int idx) 
        {
            auto old = std::atomic_exchange(
                reinterpret_cast<std::atomic<uint8_t>*>(
                    &counters[_halfedge[idx]._startVert]),
                static_cast<uint8_t>(1));
            if (old == 1) return;
            // arbitrary, last one wins.
            vertHalfedge[_halfedge[idx]._startVert] = idx;
        });
        return vertHalfedge;
    }

    std::vector<Smoothness> Manifold::Impl::SharpenEdges(double minSharpAngle, double minSmoothness) const 
    {
        std::vector<Smoothness> sharpenedEdges;
        const double minRadians = radians(minSharpAngle);
        for (size_t e = 0; e < _halfedge.size(); ++e) 
        {
            if (!_halfedge[e].isForward()) continue;
            const size_t pair = _halfedge[e]._pairedHalfedge;
            const double dihedral =
                std::acos(glm::dot(_faceNormal[e / 3], _faceNormal[pair / 3]));
            if (dihedral > minRadians) 
            {
                sharpenedEdges.push_back({e, minSmoothness});
                sharpenedEdges.push_back({pair, minSmoothness});
            }
        }
        return sharpenedEdges;
    }

    /**
    * Sharpen tangents that intersect an edge to sharpen that edge. The weight is
    * unchanged, as this has a squared effect on radius of curvature, except
    * in the case of zero radius, which is marked with weight = 0.
    */
    void Manifold::Impl::SharpenTangent(int halfedge, double smoothness) 
    {
        _halfedgeTangent[halfedge] =
            vec4(smoothness * vec3(_halfedgeTangent[halfedge]),
                smoothness == 0 ? 0 : _halfedgeTangent[halfedge].w);
    }

    /**
    * Instead of calculating the internal shared normals like CalculateNormals
    * does, this method fills in vertex properties, unshared across edges that
    * are bent more than minSharpAngle.
    */
    void Manifold::Impl::SetNormals(int normalIdx, double minSharpAngle) 
    {
        if (IsEmpty()) return;
        if (normalIdx < 0) return;

        const int oldNumProp  =   (int)NumProp();
        const int numTri      =   (int)NumTri();

        Bools triIsFlatFace   =   FlatFaces();
        Ints vertFlatFace     =   VertFlatFace(triIsFlatFace);
        Ints vertNumSharp(NumVert(), 0);
        for (size_t e = 0; e < _halfedge.size(); ++e) 
        {
            if (!_halfedge[e].isForward()) 
                continue;
            const int pair  =   _halfedge[e]._pairedHalfedge;
            const int tri1  =   int(e / 3);
            const int tri2  =   pair / 3;
            const double dihedral = degrees(std::acos(glm::dot(_faceNormal[tri1], _faceNormal[tri2])));
            if (dihedral > minSharpAngle) 
            {
                ++vertNumSharp[_halfedge[e]._startVert];
                ++vertNumSharp[_halfedge[e]._endVert];
            } else 
            {
                const bool faceSplit =
                    triIsFlatFace[tri1] != triIsFlatFace[tri2] ||
                    (triIsFlatFace[tri1] && triIsFlatFace[tri2] &&
                        !_meshRelation.triRef[tri1].SameFace(_meshRelation.triRef[tri2]));
                if (vertFlatFace[_halfedge[e]._startVert] == -2 && faceSplit) 
                {
                    ++vertNumSharp[_halfedge[e]._startVert];
                }
                if (vertFlatFace[_halfedge[e]._endVert] == -2 && faceSplit) 
                {
                    ++vertNumSharp[_halfedge[e]._endVert];
                }
            }
        }

        const int numProp = std::max(oldNumProp, normalIdx + 3);
        TArray<double> oldProperties(numProp * NumPropVert(), 0);
        _meshRelation.properties.swap(oldProperties);
        _meshRelation.numProp = numProp;
        if (_meshRelation.triProperties.size() == 0) 
        {
            _meshRelation.triProperties.resize(numTri);
            for_each_n(autoPolicy(numTri, (size_t)1e5), countAt(0), numTri, [this](int tri)
            {
                for (const int j : {0, 1, 2})
                    _meshRelation.triProperties[tri][j] = _halfedge[3 * tri + j]._startVert;
            });
        }
        TArray<ivec3> oldTriProp(numTri, {-1, -1, -1});
        _meshRelation.triProperties.swap(oldTriProp);

        for (int tri = 0; tri < numTri; ++tri) 
        {
            for (const int i : {0, 1, 2}) 
            {
                if (_meshRelation.triProperties[tri][i] >= 0) continue;
                int startEdge = 3 * tri + i;
                const int vert = _halfedge[startEdge]._startVert;

                if (vertNumSharp[vert] < 2) 
                {  // vertex has single normal
                    const vec3 normal = vertFlatFace[vert] >= 0
                        ? _faceNormal[vertFlatFace[vert]]
                        : _vertNormal[vert];
                    int lastProp = -1;
                    ForVert(startEdge, [&](int current) {
                        const int thisTri = current / 3;
                        const int j = current - 3 * thisTri;
                        const int prop = oldTriProp[thisTri][j];
                        _meshRelation.triProperties[thisTri][j] = prop;
                        if (prop == lastProp) return;
                        lastProp = prop;
                        // update property vertex
                        auto start = oldProperties.begin() + prop * oldNumProp;
                        std::copy(start, start + oldNumProp,
                            _meshRelation.properties.begin() + prop * numProp);
                        for (const int i : {0, 1, 2})
                            _meshRelation.properties[prop * numProp + normalIdx + i] =
                            normal[i];
                    });
                }
                else 
                {  // vertex has multiple normals
                    const vec3 centerPos = _vertPos[vert];
                    // Length degree
                    std::vector<int> group;
                    // Length number of normals
                    std::vector<vec3> normals;
                    int current = startEdge;
                    int prevFace = current / 3;

                    do {  // find a sharp edge to start on
                        int next = NextHalfedge(_halfedge[current]._pairedHalfedge);
                        const int face = next / 3;

                        const double dihedral = degrees(
                            std::acos(glm::dot(_faceNormal[face], _faceNormal[prevFace])));
                        if (dihedral > minSharpAngle ||
                            triIsFlatFace[face] != triIsFlatFace[prevFace] ||
                            (triIsFlatFace[face] && triIsFlatFace[prevFace] &&
                                !_meshRelation.triRef[face].SameFace(
                                    _meshRelation.triRef[prevFace]))) {
                            break;
                        }
                        current = next;
                        prevFace = face;
                    } while (current != startEdge);

                    const int endEdge = current;

                    struct FaceEdge 
                    {
                        int face;
                        vec3 edgeVec;
                    };

                    // calculate pseudo-normals between each sharp edge
                    ForVert<FaceEdge>(
                        endEdge,
                        [this, centerPos, &vertNumSharp, &vertFlatFace](int current) 
                    {
                        if (IsInsideQuad(current)) 
                        {
                            return FaceEdge({current / 3, vec3(NAN)});
                        }
                        const int     vert    =   _halfedge[current]._endVert;
                        vec3          pos     =   _vertPos[vert];
                        const vec3    edgeVec =   centerPos - pos;
                        if (vertNumSharp[vert] < 2) 
                        {
                            // opposite vert has fixed normal
                            const vec3 normal = vertFlatFace[vert] >= 0
                                ? _faceNormal[vertFlatFace[vert]]
                                : _vertNormal[vert];
                            // Flair out the normal we're calculating to give the edge a
                            // more constant curvature to meet the opposite normal. Achieve
                            // this by pointing the tangent toward the opposite bezier
                            // control point instead of the vert itself.
                            pos += vec3(TangentFromNormal(normal, _halfedge[current]._pairedHalfedge));
                        }
                        return FaceEdge({current / 3, SafeNormalize(pos - centerPos)});
                    },
                        [this, &triIsFlatFace, &normals, &group, minSharpAngle](int current, const FaceEdge& here, FaceEdge& next) 
                    {
                        (void*)&current;
                        const double dihedral = degrees(std::acos(glm::dot(_faceNormal[here.face], _faceNormal[next.face])));
                        if (dihedral > minSharpAngle ||
                            triIsFlatFace[here.face] != triIsFlatFace[next.face] ||
                            (triIsFlatFace[here.face] && triIsFlatFace[next.face] &&
                                !_meshRelation.triRef[here.face].SameFace(
                                    _meshRelation.triRef[next.face]))) {
                            normals.push_back(vec3(0.0));
                        }
                        group.push_back(int(normals.size() - 1));
                        if (std::isfinite(next.edgeVec.x)) 
                        {
                            normals.back() += SafeNormalize(glm::cross(next.edgeVec, here.edgeVec)) * AngleBetween(here.edgeVec, next.edgeVec);
                        } 
                        else 
                        {
                            next.edgeVec  =   here.edgeVec;
                        }
                    });

                    for (auto& normal : normals) 
                    {
                        normal = SafeNormalize(normal);
                    }

                    int lastGroup   =   0;
                    int lastProp    =   -1;
                    int newProp     =   -1;
                    int idx         =   0;
                    ForVert(endEdge, [&](int current1) 
                    {
                        const int thisTri =   current1 / 3;
                        const int j       =   current1 - 3 * thisTri;
                        const int prop    =   oldTriProp[thisTri][j];
                        auto      start   =   oldProperties.begin() + prop * oldNumProp;

                        if (group[idx] != lastGroup && group[idx] != 0 && prop == lastProp) 
                        {
                            // split property vertex, duplicating but with an updated normal
                            lastGroup   = group[idx];
                            newProp     = (int)NumPropVert();
                            _meshRelation.properties.resize(_meshRelation.properties.size() +
                                numProp);
                            std::copy(start, start + oldNumProp,
                                _meshRelation.properties.begin() + newProp * numProp);
                            for (const int i : {0, 1, 2}) {
                                _meshRelation.properties[newProp * numProp + normalIdx + i] =
                                    normals[group[idx]][i];
                            }
                        } 
                        else if (prop != lastProp)
                        {
                            // update property vertex
                            lastProp = prop;
                            newProp = prop;
                            std::copy(start, start + oldNumProp,
                                _meshRelation.properties.begin() + prop * numProp);
                            for (const int i : {0, 1, 2})
                                _meshRelation.properties[prop * numProp + normalIdx + i] =
                                normals[group[idx]][i];
                        }

                        // point to updated property vertex
                        _meshRelation.triProperties[thisTri][j] = newProp;
                        ++idx;
                    });
                }
            }
        }
    }

    /**
    * Tangents get flattened to create sharp edges by setting their weight to zero.
    * This is the natural limit of reducing the weight to increase the sharpness
    * smoothly. This limit gives a decent shape, but it causes the parameterization
    * to be stretched and compresses it near the edges, which is good for resolving
    * tight curvature, but bad for property interpolation. This function fixes the
    * parameter stretch at the limit for sharp edges, since there is no curvature
    * to resolve. Note this also changes the overall shape - making it more evenly
    * curved.
    */
    void Manifold::Impl::LinearizeFlatTangents() 
    {
        const int n = (int)_halfedgeTangent.size();
        for_each_n(autoPolicy(n, (size_t)1e4), countAt(0), n, [this](const int halfedge) 
        {
            vec4& tangent = _halfedgeTangent[halfedge];
            vec4& otherTangent = _halfedgeTangent[_halfedge[halfedge]._pairedHalfedge];

            const bool flat[2] = {tangent.w == 0, otherTangent.w == 0};
            if (!_halfedge[halfedge].isForward() || (!flat[0] && !flat[1])) 
            {
                return;
            }

            const vec3 edgeVec = _vertPos[_halfedge[halfedge]._endVert] -
                _vertPos[_halfedge[halfedge]._startVert];

            if (flat[0] && flat[1]) 
            {
                tangent = vec4(edgeVec / 3.0, 1);
                otherTangent = vec4(-edgeVec / 3.0, 1);
            } else if (flat[0]) 
            {
                tangent = vec4((edgeVec + vec3(otherTangent)) / 2.0, 1);
            } else {
                otherTangent = vec4((-edgeVec + vec3(tangent)) / 2.0, 1);
            }
        });
    }

    /**
    * Redistribute the tangents around each vertex so that the angles between them
    * have the same ratios as the angles of the triangles between the corresponding
    * edges. This avoids folding the output shape and gives smoother results. There
    * must be at least one fixed halfedge on a vertex for that vertex to be
    * operated on. If there is only one, then that halfedge is not treated as
    * fixed, but the whole circle is turned to an average orientation.
    */
    void Manifold::Impl::DistributeTangents(const Bools& fixedHalfedges)
    {
        const int numHalfedge = (int)fixedHalfedges.size();
        for_each_n(
            autoPolicy(numHalfedge, (size_t)1e4), countAt(0), numHalfedge,
            [this, &fixedHalfedges](int halfedge) 
        {
            if (!fixedHalfedges[halfedge]) return;

            if (IsMarkedInsideQuad(halfedge))
            {
                halfedge = NextHalfedge(_halfedge[halfedge]._pairedHalfedge);
            }

            vec3 normal(0.0);
            TArray<double> currentAngle;
            TArray<double> desiredAngle;

            const vec3 approxNormal = _vertNormal[_halfedge[halfedge]._startVert];
            const vec3 center = _vertPos[_halfedge[halfedge]._startVert];
            vec3 lastEdgeVec =
                SafeNormalize(_vertPos[_halfedge[halfedge]._endVert] - center);
            const vec3 firstTangent =
                SafeNormalize(vec3(_halfedgeTangent[halfedge]));
            vec3 lastTangent = firstTangent;
            int current = halfedge;
            do 
            {
                current = NextHalfedge(_halfedge[current]._pairedHalfedge);
                if (IsMarkedInsideQuad(current)) continue;
                const vec3 thisEdgeVec =
                    SafeNormalize(_vertPos[_halfedge[current]._endVert] - center);
                const vec3 thisTangent =
                    SafeNormalize(vec3(_halfedgeTangent[current]));
                normal += glm::cross(thisTangent, lastTangent);
                // cumulative sum
                desiredAngle.push_back(
                    AngleBetween(thisEdgeVec, lastEdgeVec) +
                    (desiredAngle.size() > 0 ? desiredAngle.back() : 0));
                if (current == halfedge) 
                {
                    currentAngle.push_back(kTwoPi);
                }
                else 
                {
                    currentAngle.push_back(AngleBetween(thisTangent, firstTangent));
                    if (glm::dot(approxNormal, glm::cross(thisTangent, firstTangent)) < 0 ) 
                    {
                        currentAngle.back() = kTwoPi - currentAngle.back();
                    }
                }
                lastEdgeVec = thisEdgeVec;
                lastTangent = thisTangent;
            } while (!fixedHalfedges[current]);

            if (currentAngle.size() == 1 || glm::dot(normal, normal) == 0) return;

            const double scale = currentAngle.back() / desiredAngle.back();
            double offset = 0;
            if (current == halfedge)
            {  // only one - find average offset
                for (size_t i = 0; i < currentAngle.size(); ++i) 
                {
                    offset += Wrap(currentAngle[i] - scale * desiredAngle[i]);
                }
                offset /= currentAngle.size();
            }

            current = halfedge;
            size_t i = 0;
            do 
            {
                current = NextHalfedge(_halfedge[current]._pairedHalfedge);
                if (IsMarkedInsideQuad(current)) continue;
                desiredAngle[i] *= scale;
                const double lastAngle = i > 0 ? desiredAngle[i - 1] : 0;
                // shrink obtuse angles
                if (desiredAngle[i] - lastAngle > kPi) 
                {
                    desiredAngle[i] = lastAngle + kPi;
                } 
                else if (i + 1 < desiredAngle.size() && scale * desiredAngle[i + 1] - desiredAngle[i] > kPi) 
                {
                    desiredAngle[i] = scale * desiredAngle[i + 1] - kPi;
                }
                const double angle = currentAngle[i] - desiredAngle[i] - offset;
                vec3 tangent(_halfedgeTangent[current]);
                const quat q = glm::angleAxis(angle, glm::normalize(normal));
                _halfedgeTangent[current] =
                    vec4(glm::rotate(q, tangent), _halfedgeTangent[current].w);
                ++i;
            } while (!fixedHalfedges[current]);
        });
    }

    /**
    * Calculates _halfedgeTangent, allowing the manifold to be refined and
    * smoothed. The tangents form weighted cubic Beziers along each edge. This
    * function creates circular arcs where possible (minimizing maximum curvature),
    * constrained to the indicated property normals. Across edges that form
    * discontinuities in the normals, the tangent vectors are zero-length, allowing
    * the shape to form a sharp corner with minimal oscillation.
    */
    void Manifold::Impl::CreateTangents(int normalIdx) 
    {
        ZoneScoped;
        const int numVert     =   (int)NumVert();
        const int numHalfedge =   (int)_halfedge.size();
        _halfedgeTangent.resize(0);
        TArray<vec4> tangent(numHalfedge);
        Bools fixedHalfedge(numHalfedge, false);

        Ints vertHalfedge = VertHalfedge();
        for_each_n(
            autoPolicy(numVert, (size_t)1e4), vertHalfedge.begin(), numVert,
            [this, &tangent, &fixedHalfedge, normalIdx](int e) {
            struct FlatNormal {
                bool isFlatFace;
                vec3 normal;
            };

            ivec2 faceEdges(-1, -1);

            ForVert<FlatNormal>(
                e,
                [normalIdx, this](int halfedge) {
                const vec3 normal = GetNormal(halfedge, normalIdx);
                const vec3 diff = _faceNormal[halfedge / 3] - normal;
                return FlatNormal(
                    {glm::dot(diff, diff) < kPrecision * kPrecision, normal});
            },
                [&faceEdges, &tangent, &fixedHalfedge, this](
                    int halfedge, const FlatNormal& here, const FlatNormal& next) {
                if (IsInsideQuad(halfedge)) {
                    tangent[halfedge] = {0, 0, 0, -1};
                    return;
                }
                // mark special edges
                const vec3 diff = next.normal - here.normal;
                const bool differentNormals =
                    glm::dot(diff, diff) > kPrecision * kPrecision;
                if (differentNormals || here.isFlatFace != next.isFlatFace) {
                    fixedHalfedge[halfedge] = true;
                    if (faceEdges[0] == -1) {
                        faceEdges[0] = halfedge;
                    } else if (faceEdges[1] == -1) {
                        faceEdges[1] = halfedge;
                    } else {
                        faceEdges[0] = -2;
                    }
                }
                // calculate tangents
                if (differentNormals) {
                    const vec3 edgeVec = _vertPos[_halfedge[halfedge]._endVert] -
                        _vertPos[_halfedge[halfedge]._startVert];
                    const vec3 dir = glm::cross(here.normal, next.normal);
                    tangent[halfedge] = CircularTangent(
                        (glm::dot(dir, edgeVec) < 0 ? -1.0 : 1.0) * dir, edgeVec);
                } else {
                    tangent[halfedge] = TangentFromNormal(here.normal, halfedge);
                }
            });

            if (faceEdges[0] >= 0 && faceEdges[1] >= 0) {
                const vec3 edge0 = _vertPos[_halfedge[faceEdges[0]]._endVert] -
                    _vertPos[_halfedge[faceEdges[0]]._startVert];
                const vec3 edge1 = _vertPos[_halfedge[faceEdges[1]]._endVert] -
                    _vertPos[_halfedge[faceEdges[1]]._startVert];
                const vec3 newTangent = glm::normalize(edge0) - glm::normalize(edge1);
                tangent[faceEdges[0]] = CircularTangent(newTangent, edge0);
                tangent[faceEdges[1]] = CircularTangent(-newTangent, edge1);
            } else if (faceEdges[0] == -1 && faceEdges[0] == -1) {
                fixedHalfedge[e] = true;
            }
        });

        _halfedgeTangent.swap(tangent);
        DistributeTangents(fixedHalfedge);
    }

    /**
    * Calculates _halfedgeTangent, allowing the manifold to be refined and
    * smoothed. The tangents form weighted cubic Beziers along each edge. This
    * function creates circular arcs where possible (minimizing maximum curvature),
    * constrained to the vertex normals. Where sharpenedEdges are specified, the
    * tangents are shortened that intersect the sharpened edge, concentrating the
    * curvature there, while the tangents of the sharp edges themselves are aligned
    * for continuity.
    */
    void Manifold::Impl::CreateTangents(std::vector<Smoothness> sharpenedEdges) 
    {
        ZoneScoped;
        const int numHalfedge = (int)_halfedge.size();
        _halfedgeTangent.resize(0);
        TArray<vec4> tangent(numHalfedge);
        Bools fixedHalfedge(numHalfedge, false);

        Ints vertHalfedge = VertHalfedge();
        Bools triIsFlatFace = FlatFaces();
        Ints vertFlatFace = VertFlatFace(triIsFlatFace);
        TArray<vec3> vertNormal = _vertNormal;
        for (size_t v = 0; v < NumVert(); ++v) {
            if (vertFlatFace[v] >= 0) {
                vertNormal[v] = _faceNormal[vertFlatFace[v]];
            }
        }

        for_each_n(autoPolicy(numHalfedge, (size_t)1e4), countAt(0), numHalfedge,
            [&tangent, &vertNormal, this](const int edgeIdx)
        {
            tangent[edgeIdx] =
                IsInsideQuad(edgeIdx)
                ? vec4(0, 0, 0, -1)
                : TangentFromNormal(
                    vertNormal[_halfedge[edgeIdx]._startVert], edgeIdx);
        });

        _halfedgeTangent.swap(tangent);

        // Add sharpened edges around _faces, just on the face side.
        for (size_t tri = 0; tri < NumTri(); ++tri) 
        {
            if (!triIsFlatFace[tri]) continue;
            for (const int j : {0, 1, 2}) 
            {
                const int tri2 = _halfedge[3 * tri + j]._pairedHalfedge / 3;
                if (!triIsFlatFace[tri2] || !_meshRelation.triRef[tri].SameFace(_meshRelation.triRef[tri2])) 
                {
                    sharpenedEdges.push_back({3 * tri + j, 0});
                }
            }
        }

        using Pair = std::pair<Smoothness, Smoothness>;
        // Fill in missing pairs with default smoothness = 1.
        std::map<int, Pair> edges;
        for (Smoothness edge : sharpenedEdges) 
        {
            if (edge.smoothness >= 1) continue;
            const bool forward = _halfedge[edge.halfedge].isForward();
            const int pair = _halfedge[edge.halfedge]._pairedHalfedge;
            const int idx = forward ? (int)edge.halfedge : pair;
            if (edges.find(idx) == edges.end()) 
            {
                edges[idx] = {edge, {static_cast<size_t>(pair), 1}};
                if (!forward)
                    std::swap(edges[idx].first, edges[idx].second);
            } 
            else 
            {
                Smoothness& e = forward ? edges[idx].first : edges[idx].second;
                e.smoothness = std::min(edge.smoothness, e.smoothness);
            }
        }

        std::map<int, std::vector<Pair>> vertTangents;
        for (const auto& value : edges) 
        {
            const Pair edge = value.second;
            vertTangents[_halfedge[edge.first.halfedge]._startVert].push_back(edge);
            vertTangents[_halfedge[edge.second.halfedge]._startVert].push_back({edge.second, edge.first});
        }

        const int numVert = (int)NumVert();
        for_each_n(
            autoPolicy(numVert, (size_t)1e4), countAt(0), numVert,
            [this, &vertTangents, &fixedHalfedge, &vertHalfedge,
            &triIsFlatFace](int v) {
            auto it = vertTangents.find(v);
            if (it == vertTangents.end()) {
                fixedHalfedge[vertHalfedge[v]] = true;
                return;
            }
            const std::vector<Pair>& vert = it->second;
            // Sharp edges that end are smooth at their terminal vert.
            if (vert.size() == 1) 
                return;
            if (vert.size() == 2) 
            {  // Make continuous edge
                const int first   = (int)vert[0].first.halfedge;
                const int second  = (int)vert[1].first.halfedge;
                fixedHalfedge[first] = true;
                fixedHalfedge[second] = true;
                const vec3 newTangent = glm::normalize(vec3(_halfedgeTangent[first]) -
                    vec3(_halfedgeTangent[second]));

                const vec3 pos = _vertPos[_halfedge[first]._startVert];
                _halfedgeTangent[first] = CircularTangent(
                    newTangent, _vertPos[_halfedge[first]._endVert] - pos);
                _halfedgeTangent[second] = CircularTangent(
                    -newTangent, _vertPos[_halfedge[second]._endVert] - pos);

                double smoothness =
                    (vert[0].second.smoothness + vert[1].first.smoothness) / 2;
                ForVert(first, [this, &smoothness, &vert, first,
                    second](int current) {
                    if (current == second) {
                        smoothness =
                            (vert[1].second.smoothness + vert[0].first.smoothness) / 2;
                    } else if (current != first && !IsMarkedInsideQuad(current)) {
                        SharpenTangent(current, smoothness);
                    }
                });
            } else {  // Sharpen vertex uniformly
                double smoothness = 0;
                double denom = 0;
                for (const Pair& pair : vert) {
                    smoothness += pair.first.smoothness;
                    smoothness += pair.second.smoothness;
                    denom += pair.first.smoothness == 0 ? 0 : 1;
                    denom += pair.second.smoothness == 0 ? 0 : 1;
                }
                smoothness /= denom;

                ForVert((int)vert[0].first.halfedge,
                    [this, &triIsFlatFace, smoothness](int current) 
                {
                    if (!IsMarkedInsideQuad(current)) 
                    {
                        const int pair = _halfedge[current]._pairedHalfedge;
                        SharpenTangent(current, triIsFlatFace[current / 3] ||triIsFlatFace[pair / 3]? 0: smoothness);
                    }
                });
            }
        });

        LinearizeFlatTangents();
        DistributeTangents(fixedHalfedge);
    }

    void Manifold::Impl::Refine(std::function<int(vec3, vec4, vec4)> edgeDivisions,bool keepInterior)
    {
        if (IsEmpty()) 
            return;
        Manifold::Impl old = *this;
        TArray<Barycentric> vertBary = Subdivide(edgeDivisions, keepInterior);
        if (vertBary.size() == 0) 
            return;

        if (old._halfedgeTangent.size() == old._halfedge.size()) 
        {
            for_each_n(autoPolicy(NumTri(), (size_t)1e4), countAt(0), NumVert(),
                InterpTri({_vertPos, vertBary, &old}));
        }

        _halfedgeTangent.resize(0);
        Finish();
        CreateFaces();
        _meshRelation.originalID = -1;
    }

}