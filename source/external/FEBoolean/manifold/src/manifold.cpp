#include    <algorithm>
#include    <map>
#include    <numeric>

#include    "./boolean3.h"
#include    "./CsgNode.h"
#include    "./impl.h"
#include    "./parallel.h"

namespace   manifold
{
    ExecutionParams manifoldParams;

    using   FuncProp    =   std::function<void(double*, vec3, const double*)>;
    struct  UpdateProperties 
    {
        double*           _properties;
        const int         _numProp;
        const double*     _oldProperties;
        const int         _numOldProp;
        const vec3*       _vertPos;
        const ivec3*      _triProperties;
        const Halfedge*   _halfedges;
        FuncProp          _propFunc;

        void operator()(int tri) 
        {
            for (int i : {0, 1, 2}) 
            {
                const int vert        =   _halfedges[3 * tri + i]._startVert;
                const int propVert    =   _triProperties[tri][i];

                _propFunc(_properties + _numProp * propVert
                    , _vertPos[vert]
                    , _oldProperties + _numOldProp * propVert);
            }
        }
    };

    Manifold Halfspace(Box bBox, vec3 normal, double originOffset) 
    {
        normal = glm::normalize(normal);
        Manifold cutter = Manifold::Cube(vec3(2.0), true).Translate({1.0, 0.0, 0.0});
        double size = glm::length(bBox.Center() - normal * originOffset) +
            0.5 * glm::length(bBox.Size());
        cutter = cutter.Scale(vec3(size)).Translate({originOffset, 0.0, 0.0});
        double yDeg = degrees(-std::asin(normal.z));
        double zDeg = degrees(std::atan2(normal.y, normal.x));
        return cutter.Rotate(0.0, yDeg, zDeg);
    }

    template <typename Precision, typename I>
    MeshGLP<Precision, I> GetMeshGLImpl(const manifold::Manifold::Impl& _impl,int normalIdx) 
    {
        ZoneScoped;
        const int numProp = (int)_impl.NumProp();
        const int numVert = (int)_impl.NumPropVert();
        const int numTri  = (int)_impl.NumTri();

        const bool isOriginal = _impl._meshRelation.originalID >= 0;
        const bool updateNormals = !isOriginal && normalIdx >= 0;

        MeshGLP<Precision, I> out;
        out.numProp = 3 + numProp;
        out.tolerance = (Precision)_impl._tolerance;
        if (std::is_same<Precision, float>::value)
            out.tolerance = std::max(out.tolerance,static_cast<Precision>(std::numeric_limits<float>::epsilon() *_impl._bBox.Scale()));
        out.triVerts.resize(3 * numTri);

        const int numHalfedge = (int)_impl._halfedgeTangent.size();
        out.halfedgeTangent.resize(4 * numHalfedge);
        for (int i = 0; i < numHalfedge; ++i) 
        {
            const vec4 t = _impl._halfedgeTangent[i];
            out.halfedgeTangent[4 * i + 0]  =   (float)t.x;
            out.halfedgeTangent[4 * i + 1]  =   (float)t.y;
            out.halfedgeTangent[4 * i + 2]  =   (float)t.z;
            out.halfedgeTangent[4 * i + 3]  =   (float)t.w;
        }
        // Sort the triangles into runs
        out.faceID.resize(numTri);
        std::vector<int> triNew2Old(numTri);
        std::iota(triNew2Old.begin(), triNew2Old.end(), 0);
        TArrayView<const TriRef> triRef = _impl._meshRelation.triRef;
        // Don't sort originals - keep them in order
        if (!isOriginal) 
        {
            std::sort(triNew2Old.begin(), triNew2Old.end(), [triRef](int a, int b) 
            {
                return triRef[a].originalID == triRef[b].originalID
                    ? triRef[a].meshID < triRef[b].meshID
                    : triRef[a].originalID < triRef[b].originalID;
            });
        }

        std::vector<mat3> runNormalTransform;
        auto addRun = [updateNormals, isOriginal](
            MeshGLP<Precision, I>& out,
            std::vector<mat3>& runNormalTransform, int tri,
            const manifold::Manifold::Impl::Relation& rel) 
        {
            out.runIndex.push_back(3 * tri);
            out.runOriginalID.push_back(rel.originalID);
            if (updateNormals) 
            {
                runNormalTransform.push_back(NormalTransform(rel.transform) *(rel.backSide ? -1.0 : 1.0));
            }
            if (!isOriginal) 
            {
                for (const int col : {0, 1, 2, 3}) 
                {
                    for (const int row : {0, 1, 2}) 
                    {
                        out.runTransform.push_back((float)rel.transform[col][row]);
                    }
                }
            }
        };

        auto meshIDtransform = _impl._meshRelation.meshIDtransform;
        int lastID = -1;
        for (int tri = 0; tri < numTri; ++tri) 
        {
            const int   oldTri  =   triNew2Old[tri];
            const auto  _ref     =   triRef[oldTri];
            const int   meshID  =   _ref.meshID;
            out.faceID[tri]     =   _ref.tri;
            for (const int i : {0, 1, 2})
                out.triVerts[3 * tri + i] = _impl._halfedge[3 * oldTri + i]._startVert;

            if (meshID != lastID) 
            {
                manifold::Manifold::Impl::Relation rel;
                auto it = meshIDtransform.find(meshID);
                if (it != meshIDtransform.end()) 
                    rel = it->second;
                addRun(out, runNormalTransform, tri, rel);
                meshIDtransform.erase(meshID);
                lastID = meshID;
            }
        }
        // Add runs for originals that did not contribute any _faces to the output
        for (const auto& pair : meshIDtransform) 
        {
            addRun(out, runNormalTransform, numTri, pair.second);
        }
        out.runIndex.push_back(3 * numTri);

        // Early return for no props
        if (numProp == 0) 
        {
            out.vertProperties.resize(3 * numVert);
            for (int i = 0; i < numVert; ++i) 
            {
                const vec3 v = _impl._vertPos[i];
                out.vertProperties[3 * i]     = (float)v.x;
                out.vertProperties[3 * i + 1] = (float)v.y;
                out.vertProperties[3 * i + 2] = (float)v.z;
            }
            return out;
        }
        // Duplicate verts with different props
        std::vector<int> vert2idx(_impl.NumVert(), -1);
        std::vector<std::vector<ivec2>> vertPropPair(_impl.NumVert());
        out.vertProperties.reserve(numVert * static_cast<size_t>(out.numProp));

        for (size_t run = 0; run < out.runOriginalID.size(); ++run) 
        {
            for (size_t tri = out.runIndex[run] / 3; tri < out.runIndex[run + 1] / 3;++tri) 
            {
                const ivec3 triProp = _impl._meshRelation.triProperties[triNew2Old[tri]];
                for (const int ii : {0, 1, 2}) 
                {
                    const int prop =    triProp[ii];
                    const int vert =    (int)out.triVerts[3 * tri + ii];
                    auto&   bin     =   vertPropPair[vert];
                    bool    bFound  =   false;
                    for (const auto& b : bin) 
                    {
                        if (b.x == prop) 
                        {
                            bFound = true;
                            out.triVerts[3 * tri + ii] = b.y;
                            break;
                        }
                    }
                    if (bFound) 
                        continue;
                    const int idx = (int)(out.vertProperties.size() / out.numProp);
                    out.triVerts[3 * tri + ii] = idx;
                    bin.push_back({prop, idx});

                    for (int p : {0, 1, 2}) 
                    {
                        out.vertProperties.push_back((float)_impl._vertPos[vert][p]);
                    }
                    for (int p = 0; p < numProp; ++p) 
                    {
                        out.vertProperties.push_back((float)_impl._meshRelation.properties[prop * numProp + p]);
                    }

                    if (updateNormals) 
                    {
                        vec3 normal;
                        const int start = (int)(out.vertProperties.size() - out.numProp);
                        for (int i : {0, 1, 2}) 
                        {
                            normal[i] = out.vertProperties[start + 3 + normalIdx + i];
                        }
                        normal = glm::normalize(runNormalTransform[run] * normal);
                        for (int i : {0, 1, 2}) 
                        {
                            out.vertProperties[start + 3 + normalIdx + i] = (Precision)normal[i];
                        }
                    }

                    if (vert2idx[vert] == -1) 
                    {
                        vert2idx[vert] = idx;
                    } 
                    else 
                    {
                        out.mergeFromVert.push_back(idx);
                        out.mergeToVert.push_back(vert2idx[vert]);
                    }
                }
            }
        }
        return out;
    }

    Manifold::Manifold() 
        : pNode_{std::make_shared<CsgLeafNode>()} 
    {}
    Manifold::~Manifold() = default;

    Manifold::Manifold(Manifold&&) noexcept = default;

    Manifold& Manifold::operator=(Manifold&&) noexcept = default;


    Manifold::Manifold(const Manifold& other) : pNode_(other.pNode_) 
    {}

    Manifold::Manifold(std::shared_ptr<CsgNode> pNode) : pNode_(pNode) 
    {}

    Manifold::Manifold(std::shared_ptr<Impl> _pImpl)
        : pNode_(std::make_shared<CsgLeafNode>(_pImpl))
    {}

    Manifold Manifold::Invalid() 
    {
        auto _pImpl = std::make_shared<Impl>();
        _pImpl->_status = Error::InvalidConstruction;
        return Manifold(_pImpl);
    }

    Manifold& Manifold::operator=(const Manifold& other)
    {
        if (this != &other) 
        {
            pNode_ = other.pNode_;
        }
        return *this;
    }

    CsgLeafNode& Manifold::GetCsgLeafNode() const 
    {
        if (pNode_->GetNodeType() != CsgNodeType::Leaf) 
        {
            pNode_ = pNode_->ToLeafNode();
        }
        return *std::static_pointer_cast<CsgLeafNode>(pNode_);
    }

    Manifold::Manifold(const MeshGL& meshGL)
        : pNode_(std::make_shared<CsgLeafNode>(std::make_shared<Impl>(meshGL))) 
    {}

    Manifold::Manifold(const MeshGL64& meshGL64)
        : pNode_(std::make_shared<CsgLeafNode>(std::make_shared<Impl>(meshGL64))) 
    {}

    MeshGL Manifold::GetMeshGL(int normalIdx) const 
    {
        const Impl& _impl = *GetCsgLeafNode().GetImpl();
        return GetMeshGLImpl<float, uint32_t>(_impl, normalIdx);
    }

    MeshGL64 Manifold::GetMeshGL64(int normalIdx) const 
    {
        const Impl& _impl = *GetCsgLeafNode().GetImpl();
        return GetMeshGLImpl<double, uint64_t>(_impl, normalIdx);
    }

    bool Manifold::IsEmpty() const { return GetCsgLeafNode().GetImpl()->IsEmpty(); }

    Manifold::Error Manifold::Status() const 
    {
        return GetCsgLeafNode().GetImpl()->_status;
    }
    size_t Manifold::NumVert() const 
    {
        return GetCsgLeafNode().GetImpl()->NumVert();
    }
    size_t Manifold::NumEdge() const 
    {
        return GetCsgLeafNode().GetImpl()->NumEdge();
    }
    size_t Manifold::NumTri() const { return GetCsgLeafNode().GetImpl()->NumTri(); }

    size_t Manifold::NumProp() const 
    {
        return GetCsgLeafNode().GetImpl()->NumProp();
    }

    size_t Manifold::NumPropVert() const 
    {
        return GetCsgLeafNode().GetImpl()->NumPropVert();
    }


    Box Manifold::BoundingBox() const { return GetCsgLeafNode().GetImpl()->_bBox; }

    /**
    * Returns the epsilon value of this Manifold's _vertices, which tracks the
    * approximate rounding error over all the transforms and operations that have
    * led to this state. This is the value of &epsilon; defining
    * [&epsilon;-valid](https://github.com/elalish/manifold/wiki/Manifold-Library#definition-of-%CE%B5-valid).
    */
    double Manifold::GetEpsilon() const 
    {
        return GetCsgLeafNode().GetImpl()->_epsilon;
    }

    double Manifold::GetTolerance() const 
    {
        return GetCsgLeafNode().GetImpl()->_tolerance;
    }

    Manifold Manifold::SetTolerance(double tolerance) const
    {
        auto _impl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        if (tolerance > _impl->_tolerance)
        {
            _impl->_tolerance = tolerance;
            _impl->CreateFaces();
            _impl->SimplifyTopology();
            _impl->Finish();
        }
        else 
        {
            // for reducing tolerance, we need to make sure it is still at least
            // equal to epsilon.
            _impl->_tolerance = std::max(_impl->_epsilon, tolerance);
        }
        return Manifold(_impl);
    }


    int Manifold::Genus() const
    {
        int chi = int(NumVert() - NumEdge() + NumTri());
        return 1 - chi / 2;
    }


    double Manifold::SurfaceArea() const 
    {
        return GetCsgLeafNode().GetImpl()->GetProperty(Impl::Property::SurfaceArea);
    }


    double Manifold::Volume() const {
        return GetCsgLeafNode().GetImpl()->GetProperty(Impl::Property::Volume);
    }

    /**
    * If this mesh is an original, this returns its meshID that can be referenced
    * by product manifolds' MeshRelation. If this manifold is a product, this
    * returns -1.
    */
    int Manifold::OriginalID() const {
        return GetCsgLeafNode().GetImpl()->_meshRelation.originalID;
    }

    /**
    * This removes all relations (originalID, faceID, transform) to ancestor meshes
    * and this new Manifold is marked an original. It also collapses colinear edges
    * - these don't get collapsed at boundaries where originalID changes, so the
    * reset may allow flat _faces to be further simplified.
    */
    Manifold Manifold::AsOriginal() const 
    {
        auto oldImpl = GetCsgLeafNode().GetImpl();
        if (oldImpl->_status != Error::NoError) 
        {
            auto newImpl = std::make_shared<Impl>();
            newImpl->_status = oldImpl->_status;
            return Manifold(std::make_shared<CsgLeafNode>(newImpl));
        }
        auto newImpl = std::make_shared<Impl>(*oldImpl);
        newImpl->InitializeOriginal();
        newImpl->CreateFaces();
        newImpl->SimplifyTopology();
        newImpl->Finish();
        newImpl->InitializeOriginal(true);
        return Manifold(std::make_shared<CsgLeafNode>(newImpl));
    }

    /**
    * Returns the first of n sequential new unique mesh IDs for marking sets of
    * triangles that can be looked up after further operations. Assign to
    * MeshGL.runOriginalID vector.
    */
    uint32_t Manifold::ReserveIDs(uint32_t n) 
    {
        return Manifold::Impl::ReserveIDs(n);
    }

    /**
    * The triangle normal vectors are saved over the course of operations rather
    * than recalculated to avoid rounding error. This checks that triangles still
    * match their normal vectors within Precision().
    */
    bool Manifold::MatchesTriNormals() const 
    {
        return GetCsgLeafNode().GetImpl()->MatchesTriNormals();
    }

    size_t Manifold::NumDegenerateTris() const {
        return GetCsgLeafNode().GetImpl()->NumDegenerateTris();
    }

    size_t Manifold::NumOverlaps(const Manifold& other) const {
        SparseIndices overlaps = GetCsgLeafNode().GetImpl()->EdgeCollisions(*other.GetCsgLeafNode().GetImpl());
        int num_overlaps = (int)overlaps.size();

        overlaps = other.GetCsgLeafNode().GetImpl()->EdgeCollisions(*GetCsgLeafNode().GetImpl());
        return num_overlaps + overlaps.size();
    }

    /**
    * Move this Manifold in space. This operation can be chained. Transforms are
    * combined and applied lazily.
    *
    * @param v The vector to add to every vertex.
    */
    Manifold Manifold::Translate(vec3 v) const {
        return Manifold(pNode_->Translate(v));
    }

    /**
    * Scale this Manifold in space. This operation can be chained. Transforms are
    * combined and applied lazily.
    *
    * @param v The vector to multiply every vertex by per component.
    */
    Manifold Manifold::Scale(vec3 v) const { return Manifold(pNode_->Scale(v)); }

    /**
    * Applies an Euler angle rotation to the manifold, first about the X axis, then
    * Y, then Z, in degrees. We use degrees so that we can minimize rounding error,
    * and eliminate it completely for any multiples of 90 degrees. Additionally,
    * more efficient code paths are used to update the manifold when the transforms
    * only rotate by multiples of 90 degrees. This operation can be chained.
    * Transforms are combined and applied lazily.
    *
    * @param xDegrees First rotation, degrees about the X-axis.
    * @param yDegrees Second rotation, degrees about the Y-axis.
    * @param zDegrees Third rotation, degrees about the Z-axis.
    */
    Manifold Manifold::Rotate(double xDegrees, double yDegrees,
        double zDegrees) const {
        return Manifold(pNode_->Rotate(xDegrees, yDegrees, zDegrees));
    }

    /**
    * Transform this Manifold in space. The first three columns form a 3x3 matrix
    * transform and the last is a translation vector. This operation can be
    * chained. Transforms are combined and applied lazily.
    *
    * @param m The affine transform matrix to apply to all the _vertices.
    */
    Manifold Manifold::Transform(const mat3x4& m) const {
        return Manifold(pNode_->Transform(m));
    }

    /**
    * Mirror this Manifold over the plane described by the unit form of the given
    * normal vector. If the length of the normal is zero, an empty Manifold is
    * returned. This operation can be chained. Transforms are combined and applied
    * lazily.
    *
    * @param normal The normal vector of the plane to be mirrored over
    */
    Manifold Manifold::Mirror(vec3 normal) const {
        if (glm::length(normal) == 0.) {
            return Manifold();
        }
        auto n = glm::normalize(normal);
        mat3x4 m(mat3(1.0) - 2.0 * glm::outerProduct(n, n));
        m[3] = vec3();
        return Manifold(pNode_->Transform(m));
    }

    /**
    * This function does not change the topology, but allows the _vertices to be
    * moved according to any arbitrary input function. It is easy to create a
    * function that warps a geometrically valid object into one which overlaps, but
    * that is not checked here, so it is up to the user to choose their function
    * with discretion.
    *
    * @param warpFunc A function that modifies a given vertex position.
    */
    Manifold Manifold::Warp(std::function<void(vec3&)> warpFunc) const {
        auto oldImpl = GetCsgLeafNode().GetImpl();
        if (oldImpl->_status != Error::NoError) {
            auto pImpl = std::make_shared<Impl>();
            pImpl->_status = oldImpl->_status;
            return Manifold(std::make_shared<CsgLeafNode>(pImpl));
        }
        auto pImpl = std::make_shared<Impl>(*oldImpl);
        pImpl->Warp(warpFunc);
        return Manifold(std::make_shared<CsgLeafNode>(pImpl));
    }

    /**
    * Same as Manifold::Warp but calls warpFunc with with
    * a TArrayView which is roughly equivalent to std::span
    * pointing to all vec3 elements to be modified in-place
    *
    * @param warpFunc A function that modifies multiple vertex positions.
    */
    Manifold Manifold::WarpBatch
    (
        std::function<void(TArrayView<vec3>)> warpFunc) const 
    {
        auto oldImpl = GetCsgLeafNode().GetImpl();
        if (oldImpl->_status != Error::NoError) 
        {
            auto pImpl = std::make_shared<Impl>();
            pImpl->_status = oldImpl->_status;
            return Manifold(std::make_shared<CsgLeafNode>(pImpl));
        }
        auto pImpl = std::make_shared<Impl>(*oldImpl);
        pImpl->WarpBatch(warpFunc);
        return Manifold(std::make_shared<CsgLeafNode>(pImpl));
    }


    Manifold Manifold::SetProperties(int numProp,std::function<void(double* newProp, vec3 position, const double* oldProp)>propFunc) const 
    {
        auto      pImpl       =   std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        const int oldNumProp  =   (int)NumProp();
        const TArray<double> oldProperties = pImpl->_meshRelation.properties;

        auto& triProperties = pImpl->_meshRelation.triProperties;
        if (numProp == 0) 
        {
            triProperties.resize(0);
            pImpl->_meshRelation.properties.resize(0);
        } 
        else 
        {
            if (triProperties.size() == 0) 
            {
                const int numTri = (int)NumTri();
                triProperties.resize(numTri);
                for (int i = 0; i < numTri; ++i)
                {
                    for (const int j : {0, 1, 2})
                    {
                        triProperties[i][j] = pImpl->_halfedge[3 * i + j]._startVert;
                    }
                }
                pImpl->_meshRelation.properties = TArray<double>(numProp * NumVert(), 0);
            } 
            else 
            {
                pImpl->_meshRelation.properties = TArray<double>(numProp * NumPropVert(), 0);
            }
            for_each_n(
                propFunc == nullptr ? ExecutionPolicy::Par : ExecutionPolicy::Seq,
                countAt(0), NumTri(),
                UpdateProperties(
                    {
                        pImpl->_meshRelation.properties.data()
                        , numProp,oldProperties.data()
                    , oldNumProp
                    , pImpl->_vertPos.data()
                    , triProperties.data()
                    , pImpl->_halfedge.data()
                    , propFunc == nullptr ? [](double* newProp, vec3 position,const double* oldProp)
            { 
                (void*)oldProp;
                (void*)&position;
                *newProp = 0; 
            }: propFunc}));
        }
        pImpl->_meshRelation.numProp = numProp;
        return Manifold(std::make_shared<CsgLeafNode>(pImpl));
    }

    /**
    * Curvature is the inverse of the radius of curvature, and signed such that
    * positive is convex and negative is concave. There are two orthogonal
    * principal curvatures at any point on a manifold, with one maximum and the
    * other minimum. Gaussian curvature is their product, while mean
    * curvature is their sum. This approximates them for every vertex and assigns
    * them as vertex properties on the given channels.
    *
    * @param gaussianIdx The property channel index in which to store the Gaussian
    * curvature. An index < 0 will be ignored (stores nothing). The property set
    * will be automatically expanded to include the channel index specified.
    *
    * @param meanIdx The property channel index in which to store the mean
    * curvature. An index < 0 will be ignored (stores nothing). The property set
    * will be automatically expanded to include the channel index specified.
    */
    Manifold Manifold::CalculateCurvature(int gaussianIdx, int meanIdx) const {
        auto pImpl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        pImpl->CalculateCurvature(gaussianIdx, meanIdx);
        return Manifold(std::make_shared<CsgLeafNode>(pImpl));
    }

    /**
    * Fills in vertex properties for normal vectors, calculated from the mesh
    * geometry. Flat _faces composed of three or more triangles will remain flat.
    *
    * @param normalIdx The property channel in which to store the X
    * values of the normals. The X, Y, and Z channels will be sequential. The
    * property set will be automatically expanded such that NumProp will be at
    * least normalIdx + 3.
    *
    * @param minSharpAngle Any edges with angles greater than this value will
    * remain sharp, getting different normal vector properties on each side of the
    * edge. By default, no edges are sharp and all normals are shared. With a value
    * of zero, the model is faceted and all normals match their triangle normals,
    * but in this case it would be better not to calculate normals at all.
    */
    Manifold Manifold::CalculateNormals(int normalIdx, double minSharpAngle) const
    {
        auto pImpl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        pImpl->SetNormals(normalIdx, minSharpAngle);
        return Manifold(std::make_shared<CsgLeafNode>(pImpl));
    }

    /**
    * Smooths out the Manifold by filling in the halfedgeTangent vectors. The
    * geometry will remain unchanged until Refine or RefineToLength is called to
    * interpolate the surface. This version uses the supplied vertex normal
    * properties to define the tangent vectors. Faces of two coplanar triangles
    * will be marked as quads, while _faces with three or more will be flat.
    *
    * @param normalIdx The first property channel of the normals. NumProp must be
    * at least normalIdx + 3. Any vertex where multiple normals exist and don't
    * agree will result in a sharp edge.
    */
    Manifold Manifold::SmoothByNormals(int normalIdx) const
    {
        auto pImpl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        if (!IsEmpty()) {
            pImpl->CreateTangents(normalIdx);
        }
        return Manifold(std::make_shared<CsgLeafNode>(pImpl));
    }

    /**
    * Smooths out the Manifold by filling in the halfedgeTangent vectors. The
    * geometry will remain unchanged until Refine or RefineToLength is called to
    * interpolate the surface. This version uses the geometry of the triangles and
    * pseudo-normals to define the tangent vectors. Faces of two coplanar triangles
    * will be marked as quads.
    *
    * @param minSharpAngle degrees, default 60. Any edges with angles greater than
    * this value will remain sharp. The rest will be smoothed to G1 continuity,
    * with the caveat that flat _faces of three or more triangles will always remain
    * flat. With a value of zero, the model is faceted, but in this case there is
    * no point in smoothing.
    *
    * @param minSmoothness range: 0 - 1, default 0. The smoothness applied to sharp
    * angles. The default gives a hard edge, while values > 0 will give a small
    * fillet on these sharp edges. A value of 1 is equivalent to a minSharpAngle of
    * 180 - all edges will be smooth.
    */
    Manifold Manifold::SmoothOut(double minSharpAngle, double minSmoothness) const 
    {
        auto pImpl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        if (!IsEmpty()) {
            if (minSmoothness == 0) {
                const int numProp = pImpl->_meshRelation.numProp;
                TArray<double> properties = pImpl->_meshRelation.properties;
                TArray<ivec3> triProperties = pImpl->_meshRelation.triProperties;
                pImpl->SetNormals(0, minSharpAngle);
                pImpl->CreateTangents(0);
                pImpl->_meshRelation.numProp = numProp;
                pImpl->_meshRelation.properties.swap(properties);
                pImpl->_meshRelation.triProperties.swap(triProperties);
            } else {
                pImpl->CreateTangents(pImpl->SharpenEdges(minSharpAngle, minSmoothness));
            }
        }
        return Manifold(std::make_shared<CsgLeafNode>(pImpl));
    }

    /**
    * Increase the density of the mesh by splitting every edge into n pieces. For
    * instance, with n = 2, each triangle will be split into 4 triangles. Quads
    * will ignore their interior triangle bisector. These will all be coplanar (and
    * will not be immediately collapsed) unless the Mesh/Manifold has
    * halfedgeTangents specified (e.g. from the Smooth() constructor), in which
    * case the new _vertices will be moved to the interpolated surface according to
    * their barycentric coordinates.
    *
    * @param n The number of pieces to split every edge into. Must be > 1.
    */
    Manifold Manifold::Refine(int n) const {
        auto pImpl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        if (n > 1) 
        {
            pImpl->Refine([n](vec3 , vec4 , vec4 ) 
            { 
                return n - 1; 
            });
        }
        return Manifold(std::make_shared<CsgLeafNode>(pImpl));
    }

    /**
    * Increase the density of the mesh by splitting each edge into pieces of
    * roughly the input length. Interior verts are added to keep the rest of the
    * triangulation edges also of roughly the same length. If halfedgeTangents are
    * present (e.g. from the Smooth() constructor), the new _vertices will be moved
    * to the interpolated surface according to their barycentric coordinates. Quads
    * will ignore their interior triangle bisector.
    *
    * @param length The length that edges will be broken down to.
    */
    Manifold Manifold::RefineToLength(double length) const 
    {
        length = std::abs(length);
        auto pImpl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        pImpl->Refine([length](vec3 edge, vec4 , vec4 ) 
        {
            return static_cast<int>(glm::length(edge) / length);
        });
        return Manifold(std::make_shared<CsgLeafNode>(pImpl));
    }

    /**
    * Increase the density of the mesh by splitting each edge into pieces such that
    * any point on the resulting triangles is roughly within tolerance of the
    * smoothly curved surface defined by the tangent vectors. This means tightly
    * curving regions will be divided more finely than smoother regions. If
    * halfedgeTangents are not present, the result will simply be a copy of the
    * original. Quads will ignore their interior triangle bisector.
    *
    * @param tolerance The desired maximum distance between the faceted mesh
    * produced and the exact smoothly curving surface. All _vertices are exactly on
    * the surface, within rounding error.
    */
    Manifold Manifold::RefineToTolerance(double tolerance) const 
    {
        tolerance = std::abs(tolerance);
        auto pImpl = std::make_shared<Impl>(*GetCsgLeafNode().GetImpl());
        if (!pImpl->_halfedgeTangent.empty()) {
            pImpl->Refine(
                [tolerance](vec3 edge, vec4 tangentStart, vec4 tangentEnd) {
                const vec3 edgeNorm = glm::normalize(edge);
                // Weight heuristic
                const vec3 tStart = vec3(tangentStart);
                const vec3 tEnd = vec3(tangentEnd);
                // Perpendicular to edge
                const vec3 start = tStart - edgeNorm * glm::dot(edgeNorm, tStart);
                const vec3 end = tEnd - edgeNorm * glm::dot(edgeNorm, tEnd);
                // Circular arc result plus heuristic term for non-circular curves
                const double d = 0.5 * (glm::length(start) + glm::length(end)) +
                    glm::length(start - end);
                return static_cast<int>(std::sqrt(3 * d / (4 * tolerance)));
            },
                true);
        }
        return Manifold(std::make_shared<CsgLeafNode>(pImpl));
    }

    /**
    * The central operation of this library: the Boolean combines two manifolds
    * into another by calculating their intersections and removing the unused
    * portions.
    * [&epsilon;-valid](https://github.com/elalish/manifold/wiki/Manifold-Library#definition-of-%CE%B5-valid)
    * inputs will produce &epsilon;-valid output. &epsilon;-invalid input may fail
    * triangulation.
    *
    * These operations are optimized to produce nearly-instant results if either
    * input is empty or their bounding boxes do not overlap.
    *
    * @param second The other Manifold.
    * @param op The type of operation to perform.
    */
    Manifold Manifold::Boolean(const Manifold& second, OpType op) const 
    {
        return Manifold(pNode_->Boolean(second.pNode_, op));
    }

    /**
    * Perform the given boolean operation on a list of Manifolds. In case of
    * Subtract, all Manifolds in the tail are differenced from the head.
    */
    Manifold Manifold::BatchBoolean(const std::vector<Manifold>& manifolds,OpType op) 
    {
        if (manifolds.size() == 0)
            return Manifold();
        else if (manifolds.size() == 1)
            return manifolds[0];
        std::vector<std::shared_ptr<CsgNode>> children;
        children.reserve(manifolds.size());
        for (const auto& m : manifolds) children.push_back(m.pNode_);
        return Manifold(std::make_shared<CsgOpNode>(children, op));
    }

    /**
    * Shorthand for Boolean Union.
    */
    Manifold Manifold::operator+(const Manifold& Q) const {
        return Boolean(Q, OpType::Add);
    }

    /**
    * Shorthand for Boolean Union assignment.
    */
    Manifold& Manifold::operator+=(const Manifold& Q) {
        *this = *this + Q;
        return *this;
    }

    /**
    * Shorthand for Boolean Difference.
    */
    Manifold Manifold::operator-(const Manifold& Q) const {
        return Boolean(Q, OpType::Subtract);
    }

    /**
    * Shorthand for Boolean Difference assignment.
    */
    Manifold& Manifold::operator-=(const Manifold& Q) {
        *this = *this - Q;
        return *this;
    }

    /**
    * Shorthand for Boolean Intersection.
    */
    Manifold Manifold::operator^(const Manifold& Q) const {
        return Boolean(Q, OpType::Intersect);
    }

    /**
    * Shorthand for Boolean Intersection assignment.
    */
    Manifold& Manifold::operator^=(const Manifold& Q) {
        *this = *this ^ Q;
        return *this;
    }

    /**
    * Split cuts this manifold in two using the cutter manifold. The first result
    * is the intersection, second is the difference. This is more efficient than
    * doing them separately.
    *
    * @param cutter
    */
    std::pair<Manifold, Manifold> Manifold::Split(const Manifold& cutter) const
    {
        auto impl1 = GetCsgLeafNode().GetImpl();
        auto impl2 = cutter.GetCsgLeafNode().GetImpl();

        Boolean3 boolean(*impl1, *impl2, OpType::Subtract);
        auto result1 = std::make_shared<CsgLeafNode>(
            std::make_unique<Impl>(boolean.Result(OpType::Intersect)));
        auto result2 = std::make_shared<CsgLeafNode>(
            std::make_unique<Impl>(boolean.Result(OpType::Subtract)));
        return std::make_pair(Manifold(result1), Manifold(result2));
    }

    /**
    * Convenient version of Split() for a half-space.
    *
    * @param normal This vector is normal to the cutting plane and its length does
    * not matter. The first result is in the direction of this vector, the second
    * result is on the opposite side.
    * @param originOffset The distance of the plane from the origin in the
    * direction of the normal vector.
    */
    std::pair<Manifold, Manifold> Manifold::SplitByPlane(vec3 normal, double originOffset) const 
    {
        return Split(Halfspace(BoundingBox(), normal, originOffset));
    }

    /**
    * Identical to SplitByPlane(), but calculating and returning only the first
    * result.
    *
    * @param normal This vector is normal to the cutting plane and its length does
    * not matter. The result is in the direction of this vector from the plane.
    * @param originOffset The distance of the plane from the origin in the
    * direction of the normal vector.
    */
    Manifold Manifold::TrimByPlane(vec3 normal, double originOffset) const 
    {
        return *this ^ Halfspace(BoundingBox(), normal, originOffset);
    }

    Polygons Manifold::Slice(double height) const 
    {
        return GetCsgLeafNode().GetImpl()->Slice(height);
    }

    Polygons Manifold::Project() const 
    {
        return GetCsgLeafNode().GetImpl()->Project();
    }

    ExecutionParams& ManifoldParams() { return manifoldParams; }


    Manifold Manifold::Hull(const std::vector<vec3>& pts)
    {
        std::shared_ptr<Impl> _impl = std::make_shared<Impl>();
        _impl->Hull(TArray<vec3>(pts));
        return Manifold(std::make_shared<CsgLeafNode>(_impl));
    }


    Manifold Manifold::Hull() const 
    {
        std::shared_ptr<Impl> _impl = std::make_shared<Impl>();
        _impl->Hull(GetCsgLeafNode().GetImpl()->_vertPos);
        return Manifold(std::make_shared<CsgLeafNode>(_impl));
    }


    Manifold Manifold::Hull(const std::vector<Manifold>& manifolds) 
    {
        return Compose(manifolds).Hull();
    }


    double Manifold::MinGap(const Manifold& other, double searchLength) const 
    {
        auto intersect = *this ^ other;
        if (!intersect.IsEmpty()) 
            return 0.0;

        return GetCsgLeafNode().GetImpl()->MinGap(*other.GetCsgLeafNode().GetImpl(),searchLength);
    }
} 