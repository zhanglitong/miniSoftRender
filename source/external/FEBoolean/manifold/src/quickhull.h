// Copyright 2024 The Manifold Authors.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//
// Derived from the public domain work of Antti Kuukka at
// https://github.com/akuukka/quickhull

/*
 * INPUT:  a list of points in 3D space (for example, _vertices of a 3D mesh)
 *
 * OUTPUT: a ConvexHull object which provides vertex and index buffers of the
 *generated convex hull as a triangle mesh.
 *
 *
 *
 * The implementation is thread-safe if each thread is using its own QuickHull
 *object.
 *
 *
 * SUMMARY OF THE ALGORITHM:
 *         - Create initial simplex (tetrahedron) using extreme points. We have
 *four _faces now and they form a convex mesh M.
 *         - For each point, assign them to the first face for which they are on
 *the positive side of (so each point is assigned to at most one face). Points
 *inside the initial tetrahedron are left behind now and no longer affect the
 *calculations.
 *         - Add all _faces that have points assigned to them to Face Stack.
 *         - Iterate until Face Stack is empty:
 *              - Pop topmost face F from the stack
 *              - From the points assigned to F, pick the point P that is
 *farthest away from the plane defined by F.
 *              - Find all _faces of M that have P on their positive side. Let us
 *call these the "visible _faces".
 *              - Because of the way M is constructed, these _faces are
 *connected. Solve their horizon edge loop.
 *				- "Extrude to P": Create new _faces by connecting
 *P with the points belonging to the horizon edge. Add the new _faces to M and
 *remove the visible _faces from M.
 *              - Each point that was assigned to visible _faces is now assigned
 *to at most one of the newly created _faces.
 *              - Those new _faces that have points assigned to them are added to
 *the top of Face Stack.
 *          - M is now the convex hull.
 *
 * */
#pragma     once
#include    <array>
#include    <deque>
#include    <vector>

#include    "./shared.h"
#include    "manifold/vec.h"

namespace manifold 
{
    using   ViewVec3s       =   TArrayView<vec3>;
    using   PairInts        =   TArray<std::pair<int, int>>;
    using   Boxs            =   TArray<Box>;
    using   Ints            =   TArray<int>;
    using   ViewPairInts    =   TArrayView<std::pair<int, int>>;
    using   ViewCPairInts   =   TArrayView<const std::pair<int, int>>;
    class   Pool 
    {
        std::vector<std::unique_ptr<TArray<size_t>>> data;
     public:
        void clear() 
        { 
            data.clear(); 
        }

        void reclaim(std::unique_ptr<TArray<size_t>>& ptr) 
        {
            data.push_back(std::move(ptr));
        }

        std::unique_ptr<TArray<size_t>> get() 
        {
            if (data.size() == 0) 
            {
                return std::make_unique<TArray<size_t>>();
            }
            auto it = data.end() - 1;
            std::unique_ptr<TArray<size_t>> r = std::move(*it);
            data.erase(it);
            return r;
        }
    };

    class   Plane 
    {
     public:
        vec3    N;
        double  D;
        // Normal length squared
        double  sqrNLength;
        bool isPointOnPositiveSide(const vec3& Q) const 
        {
            double d = glm::dot(N, Q) + D;
            if (d >= 0) return true;
            return false;
        }
        Plane() = default;

      // Construct a plane using normal N and any point P on the plane
        Plane(const vec3& N, const vec3& P)
          : N(N), D(glm::dot(-N, P))
          , sqrNLength(glm::dot(N, N))
        {}
    };

    struct  Ray 
    {
         const vec3 S;
         const vec3 V;
         const double VInvLengthSquared;

         Ray(const vec3& S, const vec3& V)
             : S(S)
             , V(V)
             , VInvLengthSquared(1 / (glm::dot(V, V)))
        {}
    };

    class   MeshBuilder 
    {
     public:
        struct Face 
        {
            int     he;
            Plane   P{};
            double  mostDistantPointDist = 0.0;
            size_t  mostDistantPoint = 0;
            size_t  visibilityCheckedOnIteration = 0;
            std::uint8_t isVisibleFaceOnCurrentIteration : 1;
            std::uint8_t inFaceStack : 1;
            // Bit for each half edge assigned to this face, each being 0 or 1 depending
            // on whether the edge belongs to horizon edge
            std::uint8_t horizonEdgesOnCurrentIteration : 3;
            std::unique_ptr<TArray<size_t>> pointsOnPositiveSide;

            Face(size_t h)
                : he(int(h))
                ,isVisibleFaceOnCurrentIteration(0)
                ,inFaceStack(0)
                ,horizonEdgesOnCurrentIteration(0) 
            {}

            Face()
                : he(-1)
                ,isVisibleFaceOnCurrentIteration(0)
                ,inFaceStack(0)
                ,horizonEdgesOnCurrentIteration(0) 
            {}

            void disable() { he = -1; }

            bool isDisabled() const { return he == -1; }
        };

        // Mesh data
        std::vector<Face>   _faces;
        TArray<Halfedge>    _halfedges;
        TArray<int>         _halfedgeToFace;
        TArray<int>         _halfedgeNext;

        // When the mesh is modified and _faces and half edges are removed from it, we
        // do not actually remove them from the container vectors. Insted, they are
        // marked as disabled which means that the indices can be reused when we need
        // to add new _faces and half edges to the mesh. We store the free indices in
        // the following vectors.
        TArray<size_t>      _disabledFaces;
        TArray<size_t>      _disabledHalfedges;

        size_t addFace();

        size_t addHalfedge();

        // Mark a face as disabled and return a pointer to the points that were on the
        // positive of it.
        std::unique_ptr<TArray<size_t>> disableFace(size_t faceIndex)
        {
            auto& f = _faces[faceIndex];
            f.disable();
            _disabledFaces.push_back(faceIndex);
            return std::move(f.pointsOnPositiveSide);
        }

        void disableHalfedge(size_t heIndex) 
        {
            auto& he = _halfedges[heIndex];
            he._pairedHalfedge = -1;
            _disabledHalfedges.push_back(heIndex);
        }

        MeshBuilder() = default;

        // Create a mesh with initial tetrahedron ABCD. Dot product of AB with the
        // normal of triangle ABC should be negative.
        void setup(int a, int b, int c, int d);

        std::array<int, 3> getVertexIndicesOfFace(const Face& f) const;

        std::array<int, 2> getVertexIndicesOfHalfEdge(const Halfedge& he) const 
        {
          return {_halfedges[he._pairedHalfedge]._endVert, he._endVert};
        }

        std::array<int, 3> getHalfEdgeIndicesOfFace(const Face& f) const 
        {
          return {f.he, _halfedgeNext[f.he], _halfedgeNext[_halfedgeNext[f.he]]};
        }
    };

    class   HalfEdgeMesh 
    {
    public:
        TArray<vec3>        _vertices;
        std::vector<size_t> _halfEdgeIndexFaces;
        TArray<Halfedge>    _halfedges;
        TArray<int>         _halfedgeToFace;
        TArray<int>         _halfedgeNext;

        HalfEdgeMesh(const MeshBuilder& builderObject,const ViewVec3s& vertexData);
    };

    double  defaultEps();

    class   QuickHull 
    {
        struct FaceData 
        {
          int faceIndex;
          // If the face turns out not to be visible, this half edge will be marked as
          // horizon edge
          int enteredFromHalfedge;
        };

        double  m_epsilon, epsilonSquared, scale;
        bool    planar;
        TArray<vec3> planarPointCloudTemp;
        TArrayView<vec3> originalVertexData;
        MeshBuilder mesh;
        std::array<size_t, 6> extremeValues;
        size_t failedHorizonEdges = 0;

        // Temporary variables used during iteration process
        TArray<size_t> newFaceIndices;
        TArray<size_t> newHalfedgeIndices;
        TArray<size_t> visibleFaces;
        TArray<size_t> horizonEdgesData;
        TArray<FaceData> possiblyVisibleFaces;
        std::vector<std::unique_ptr<TArray<size_t>>> disabledFacePointVectors;
        std::deque<int> faceList;

        // Create a half edge mesh representing the base tetrahedron from which the
        // QuickHull iteration proceeds. extremeValues must be properly set up when
        // this is called.
        void setupInitialTetrahedron();

        // Given a list of half edges, try to rearrange them so that they form a loop.
        // Return true on success.
        bool reorderHorizonEdges(TArrayView<size_t>& horizonEdges);

        // Find indices of extreme values (max x, min x, max y, min y, max z, min z)
        // for the given point cloud
        std::array<size_t, 6> getExtremeValues();

        // Compute scale of the vertex data.
        double getScale(const std::array<size_t, 6>& extremeValuesInput);

        // Each face contains a unique pointer to a vector of indices. However, many -
        // often most - _faces do not have any points on the positive side of them
        // especially at the the end of the iteration. When a face is removed from the
        // mesh, its associated point vector, if such exists, is moved to the index
        // vector pool, and when we need to add new _faces with points on the positive
        // side to the mesh, we reuse these vectors. This reduces the amount of
        // std::vectors we have to deal with, and impact on performance is remarkable.
        Pool indexVectorPool;
        inline std::unique_ptr<TArray<size_t>> getIndexVectorFromPool();
        inline void reclaimToIndexVectorPool(std::unique_ptr<TArray<size_t>>& ptr);

        // Associates a point with a face if the point resides on the positive side of
        // the plane. Returns true if the points was on the positive side.
        inline bool addPointToFace(typename MeshBuilder::Face& f, size_t pointIndex);

        // This will create HalfedgeMesh from which we create the ConvexHull object
        // that buildMesh function returns
        void createConvexHalfedgeMesh();

     public:
      // This function assumes that the pointCloudVec data resides in memory in the
      // following format: x_0,y_0,z_0,x_1,y_1,z_1,...
        QuickHull(TArrayView<vec3> pointCloudVec)
          : originalVertexData(TArrayView(pointCloudVec)) 
          {}

          // Computes convex hull for a given point cloud. Params: eps: minimum distance
          // to a plane to consider a point being on positive side of it (for a point
          // cloud with scale 1) Returns: Convex hull of the point cloud as halfEdge
          // vector and vertex vector
          std::pair<TArray<Halfedge>, TArray<vec3>> buildMesh(double eps = defaultEps());
    };

}
