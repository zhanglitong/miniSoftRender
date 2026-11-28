
#include    <algorithm>
#include    <atomic>
#include    <map>
#include    <optional>
#include    "./impl.h"
#include    "./hashtable.h"
#include    "./parallel.h"
#include    "./svd.h"

#ifdef MANIFOLD_EXPORT
    #include <string.h>
    #include <iostream>
#endif



namespace manifold 
{
    constexpr   uint64_t    kRemove =   std::numeric_limits<uint64_t>::max();
    using       ArrayInt            =   TArray<int>;
    using       ArrayUint           =   TArray<uint32_t>;
    using       ArrayUint64         =   TArray<uint64_t>;
    using       ViewVec3            =   TArrayView<vec3>;
    using       CViewVec3           =   TArrayView<const vec3>;
    using       CViewHalfedge       =   TArrayView<const Halfedge>;
    using       ViewInt             =   TArrayView<int>;


    void AtomicAddVec3(vec3& target, const vec3& add) 
    {
        for (int i : {0, 1, 2})
        {
            std::atomic<double>& tar =  reinterpret_cast<std::atomic<double>&>(target[i]);
            double old_val = tar.load(std::memory_order_relaxed);
            while (!tar.compare_exchange_weak(old_val, old_val + add[i],std::memory_order_relaxed)) 
            {
            }
        }
    }

    struct Transform4x3 
    {
        const mat3x4 transform;

        vec3 operator()(vec3 position) { return transform * vec4(position, 1.0); }
    };

    template <bool calculateTriNormal>
    struct AssignNormals 
    {
        ViewVec3        faceNormal;
        ViewVec3        vertNormal;
        CViewVec3       vertPos;
        CViewHalfedge   _halfedges;

        void operator()(size_t face)
        {
            vec3& triNormal = faceNormal[face];

            ivec3 triVerts;
            for (int i : {0, 1, 2}) triVerts[i] = _halfedges[3 * face + i]._startVert;

            vec3 edge[3];
            for (int i : {0, 1, 2}) {
                const int j = (i + 1) % 3;
                edge[i] = glm::normalize(vertPos[triVerts[j]] - vertPos[triVerts[i]]);
            }

            if (calculateTriNormal) {
                triNormal = glm::normalize(glm::cross(edge[0], edge[1]));
                if (std::isnan(triNormal.x)) triNormal = vec3(0, 0, 1);
            }

            // corner angles
            vec3 phi;
            double dot = -glm::dot(edge[2], edge[0]);
            phi[0] = dot >= 1 ? 0 : (dot <= -1 ? kPi : std::acos(dot));
            dot = -glm::dot(edge[0], edge[1]);
            phi[1] = dot >= 1 ? 0 : (dot <= -1 ? kPi : std::acos(dot));
            phi[2] = kPi - phi[0] - phi[1];

            // assign weighted sum
            for (int i : {0, 1, 2}) {
                AtomicAddVec3(vertNormal[triVerts[i]], phi[i] * triNormal);
            }
        }
    };

    struct UpdateMeshID 
    {
        const HashTableD<uint32_t> meshIDold2new;

        void operator()(TriRef& _ref) { _ref.meshID = meshIDold2new[_ref.meshID]; }
    };

    struct CoplanarEdge 
    {
        TArrayView<std::pair<int, int>> face2face;
        TArrayView<double> triArea;
        CViewHalfedge halfedge;
        CViewVec3 vertPos;
        TArrayView<const TriRef> triRef;
        TArrayView<const ivec3> triProp;
        const int numProp;
        const double epsilon;
        const double tolerance;

        void operator()(const int edgeIdx) 
        {
            const Halfedge edge = halfedge[edgeIdx];
            const Halfedge pair = halfedge[edge._pairedHalfedge];
            const int edgeFace = edgeIdx / 3;
            const int pairFace = edge._pairedHalfedge / 3;

            if (triRef[edgeFace].meshID != triRef[pairFace].meshID) return;

            const vec3 base = vertPos[edge._startVert];
            const int baseNum = edgeIdx - 3 * edgeFace;
            const int jointNum = edge._pairedHalfedge - 3 * pairFace;

            if (numProp > 0) 
            {
                if (triProp[edgeFace][baseNum] != triProp[pairFace][next3(jointNum)] ||
                    triProp[edgeFace][next3(baseNum)] != triProp[pairFace][jointNum])
                    return;
            }

            if (!edge.isForward()) 
                return;

            const int       edgeNum     =   baseNum == 0 ? 2 : baseNum - 1;
            const int       pairNum     =   jointNum == 0 ? 2 : jointNum - 1;
            const vec3      jointVec    =   vertPos[pair._startVert] - base;
            const vec3      edgeVec     =   vertPos[halfedge[3 * edgeFace + edgeNum]._startVert] - base;
            const vec3      pairVec     =   vertPos[halfedge[3 * pairFace + pairNum]._startVert] - base;

            const double    length      =   std::max(glm::length(jointVec), glm::length(edgeVec));
            const double    lengthPair  =   std::max(glm::length(jointVec), glm::length(pairVec));
            vec3            normal      =   glm::cross(jointVec, edgeVec);
            const double    area        =   glm::length(normal);
            const double    areaPair    =   glm::length(glm::cross(pairVec, jointVec));

            // make sure we only write this once
            if (edgeIdx % 3 == 0) 
                triArea[edgeFace] = area;
            // Don't link degenerate triangles
            if (area < length * epsilon || areaPair < lengthPair * epsilon) 
                return;

            const double volume = std::abs(glm::dot(normal, pairVec));
            // Only operate on coplanar triangles
            if (volume > std::max(area, areaPair) * tolerance) 
                return;

            face2face[edgeIdx] = std::make_pair(edgeFace, pairFace);
        }
    };

    struct CheckCoplanarity 
    {
        ViewInt           comp2tri;
        CViewHalfedge     halfedge;
        CViewVec3         vertPos;
        std::vector<int>* components;
        const double      tolerance;

        void operator()(int tri) 
        {
            const int component     =   (*components)[tri];
            const int referenceTri  =   reinterpret_cast<std::atomic<int>*>(&comp2tri[component])->load(std::memory_order_relaxed);
            if (referenceTri < 0 || referenceTri == tri) return;

            const vec3 origin = vertPos[halfedge[3 * referenceTri]._startVert];
            const vec3 normal = glm::normalize(
                glm::cross(vertPos[halfedge[3 * referenceTri + 1]._startVert] - origin,
                    vertPos[halfedge[3 * referenceTri + 2]._startVert] - origin));

            for (const int i : {0, 1, 2}) 
            {
                const vec3 vert = vertPos[halfedge[3 * tri + i]._startVert];
                // If any component vertex is not coplanar with the component's reference
                // triangle, unmark the entire component so that none of its triangles are
                // marked coplanar.
                if (std::abs(glm::dot(normal, vert - origin)) > tolerance) 
                {
                    reinterpret_cast<std::atomic<int>*>(&comp2tri[component])
                        ->store(-1, std::memory_order_relaxed);
                    break;
                }
            }
        }
    };

    int GetLabels(std::vector<int>& components,const PairInts& edges, int numNodes) 
    {
        UnionFind<> uf(numNodes);
        for (auto edge : edges) {
            if (edge.first == -1 || edge.second == -1) continue;
            uf.unionXY(edge.first, edge.second);
        }

        return uf.connectedComponents(components);
    }

    void DedupePropVerts(manifold::IVec3s& triProp,
        const PairInts& vert2vert,
        size_t numPropVert) 
    {
        ZoneScoped;
        std::vector<int> vertLabels;
        const int numLabels = GetLabels(vertLabels, vert2vert, (int)numPropVert);

        std::vector<int> label2vert(numLabels);
        for (size_t v = 0; v < numPropVert; ++v) label2vert[vertLabels[v]] = int(v);
        for (auto& prop : triProp)
            for (int i : {0, 1, 2}) prop[i] = label2vert[vertLabels[prop[i]]];
    }



    std::atomic<uint32_t> Manifold::Impl::_meshIDCounter(1);

    uint32_t Manifold::Impl::ReserveIDs(uint32_t n) 
    {
        return Manifold::Impl::_meshIDCounter.fetch_add(n, std::memory_order_relaxed);
    }

    /**
    * Create either a unit tetrahedron, cube or octahedron. The cube is in the
    * first octant, while the others are symmetric about the origin.
    */
    Manifold::Impl::Impl(Shape shape, const mat3x4 m) 
    {
        std::vector<vec3> vertPos;
        std::vector<ivec3> triVerts;
        switch (shape)
        {
        case Shape::Tetrahedron:
            vertPos = {{-1.0, -1.0, 1.0},
                {-1.0, 1.0, -1.0},
                {1.0, -1.0, -1.0},
                {1.0, 1.0, 1.0}};
            triVerts = {{2, 0, 1}, {0, 3, 1}, {2, 3, 0}, {3, 2, 1}};
            break;
        case Shape::Cube:
            vertPos = {{0.0, 0.0, 0.0},  //
                {0.0, 0.0, 1.0},  //
                {0.0, 1.0, 0.0},  //
                {0.0, 1.0, 1.0},  //
                {1.0, 0.0, 0.0},  //
                {1.0, 0.0, 1.0},  //
                {1.0, 1.0, 0.0},  //
                {1.0, 1.0, 1.0}};
            triVerts = {{1, 0, 4}, {2, 4, 0},  //
                {1, 3, 0}, {3, 1, 5},  //
                {3, 2, 0}, {3, 7, 2},  //
                {5, 4, 6}, {5, 1, 4},  //
                {6, 4, 2}, {7, 6, 2},  //
                {7, 3, 5}, {7, 5, 6}};
            break;
        case Shape::Octahedron:
            vertPos = {{1.0, 0.0, 0.0},   //
                {-1.0, 0.0, 0.0},  //
                {0.0, 1.0, 0.0},   //
                {0.0, -1.0, 0.0},  //
                {0.0, 0.0, 1.0},   //
                {0.0, 0.0, -1.0}};
            triVerts = {{0, 2, 4}, {1, 5, 3},  //
                {2, 1, 4}, {3, 5, 0},  //
                {1, 3, 4}, {0, 5, 2},  //
                {3, 0, 4}, {2, 5, 1}};
            break;
        }
        _vertPos = vertPos;
        for (auto& v : _vertPos) v = m * vec4(v, 1.0);
        CreateHalfedges(triVerts);
        Finish();
        InitializeOriginal();
        CreateFaces();
    }

    void Manifold::Impl::RemoveUnreferencedVerts() 
    {
        ZoneScoped;
        const int numVert = (int)NumVert();
        ArrayInt keep(numVert, 0);
        auto policy = autoPolicy(numVert, (size_t)1e5);
        for_each(policy, _halfedge.cbegin(), _halfedge.cend(), [&keep](Halfedge h) 
        {
            if (h._startVert >= 0) 
            {
                reinterpret_cast<std::atomic<int>*>(&keep[h._startVert])->store(1, std::memory_order_relaxed);
            }
        });

        for_each_n(policy, countAt(0), numVert, [&keep, this](size_t v) 
        {
            if (keep[v] == 0) 
            {
                _vertPos[v] = vec3(NAN);
            }
        });
    }

    void Manifold::Impl::InitializeOriginal(bool keepFaceID) 
    {
        const int meshID = ReserveIDs(1);
        _meshRelation.originalID = meshID;
        auto& triRef = _meshRelation.triRef;
        triRef.resize(NumTri());
        for_each_n(autoPolicy(NumTri(), (size_t)1e5), countAt(0), NumTri(),
            [meshID, keepFaceID, &triRef](const int tri) 
        {
            triRef[tri] = {meshID, meshID, tri,keepFaceID ? triRef[tri].faceID : tri};
        });
        _meshRelation.meshIDtransform.clear();
        _meshRelation.meshIDtransform[meshID] = {meshID};
    }

    void Manifold::Impl::CreateFaces() 
    {
        ZoneScoped;
        PairInts face2face(_halfedge.size(), {-1, -1});
        PairInts vert2vert(_halfedge.size(), {-1, -1});
        Doubes triArea(NumTri());

        const size_t numProp = NumProp();
        if (numProp > 0) 
        {
            for_each_n(
                autoPolicy(_halfedge.size(), (size_t)1e4), countAt(0), _halfedge.size(),
                [&vert2vert, numProp, this](const int edgeIdx) 
            {
                const Halfedge edge = _halfedge[edgeIdx];
                const Halfedge pair = _halfedge[edge._pairedHalfedge];
                const int edgeFace = edgeIdx / 3;
                const int pairFace = edge._pairedHalfedge / 3;

                if (_meshRelation.triRef[edgeFace].meshID !=
                    _meshRelation.triRef[pairFace].meshID)
                    return;

                const int baseNum = edgeIdx - 3 * edgeFace;
                const int jointNum = edge._pairedHalfedge - 3 * pairFace;

                const int prop0 = _meshRelation.triProperties[edgeFace][baseNum];
                const int prop1 = _meshRelation.triProperties[pairFace][jointNum == 2 ? 0 : jointNum + 1];
                if (prop0 == prop1) return;

                bool propEqual = true;
                for (size_t p = 0; p < numProp; ++p) 
                {
                    if (_meshRelation.properties[numProp * prop0 + p] !=_meshRelation.properties[numProp * prop1 + p]) 
                    {
                        propEqual = false;
                        break;
                    }
                }
                if (propEqual) 
                {
                    vert2vert[edgeIdx] = std::make_pair(prop0, prop1);
                }
            });
            DedupePropVerts(_meshRelation.triProperties, vert2vert, NumPropVert());
        }

        for_each_n(autoPolicy(_halfedge.size(), (size_t)1e4)
            , countAt(0)
            , _halfedge.size()
            , CoplanarEdge(
                {
                    face2face
                    , triArea
                , _halfedge
                , _vertPos
                ,_meshRelation.triRef
                , _meshRelation.triProperties
                ,_meshRelation.numProp
                , _epsilon
                , _tolerance}));

        std::vector<int> components;
        const int numComponent = GetLabels(components, face2face, (int)NumTri());

        ArrayInt comp2tri(numComponent, -1);
        for (size_t tri = 0; tri < NumTri(); ++tri) 
        {
            const int comp = components[tri];
            const int current = comp2tri[comp];
            if (current < 0 || triArea[tri] > triArea[current]) 
            {
                comp2tri[comp]    =   (int)tri;
                triArea[comp]     =   triArea[tri];
            }
        }

        for_each_n(   autoPolicy(_halfedge.size(), (size_t)1e4)
            , countAt(0)
            , NumTri()
            , CheckCoplanarity({comp2tri, _halfedge, _vertPos, &components, _tolerance}));

        TriRefs& triRef = _meshRelation.triRef;
        for (size_t tri = 0; tri < NumTri(); ++tri) 
        {
            const int referenceTri = comp2tri[components[tri]];
            if (referenceTri >= 0) 
            {
                triRef[tri].faceID = referenceTri;
            }
        }
    }

    /**
    * Create the _halfedge data structure from an input triVerts array like Mesh.
    */
    void Manifold::Impl::CreateHalfedges(const IVec3s& triVerts) 
    {
        ZoneScoped;
        const size_t numTri = triVerts.size();
        const int numHalfedge = (int)(3 * numTri);
        // drop the old value first to avoid copy
        _halfedge.resize(0);
        _halfedge.resize(numHalfedge);
        ArrayUint64 edge(numHalfedge);
        ArrayInt ids(numHalfedge);
        auto policy = autoPolicy(numTri, (size_t)1e5);
        sequence(ids.begin(), ids.end());
        for_each_n(policy, countAt(0), numTri,[this, &edge, &triVerts](const int tri) 
        {
            const ivec3& verts = triVerts[tri];
            for (const int i : {0, 1, 2}) 
            {
                const int j    =   (i + 1) % 3;
                const int e    =   3 * tri + i;
                _halfedge[e]   =   {verts[i], verts[j], -1};
                // Sort the forward _halfedges in front of the backward ones
                // by setting the highest-order bit.
                edge[e]        =   uint64_t(verts[i] < verts[j] ? 1 : 0) << 63 | ((uint64_t)std::min(verts[i], verts[j])) << 32 | (uint64_t)std::max(verts[i], verts[j]);
            }
        });
        // Stable sort is required here so that _halfedges from the same face are
        // paired together (the triangles were created in face order). In some
        // degenerate situations the triangulator can add the same internal edge in
        // two different _faces, causing this edge to not be 2-manifold. These are
        // fixed by duplicating verts in SimplifyTopology.
        stable_sort(ids.begin(), ids.end(), [&edge](const int& a, const int& b) 
        {
            return edge[a] < edge[b];
        });

        // Mark opposed triangles for removal - this may strand unreferenced verts
        // which are removed later by RemoveUnreferencedVerts() and Finish().
        const int numEdge = numHalfedge / 2;
        for (int i = 0; i < numEdge; ++i)
        {
            const int pair0 = ids[i];
            Halfedge h0 = _halfedge[pair0];
            int k = i + numEdge;
            while (1) 
            {
                const int pair1 = ids[k];
                Halfedge h1 = _halfedge[pair1];
                if (h0._startVert != h1._endVert || h0._endVert != h1._startVert)
                    break;
                if (_halfedge[NextHalfedge(pair0)]._endVert ==_halfedge[NextHalfedge(pair1)]._endVert) 
                {
                    h0 = {-1, -1, -1};
                    h1 = {-1, -1, -1};
                    // Reorder so that remaining edges pair up
                    if (k != i + numEdge)
                        std::swap(ids[i + numEdge], ids[k]);
                    break;
                }
                ++k;
                if (k >= numHalfedge) 
                    break;
            }
        }

        // Once sorted, the first half of the range is the forward _halfedges, which
        // correspond to their backward pair at the same offset in the second half
        // of the range.
        for_each_n(policy, countAt(0), numEdge, [this, &ids, numEdge](int i) 
        {
            const int pair0 = ids[i];
            const int pair1 = ids[i + numEdge];
            if (_halfedge[pair0]._startVert >= 0) 
            {
                _halfedge[pair0]._pairedHalfedge = pair1;
                _halfedge[pair1]._pairedHalfedge = pair0;
            }
        });
    }

    /**
    * Does a full recalculation of the face bounding boxes, including updating
    * the collider, but does not resort the _faces.
    */
    void Manifold::Impl::Update() 
    {
        CalculateBBox();
        Boxs faceBox;
        ArrayUint faceMorton;
        GetFaceBoxMorton(faceBox, faceMorton);
        _collider.UpdateBoxes(faceBox);
    }

    void Manifold::Impl::MarkFailure(Error status) 
    {
        _bBox = Box();
        _vertPos.resize(0);
        _halfedge.resize(0);
        _vertNormal.resize(0);
        _faceNormal.resize(0);
        _halfedgeTangent.resize(0);
        _meshRelation = MeshRelationD();
        _status = status;
    }

    void Manifold::Impl::Warp(std::function<void(vec3&)> warpFunc) 
    {
        WarpBatch([&warpFunc](ViewVec3 vecs) 
        {
            for_each(ExecutionPolicy::Seq, vecs.begin(), vecs.end(), warpFunc);
        });
    }

    void Manifold::Impl::WarpBatch(std::function<void(ViewVec3)> warpFunc) 
    {
        warpFunc(_vertPos.view());
        CalculateBBox();
        if (!IsFinite()) 
        {
            MarkFailure(Error::NonFiniteVertex);
            return;
        }
        Update();
        _faceNormal.resize(0);  // force recalculation of triNormal
        CalculateNormals();
        SetEpsilon();
        Finish();
        CreateFaces();
        _meshRelation.originalID = -1;
    }

    Manifold::Impl Manifold::Impl::Transform(const mat3x4& _transform) const 
    {
        ZoneScoped;
        if (_transform == mat3x4(1.0)) return *this;
        auto policy = autoPolicy(NumVert());
        Impl result;
        if (_status != Manifold::Error::NoError) 
        {
            result._status = _status;
            return result;
        }
        if (!isfinite(_transform)) 
        {
            result.MarkFailure(Error::NonFiniteVertex);
            return result;
        }
        result._collider = _collider;
        result._meshRelation = _meshRelation;
        result._epsilon = _epsilon;
        result._tolerance = _tolerance;
        result._bBox = _bBox;
        result._halfedge = _halfedge;
        result._halfedgeTangent.resize(_halfedgeTangent.size());

        result._meshRelation.originalID = -1;
        for (auto& m : result._meshRelation.meshIDtransform) 
        {
            m.second.transform = _transform * Mat4(m.second.transform);
        }

        result._vertPos.resize(NumVert());
        result._faceNormal.resize(_faceNormal.size());
        result._vertNormal.resize(_vertNormal.size());
        transform(_vertPos.begin(), _vertPos.end(), result._vertPos.begin(),
            Transform4x3({_transform}));

        mat3 normalTransform = NormalTransform(_transform);
        transform(_faceNormal.begin(), _faceNormal.end(), result._faceNormal.begin(),TransformNormals({normalTransform}));
        transform(_vertNormal.begin(), _vertNormal.end(), result._vertNormal.begin(),TransformNormals({normalTransform}));

        const bool invert = glm::determinant(mat3(_transform)) < 0;

        if (_halfedgeTangent.size() > 0) 
        {
            for_each_n(   policy
                , countAt(0)
                , _halfedgeTangent.size()
                , TransformTangents({result._halfedgeTangent, 0, mat3(_transform),invert, _halfedgeTangent, _halfedge}));
        }

        if (invert) 
        {
            for_each_n(policy, countAt(0), result.NumTri(),FlipTris({result._halfedge}));
        }

        // This optimization does a cheap collider update if the transform is
        // axis-aligned.
        if (!result._collider.Transform(_transform)) result.Update();

        result.CalculateBBox();
        // Scale epsilon by the norm of the 3x3 portion of the transform.
        result._epsilon *= SpectralNorm(mat3(_transform));
        // Maximum of inherited epsilon loss and translational epsilon loss.
        result.SetEpsilon(result._epsilon);
        return result;
    }

    /**
    * Sets epsilon based on the bounding box, and limits its minimum value
    * by the optional input.
    */
    void Manifold::Impl::SetEpsilon(double minEpsilon, bool useSingle) 
    {
        _epsilon = MaxEpsilon(minEpsilon, _bBox);
        double minTol = _epsilon;
        if (useSingle)
            minTol      =   std::max(minTol, std::numeric_limits<float>::epsilon() * _bBox.Scale());
        _tolerance    =   std::max(_tolerance, minTol);
    }

    /**
    * If face normals are already present, this function uses them to compute
    * vertex normals (angle-weighted pseudo-normals); otherwise it also computes
    * the face normals. Face normals are only calculated when needed because
    * nearly degenerate _faces will accrue rounding error, while the Boolean can
    * retain their original normal, which is more accurate and can help with
    * merging coplanar _faces.
    *
    * If the face normals have been invalidated by an operation like Warp(),
    * ensure you do _faceNormal.resize(0) before calling this function to force
    * recalculation.
    */
    void Manifold::Impl::CalculateNormals()
    {
        ZoneScoped;
        _vertNormal.resize(NumVert());
        auto policy = autoPolicy(NumTri(), (size_t)1e4);
        fill(_vertNormal.begin(), _vertNormal.end(), vec3(0.0));
        bool calculateTriNormal = false;
        if (_faceNormal.size() != NumTri()) {
            _faceNormal.resize(NumTri());
            calculateTriNormal = true;
        }
        if (calculateTriNormal)
            for_each_n(
                policy, countAt(0), NumTri(),
                AssignNormals<true>({_faceNormal, _vertNormal, _vertPos, _halfedge}));
        else
            for_each_n(policy, countAt(0), NumTri(),AssignNormals<false>({_faceNormal, _vertNormal, _vertPos, _halfedge}));
        for_each(policy, _vertNormal.begin(), _vertNormal.end(),[](vec3& v) 
        { 
            v = SafeNormalize(v); 
        });
    }

    /**
    * Remaps all the contained meshIDs to new unique values to represent new
    * instances of these meshes.
    */
    void Manifold::Impl::IncrementMeshIDs()
    {
        HashTable<uint32_t> meshIDold2new(_meshRelation.meshIDtransform.size() * 2);
        // Update keys of the transform map
        std::map<int, Relation> oldTransforms;
        std::swap(_meshRelation.meshIDtransform, oldTransforms);
        const int numMeshIDs = (int)oldTransforms.size();
        int nextMeshID = ReserveIDs(numMeshIDs);
        for (const auto& pair : oldTransforms) 
        {
            meshIDold2new.D().insert(pair.first, nextMeshID);
            _meshRelation.meshIDtransform[nextMeshID++] = pair.second;
        }

        const size_t numTri = NumTri();
        for_each_n(
            autoPolicy(numTri, (size_t)1e5)
            , _meshRelation.triRef.begin()
            , numTri
            , UpdateMeshID({meshIDold2new.D()}));
    }

    /**
    * Returns a sparse array of the bounding box overlaps between the edges of
    * the input manifold, Q and the _faces of this manifold. Returned indices only
    * point to forward _halfedges.
    */
    SparseIndices Manifold::Impl::EdgeCollisions(const Impl& Q,bool inverted) const 
    {
        ZoneScoped;
        TArray<TmpEdge> edges = createTmpEdges(Q._halfedge);
        const size_t numEdge = edges.size();
        Boxs QedgeBB(numEdge);
        const auto& vertPos = Q._vertPos;
        auto policy = autoPolicy(numEdge, (size_t)1e5);
        for_each_n(
            policy
            , countAt(0)
            , numEdge
            , [&QedgeBB, &edges, &vertPos](const int e) 
        {
            QedgeBB[e] = Box(vertPos[edges[e]._first], vertPos[edges[e]._second]);
        });

        SparseIndices q1p2(0);
        if (inverted)
            q1p2 = _collider.Collisions<false, true>(QedgeBB.cview());
        else
            q1p2 = _collider.Collisions<false, false>(QedgeBB.cview());

        if (inverted)
            for_each(policy, countAt(0_uz), countAt(q1p2.size()),
                ReindexEdge<true>({edges, q1p2}));
        else
            for_each(policy, countAt(0_uz), countAt(q1p2.size()),
                ReindexEdge<false>({edges, q1p2}));
        return q1p2;
    }

    /**
    * Returns a sparse array of the input _vertices that project inside the XY
    * bounding boxes of the _faces of this manifold.
    */
    SparseIndices Manifold::Impl::VertexCollisionsZ(CViewVec3 vertsIn,bool inverted) const 
    {
        ZoneScoped;
        if (inverted)
            return _collider.Collisions<false, true>(vertsIn);
        else
            return _collider.Collisions<false, false>(vertsIn);
    }

}
