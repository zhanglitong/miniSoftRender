#pragma     once
#include    <map>
#include    "./collider.h"
#include    "./shared.h"
#include    "./sparse.h"
#include    "manifold/vec.h"
#include    "manifold/manifold.h"
#include    "manifold/polygon.h"


namespace manifold 
{

    using   TriRefs     =   TArray<TriRef>;
    using   IVec3s      =   TArray<ivec3>;
    using   Vec3s       =   TArray<vec3>;
    using   Vec4s       =   TArray<vec4>;
    using   Doubes      =   TArray<double>;
    using   Bools       =   TArray<bool>;
    using   Ints        =   TArray<int> ;
    using   Uint8s      =   TArray<uint8_t>;
    using   ViewVec3s   =   TArrayView<vec3>;

    struct  Manifold::Impl 
    {
        struct Relation 
        {
            int     originalID  =   -1;
            mat3x4  transform   =   mat3x4(1.0);
            bool    backSide    =   false;
        };

        using   RelationMap =   std::map<int, Relation>;
        struct  MeshRelationD 
        {
            /// The originalID of this Manifold if it is an original; -1 otherwise.
            int             originalID  =   -1;
            int             numProp     =   0;
            Doubes          properties;
            RelationMap     meshIDtransform;
            TriRefs         triRef;
            IVec3s          triProperties;
        };
        struct BaryIndices 
        {
            int tri;
            int start4;
            int end4;
        };
        enum class Shape 
        { 
            Tetrahedron, 
            Cube, 
            Octahedron 
        };

        enum class Property 
        { 
            Volume, 
            SurfaceArea 
        };

    public:
        Box               _bBox;
        double            _epsilon    =   -1;
        double            _tolerance  =   -1;
        Error             _status     =   Error::NoError;
        Vec3s             _vertPos;
        TArray<Halfedge>  _halfedge;
        Vec3s             _vertNormal;
        Vec3s             _faceNormal;
        Vec4s             _halfedgeTangent;
        MeshRelationD     _meshRelation;
        Collider          _collider;

        static std::atomic<uint32_t> _meshIDCounter;
        static uint32_t ReserveIDs(uint32_t);

        Impl() 
        {}

        Impl(Shape, const mat3x4 = mat3x4(1.0));

        template <typename Precision, typename I>
        Impl(const MeshGLP<Precision, I>& meshGL) 
        {
            const uint32_t numVert  = (uint32_t)meshGL.NumVert();
            const uint32_t numTri   = (uint32_t)meshGL.NumTri();

            if (meshGL.numProp < 3) 
            {
                MarkFailure(Error::MissingPositionProperties);
                return;
            }

            if (meshGL.mergeFromVert.size() != meshGL.mergeToVert.size()) 
            {
                MarkFailure(Error::MergeVectorsDifferentLengths);
                return;
            }

            if (!meshGL.runTransform.empty() && 12 * meshGL.runOriginalID.size() != meshGL.runTransform.size()) 
            {
                MarkFailure(Error::TransformWrongLength);
                return;
            }

            if (!meshGL.runOriginalID.empty() && !meshGL.runIndex.empty() &&
                meshGL.runOriginalID.size() + 1 != meshGL.runIndex.size() &&
                meshGL.runOriginalID.size() != meshGL.runIndex.size()) {
                MarkFailure(Error::RunIndexWrongLength);
                return;
            }

            if (!meshGL.faceID.empty() && meshGL.faceID.size() != meshGL.NumTri()) 
            {
                MarkFailure(Error::FaceIDWrongLength);
                return;
            }

            std::vector<int> prop2vert(numVert);
            std::iota(prop2vert.begin(), prop2vert.end(), 0);
            for (size_t i = 0; i < meshGL.mergeFromVert.size(); ++i) 
            {
                const uint32_t from   =   (uint32_t)meshGL.mergeFromVert[i];
                const uint32_t to     =   (uint32_t)meshGL.mergeToVert[i];
                if (from >= numVert || to >= numVert) 
                {
                    MarkFailure(Error::MergeIndexOutOfBounds);
                    return;
                }
                prop2vert[from] = to;
            }

            const auto numProp = meshGL.numProp - 3;
            _meshRelation.numProp = int(numProp);
            _meshRelation.properties.resize(meshGL.NumVert() * numProp);
            _tolerance = meshGL.tolerance;
            // This will have unreferenced duplicate positions that will be removed by
            // Impl::RemoveUnreferencedVerts().
            _vertPos.resize(meshGL.NumVert());

            for (size_t i = 0; i < meshGL.NumVert(); ++i) 
            {
                for (const int j : {0, 1, 2})
                    _vertPos[i][j] = meshGL.vertProperties[meshGL.numProp * i + j];
                for (size_t j = 0; j < numProp; ++j)
                    _meshRelation.properties[i * numProp + j] = meshGL.vertProperties[meshGL.numProp * i + 3 + j];
            }

            _halfedgeTangent.resize(meshGL.halfedgeTangent.size() / 4);
            for (size_t i = 0; i < _halfedgeTangent.size(); ++i) 
            {
                for (const int j : {0, 1, 2, 3})
                    _halfedgeTangent[i][j] = meshGL.halfedgeTangent[4 * i + j];
            }

            TriRefs triRef;
            if (!meshGL.runOriginalID.empty()) 
            {
                auto runIndex = meshGL.runIndex;
                const auto runEnd = meshGL.triVerts.size();
                if (runIndex.empty()) 
                {
                    runIndex = {0, static_cast<I>(runEnd)};
                } 
                else if (runIndex.size() == meshGL.runOriginalID.size()) 
                {
                    runIndex.push_back(static_cast<I>(runEnd));
                }
                triRef.resize(meshGL.NumTri());
                const auto startID = Impl::ReserveIDs((uint32_t)meshGL.runOriginalID.size());
                for (size_t i = 0; i < meshGL.runOriginalID.size(); ++i) 
                {
                    const int meshID        =   startID + int(i);
                    const int originalID    =   meshGL.runOriginalID[i];
                    for (size_t tri = runIndex[i] / 3; tri < runIndex[i + 1] / 3; ++tri) 
                    {
                        TriRef& _ref       =   triRef[tri];
                        _ref.meshID        =   meshID;
                        _ref.originalID    =   originalID;
                        _ref.tri           =   (int)(meshGL.faceID.empty() ? tri : meshGL.faceID[tri]);
                        _ref.faceID        =   (int)tri;
                    }

                    if (meshGL.runTransform.empty()) 
                    {
                        _meshRelation.meshIDtransform[meshID] = {originalID};
                    } 
                    else 
                    {
                        const Precision* m = meshGL.runTransform.data() + 12 * i;
                        _meshRelation.meshIDtransform[meshID] = {originalID,
                            {{m[0], m[1], m[2]},
                            {m[3], m[4], m[5]},
                            {m[6], m[7], m[8]},
                            {m[9], m[10], m[11]}}};
                    }
                }
            }

            IVec3s triVerts;
            triVerts.reserve(numTri);
            for (size_t i = 0; i < numTri; ++i) 
            {
                ivec3 tri;
                for (const size_t j : {0, 1, 2}) 
                {
                    uint32_t vert = (uint32_t)meshGL.triVerts[3 * i + j];
                    if (vert >= numVert) 
                    {
                        MarkFailure(Error::VertexOutOfBounds);
                        return;
                    }
                    tri[j] = prop2vert[vert];
                }
                if (tri[0] != tri[1] && tri[1] != tri[2] && tri[2] != tri[0])
                {
                    triVerts.push_back(tri);
                    if (triRef.size() > 0) 
                    {
                        _meshRelation.triRef.push_back(triRef[i]);
                    }
                    if (numProp > 0) 
                    {
                        _meshRelation.triProperties.push_back(
                            ivec3(static_cast<uint32_t>(meshGL.triVerts[3 * i]),
                                static_cast<uint32_t>(meshGL.triVerts[3 * i + 1]),
                                static_cast<uint32_t>(meshGL.triVerts[3 * i + 2])));
                    }
                }
            }

            CreateHalfedges(triVerts);
            if (!IsManifold()) 
            {
                MarkFailure(Error::NotManifold);
                return;
            }

            CalculateBBox();
            SetEpsilon(-1, std::is_same<Precision, float>::value);

            SplitPinchedVerts();

            CalculateNormals();

            if (meshGL.runOriginalID.empty()) 
            {
                InitializeOriginal();
            }

            CreateFaces();

            SimplifyTopology();
            RemoveUnreferencedVerts();
            Finish();

            if (!IsFinite()) 
            {
                MarkFailure(Error::NonFiniteVertex);
                return;
            }

            // A Manifold created from an input mesh is never an original - the input is
            // the original.
            _meshRelation.originalID = -1;
        }

        inline void ForVert(int halfedge, std::function<void(int halfedge)> func) {
            int current = halfedge;
            do {
                current = NextHalfedge(_halfedge[current]._pairedHalfedge);
                func(current);
            } while (current != halfedge);
        }

        template <typename T>
        void ForVert(int halfedge
            , std::function<T(int halfedge)> transform
            , std::function<void(int halfedge, const T& here, T& next)> binaryOp) 
        {
            T here = transform(halfedge);
            int current = halfedge;
            do 
            {
                auto    nextHalfedge    =   NextHalfedge(_halfedge[current]._pairedHalfedge);
                T       next            =   transform(nextHalfedge);
                binaryOp(current, here, next);
                here = next;
                current = nextHalfedge;
            } while (current != halfedge);
        }

        void    CreateFaces();
        void    RemoveUnreferencedVerts();
        void    InitializeOriginal(bool keepFaceID = false);
        void    CreateHalfedges(const IVec3s& triVerts);
        void    CalculateNormals();
        void    IncrementMeshIDs();

        void    Update();
        void    MarkFailure(Error status);
        void    Warp(std::function<void(vec3&)> warpFunc);
        void    WarpBatch(std::function<void(ViewVec3s)> warpFunc);
        Impl    Transform(const mat3x4& transform) const;
        SparseIndices EdgeCollisions(const Impl& B, bool inverted = false) const;
        SparseIndices VertexCollisionsZ(TArrayView<const vec3> vertsIn,
            bool inverted = false) const;

        bool    IsEmpty() const { return NumTri() == 0; }
        size_t  NumVert() const { return _vertPos.size(); }
        size_t  NumEdge() const { return _halfedge.size() / 2; }
        size_t  NumTri()  const { return _halfedge.size() / 3; }
        size_t  NumProp() const { return _meshRelation.numProp; }
        size_t  NumPropVert() const 
        {
            return NumProp() == 0 ? NumVert(): _meshRelation.properties.size() / NumProp();
        }
        double  GetProperty(Property prop) const;
        void    CalculateCurvature(int gaussianIdx, int meanIdx);
        void    CalculateBBox();
        bool    IsFinite() const;
        bool    IsIndexInBounds(TArrayView<const ivec3> triVerts) const;
        void    SetEpsilon(double minEpsilon = -1, bool useSingle = false);
        bool    IsManifold() const;
        bool    Is2Manifold() const;
        bool    IsSelfIntersecting() const;
        bool    MatchesTriNormals() const;
        int     NumDegenerateTris() const;
        double  MinGap(const Impl& other, double searchLength) const;

        // sort.cpp
        void    Finish();
        void    SortVerts();
        void    ReindexVerts(const Ints& vertNew2Old, size_t numOldVert);
        void    CompactProps();
        void    GetFaceBoxMorton(Boxs& faceBox, TArray<uint32_t>& faceMorton) const;
        void    SortFaces(Boxs& faceBox, TArray<uint32_t>& faceMorton);
        void    GatherFaces(const Ints& faceNew2Old);
        void    GatherFaces(const Impl& old, const Ints& faceNew2Old);

        // face_op.cpp
        void    Face2Tri(const Ints& faceEdge, const TriRefs& halfedgeRef);
        PolygonsIdx Face2Polygons(TArrayView<Halfedge>::IterC start,
            TArrayView<Halfedge>::IterC end,
            mat2x3 projection) const;
        Polygons Slice(double height) const;
        Polygons Project() const;

        // edge_op.cpp
        void    CleanupTopology();
        void    SimplifyTopology();
        void    DedupeEdge(int edge);
        void    CollapseEdge(int edge, std::vector<int>& edges);
        void    RecursiveEdgeSwap(int edge, int& tag, std::vector<int>& visited,
            std::vector<int>& edgeSwapStack,
            std::vector<int>& edges);
        void    RemoveIfFolded(int edge);
        void    PairUp(int edge0, int edge1);
        void    UpdateVert(int vert, int startEdge, int endEdge);
        void    FormLoop(int current, int end);
        void    CollapseTri(const ivec3& triEdge);
        void    SplitPinchedVerts();

        // subdivision.cpp
        int     GetNeighbor(int tri) const;
        ivec4   GetHalfedges(int tri) const;
        BaryIndices GetIndices(int halfedge) const;
        void    FillRetainedVerts(TArray<Barycentric>& vertBary) const;
        TArray<Barycentric> Subdivide(std::function<int(vec3, vec4, vec4)>,bool = false);

        // smoothing.cpp
        bool    IsInsideQuad(int halfedge) const;
        bool    IsMarkedInsideQuad(int halfedge) const;
        vec3    GetNormal(int halfedge, int normalIdx) const;
        vec4    TangentFromNormal(const vec3& normal, int halfedge) const;
        std::vector<Smoothness> UpdateSharpenedEdges(const std::vector<Smoothness>&) const;
        Bools   FlatFaces() const;
        Ints    VertFlatFace(const Bools&) const;
        Ints    VertHalfedge() const;
        std::vector<Smoothness> SharpenEdges(double minSharpAngle,
            double minSmoothness) const;
        void    SharpenTangent(int halfedge, double smoothness);
        void    SetNormals(int normalIdx, double minSharpAngle);
        void    LinearizeFlatTangents();
        void    DistributeTangents(const Bools& fixedHalfedges);
        void    CreateTangents(int normalIdx);
        void    CreateTangents(std::vector<Smoothness>);
        void    Refine(std::function<int(vec3, vec4, vec4)>, bool = false);

        // quickhull.cpp
        void    Hull(ViewVec3s vertPos);
    };


    using   ImplPtr     =   std::shared_ptr<Manifold::Impl>;
    using   CImplPtr    =   std::shared_ptr<const Manifold::Impl>;

}
