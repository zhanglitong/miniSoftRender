// Copyright 2024 The FEManifold Authors.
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
 * 输入：三维空间中的一组点（例如三维网格的 _vertices）
 *
 * 输出：一个 ConvexHull 对象，它以三角形网格的形式提供所生成凸包的
 *顶点缓冲与索引缓冲。
 *
 *
 *
 * 若每个线程都使用各自的 FEQuickHull 对象，则该实现
 *是线程安全的。
 *
 *
 * 算法概要：
 *         - 用极值点创建初始单纯形（四面体）。此时共有四个
 *面，它们构成凸网格 M。
 *         - 对每个点，把它分配到它位于其正侧的第一个面上
 *（因此每个点至多分配到一个面）。初始四面体内部的点在此之后
 *被丢弃，不再影响后续
 *计算。
 *         - 把所有分配有顶点的面都加入面栈（Face Stack）。
 *         - 迭代直到面栈为空：
 *              - 从栈中弹出最顶部的面 F
 *              - 从分配到 F 的点中，选出距 F 所在平面
 *最远的点 P。
 *              - 找出 M 中所有使 P 位于其正侧的面，我们
 *称这些面为“可见面”。
 *              - 由于 M 的构造方式，这些面是
 *相连的。求解它们的地平线边环。
 *				- "向 P 挤出"：通过连接
 *P 与属于地平线边的点来创建新的面。把这些新面加入 M，并
 *从 M 中移除可见面。
 *              - 原来分配到可见面上的每个点，现在会被分配到
 *新建的面中的至多一个。
 *              - 那些分配有顶点的新建面会被加入
 *面栈的顶部。
 *          - 此时 M 就是凸包。
 *
 * */
#pragma once
#include    <array>
#include    <deque>
#include    <vector>

#include    "./FEShared.h"
#include    "FETArray.h"

namespace   FE
{
    using ViewVec3s     = FETArrayView<vec3>;
    using PairInts      = FETArray<std::pair<int, int>>;
    using Boxs          = FETArray<Box>;
    using Ints          = FETArray<int>;
    using ViewPairInts  = FETArrayView<std::pair<int, int>>;
    using ViewCPairInts = FETArrayView<const std::pair<int, int>>;
    /// <summary>
    /// 临时索引数组对象池:复用 FETArray&lt;size_t&gt; 对象,减少频繁分配与释放
    /// </summary>
    class Pool
    {
        std::vector<std::unique_ptr<FETArray<size_t>>> data;

    public:
        /// <summary>
        /// 清空对象池,释放所有缓存的数组对象
        /// </summary>
        void clear()
        {
            data.clear();
        }

        /// <summary>
        /// 归还一个数组对象到池中并移交所有权
        /// </summary>
        /// <param name="ptr">要归还的数组对象</param>
        void reclaim(std::unique_ptr<FETArray<size_t>>& ptr)
        {
            data.push_back(std::move(ptr));
        }

        /// <summary>
        /// 从池中取出一个数组对象,池为空时新建一个
        /// </summary>
        /// <returns>数组对象的所有权</returns>
        std::unique_ptr<FETArray<size_t>> get()
        {
            if (data.size() == 0)
            {
                return std::make_unique<FETArray<size_t>>();
            }
            auto                            it = data.end() - 1;
            std::unique_ptr<FETArray<size_t>> r  = std::move(*it);
            data.erase(it);
            return r;
        }
    };

    /// <summary>
    /// 有向平面:由法向量 N 与平面常数 D 表示,平面上的点 P 满足 dot(N, P) + D = 0
    /// </summary>
    class Plane
    {
    public:
        vec3   N;
        double D;
        // 法向量长度的平方
        double sqrNLength;
        /// <summary>
        /// 判断点 Q 是否位于平面的正侧(包含平面上)
        /// </summary>
        /// <param name="Q">待判断的点</param>
        /// <returns>位于正侧返回 true</returns>
        bool isPointOnPositiveSide(const vec3& Q) const
        {
            double d = glm::dot(N, Q) + D;
            if (d >= 0)
                return true;
            return false;
        }
        /// <summary>
        /// 默认构造平面,法向量与平面常数均未初始化
        /// </summary>
        Plane() = default;

        /// <summary>
        /// 用法向量 N 与平面上的一点 P 构造平面
        /// </summary>
        /// <param name="N">平面法向量</param>
        /// <param name="P">平面上的点</param>
        Plane(const vec3& N, const vec3& P)
            : N(N), D(glm::dot(-N, P)), sqrNLength(glm::dot(N, N))
        {
        }
    };

    /// <summary>
    /// 射线:由起点 S 与方向 V 表示,并预先保存方向长度平方的倒数
    /// </summary>
    struct Ray
    {
        const vec3   S;
        const vec3   V;
        const double VInvLengthSquared;

        /// <summary>
        /// 以起点 S 与方向 V 构造射线
        /// </summary>
        /// <param name="S">射线起点</param>
        /// <param name="V">射线方向向量</param>
        Ray(const vec3& S, const vec3& V)
            : S(S), V(V), VInvLengthSquared(1 / (glm::dot(V, V)))
        {
        }
    };

    /// <summary>
    /// 半边网格构建器:维护面与半边数组,删除时只做禁用标记以便复用索引
    /// </summary>
    class MeshBuilder
    {
    public:
        /// <summary>
        /// 网格中的面:记录起始半边、所在平面、待处理的最远点以及分配到该面的正侧点集合
        /// </summary>
        struct Face
        {
            int          he;
            Plane        P{};
            double       mostDistantPointDist         = 0.0;
            size_t       mostDistantPoint             = 0;
            size_t       visibilityCheckedOnIteration = 0;
            std::uint8_t isVisibleFaceOnCurrentIteration : 1;
            std::uint8_t inFaceStack : 1;
            // 该面的每条半边对应一个位，取值 0 或 1，表示
            // 该边是否属于地平线边
            std::uint8_t                    horizonEdgesOnCurrentIteration : 3;
            std::unique_ptr<FETArray<size_t>> pointsOnPositiveSide;

            /// <summary>
            /// 以起始半边下标构造面
            /// </summary>
            /// <param name="h">起始半边下标</param>
            Face(size_t h)
                : he(int(h)), isVisibleFaceOnCurrentIteration(0), inFaceStack(0), horizonEdgesOnCurrentIteration(0)
            {
            }

            /// <summary>
            /// 默认构造面,并标记为已禁用
            /// </summary>
            Face()
                : he(-1), isVisibleFaceOnCurrentIteration(0), inFaceStack(0), horizonEdgesOnCurrentIteration(0)
            {
            }

            /// <summary>
            /// 把该面标记为禁用(起始半边置为 -1)
            /// </summary>
            void disable()
            {
                he = -1;
            }

            /// <summary>
            /// 判断该面是否已被禁用
            /// </summary>
            /// <returns>已禁用返回 true</returns>
            bool isDisabled() const
            {
                return he == -1;
            }
        };

        // 网格数据
        std::vector<Face> _faces;
        FETArray<Halfedge>  _halfedges;
        FETArray<int>       _halfedgeToFace;
        FETArray<int>       _halfedgeNext;

        // 当网格被修改并从中移除面与半边时，我们并不真正把它们从
        // 容器向量中删除，而是标记为已禁用，这样在需要向网格
        // 添加新的面与半边时这些索引便可以被复用。空闲索引
        // 存放于
        // 下列向量中。
        FETArray<size_t> _disabledFaces;
        FETArray<size_t> _disabledHalfedges;

        /// <summary>
        /// 申请一个新的面索引,优先复用已禁用的索引
        /// </summary>
        /// <returns>面索引</returns>
        size_t addFace();

        /// <summary>
        /// 申请一个新的半边索引,优先复用已禁用的索引
        /// </summary>
        /// <returns>半边索引</returns>
        size_t addHalfedge();

        /// <summary>
        /// 把面标记为禁用,并返回其正侧点集的所有权
        /// </summary>
        /// <param name="faceIndex">要禁用的面索引</param>
        /// <returns>该面正侧点集,调用者取得所有权</returns>
        std::unique_ptr<FETArray<size_t>> disableFace(size_t faceIndex)
        {
            auto& f = _faces[faceIndex];
            f.disable();
            _disabledFaces.push_back(faceIndex);
            return std::move(f.pointsOnPositiveSide);
        }

        /// <summary>
        /// 把半边标记为禁用,并记录到空闲索引列表
        /// </summary>
        /// <param name="heIndex">要禁用的半边索引</param>
        void disableHalfedge(size_t heIndex)
        {
            auto& he           = _halfedges[heIndex];
            he._pairedHalfedge = -1;
            _disabledHalfedges.push_back(heIndex);
        }

        /// <summary>
        /// 默认构造空的网格构建器
        /// </summary>
        MeshBuilder() = default;

        /// <summary>
        /// 用初始四面体 ABCD 建立网格;要求三角形 ABC 的法向量与边 AB 的点积为负
        /// </summary>
        /// <param name="a">四面体顶点 A 的索引</param>
        /// <param name="b">四面体顶点 B 的索引</param>
        /// <param name="c">四面体顶点 C 的索引</param>
        /// <param name="d">四面体顶点 D 的索引</param>
        void setup(int a, int b, int c, int d);

        /// <summary>
        /// 返回面 f 的三个顶点下标
        /// </summary>
        /// <param name="f">面</param>
        /// <returns>按环绕顺序排列的三个顶点下标</returns>
        std::array<int, 3> getVertexIndicesOfFace(const Face& f) const;

        /// <summary>
        /// 返回半边 he 的两个端点下标
        /// </summary>
        /// <param name="he">半边</param>
        /// <returns>依次为起点与终点下标</returns>
        std::array<int, 2> getVertexIndicesOfHalfEdge(const Halfedge& he) const
        {
            return {_halfedges[he._pairedHalfedge]._endVert, he._endVert};
        }

        /// <summary>
        /// 返回面 f 的三条半边下标
        /// </summary>
        /// <param name="f">面</param>
        /// <returns>三条半边下标</returns>
        std::array<int, 3> getHalfEdgeIndicesOfFace(const Face& f) const
        {
            return {f.he, _halfedgeNext[f.he], _halfedgeNext[_halfedgeNext[f.he]]};
        }
    };

    /// <summary>
    /// 结果半边网格:保存顶点数组、半边数组以及半边与面的映射关系
    /// </summary>
    class HalfEdgeMesh
    {
    public:
        FETArray<vec3>        _vertices;
        std::vector<size_t> _halfEdgeIndexFaces;
        FETArray<Halfedge>    _halfedges;
        FETArray<int>         _halfedgeToFace;
        FETArray<int>         _halfedgeNext;

        /// <summary>
        /// 根据网格构建器与顶点数据构造半边网格
        /// </summary>
        /// <param name="builderObject">已构建完成的半边网格构建器</param>
        /// <param name="vertexData">顶点数据视图</param>
        HalfEdgeMesh(const MeshBuilder& builderObject, const ViewVec3s& vertexData);
    };

    /// <summary>
    /// 返回凸包计算使用的默认容差(针对尺度为 1 的点云)
    /// </summary>
    /// <returns>默认容差值</returns>
    double defaultEps();

    /// <summary>
    /// FEQuickHull 凸包算法:对点云迭代地扩张凸包,并输出半边网格形式的凸包
    /// </summary>
    class FEQuickHull
    {
        /// <summary>
        /// 可见性遍历的中间记录:面索引及进入该面所经过的半边
        /// </summary>
        struct FaceData
        {
            int faceIndex;
            // 如果该面最终不可见，则这条半边会被标记为
            // 地平线边
            int enteredFromHalfedge;
        };

        double                m_epsilon, epsilonSquared, scale;
        bool                  planar;
        FETArray<vec3>          planarPointCloudTemp;
        FETArrayView<vec3>      originalVertexData;
        MeshBuilder           mesh;
        std::array<size_t, 6> extremeValues;
        size_t                failedHorizonEdges = 0;

        // 迭代过程中使用的临时变量
        FETArray<size_t>                               newFaceIndices;
        FETArray<size_t>                               newHalfedgeIndices;
        FETArray<size_t>                               visibleFaces;
        FETArray<size_t>                               horizonEdgesData;
        FETArray<FaceData>                             possiblyVisibleFaces;
        std::vector<std::unique_ptr<FETArray<size_t>>> disabledFacePointVectors;
        std::deque<int>                              faceList;

        /// <summary>
        /// 构建作为 FEQuickHull 迭代起点的初始四面体半边网格;调用前必须已正确设置 extremeValues
        /// </summary>
        void setupInitialTetrahedron();

        /// <summary>
        /// 尝试重排给定的半边列表,使其首尾相接构成一个环
        /// </summary>
        /// <param name="horizonEdges">待重排的地平线半边列表</param>
        /// <returns>成功构成环返回 true</returns>
        bool reorderHorizonEdges(FETArrayView<size_t>& horizonEdges);

        /// <summary>
        /// 求点云在 x、y、z 三个方向上的极值点下标(最大与最小共 6 个)
        /// </summary>
        /// <returns>6 个极值点的下标</returns>
        std::array<size_t, 6> getExtremeValues();

        /// <summary>
        /// 计算顶点数据的尺度
        /// </summary>
        /// <param name="extremeValuesInput">6 个极值点的下标</param>
        /// <returns>尺度值</returns>
        double getScale(const std::array<size_t, 6>& extremeValuesInput);

        // 每个面都持有一个指向索引向量的独占指针。不过很多面——
        // 实际上常常是大多数面——其正侧没有任何点，尤其是在迭代
        // 后期。当一个面从网格中被移除时，与它关联的点向量（如果
        // 存在）会被移入索引向量池；而当我们需要向网格添加
        // 正侧带点的新面时，就复用这些向量。这样可减少需要
        // 处理的 std::vector 数量，对性能的提升非常
        // 显著。
        Pool indexVectorPool;
        /// <summary>
        /// 从索引向量池中取出一个数组对象
        /// </summary>
        /// <returns>数组对象的所有权</returns>
        inline std::unique_ptr<FETArray<size_t>> getIndexVectorFromPool();
        /// <summary>
        /// 把一个数组对象归还到索引向量池
        /// </summary>
        /// <param name="ptr">要归还的数组对象</param>
        inline void reclaimToIndexVectorPool(std::unique_ptr<FETArray<size_t>>& ptr);

        /// <summary>
        /// 若点位于面所在平面的正侧,则把该点索引加入此面的正侧点集
        /// </summary>
        /// <param name="f">目标面</param>
        /// <param name="pointIndex">点索引</param>
        /// <returns>点在正侧返回 true</returns>
        inline bool addPointToFace(typename MeshBuilder::Face& f, size_t pointIndex);

        /// <summary>
        /// 由当前内部网格生成最终的半边网格,buildMesh 返回的凸包即基于此结果
        /// </summary>
        void createConvexHalfedgeMesh();

    public:
        /// <summary>
        /// 以点云视图构造 FEQuickHull,点云按 x_0,y_0,z_0,x_1,y_1,z_1,... 紧密排列
        /// </summary>
        /// <param name="pointCloudVec">点云数据视图</param>
        FEQuickHull(FETArrayView<vec3> pointCloudVec)
            : originalVertexData(FETArrayView(pointCloudVec))
        {
        }

        /// <summary>
        /// 对给定点云计算凸包
        /// </summary>
        /// <param name="eps">容差,即点被视为位于平面正侧所需的最小距离(针对尺度为 1 的点云)</param>
        /// <returns>凸包的半边数组与顶点数组</returns>
        std::pair<FETArray<Halfedge>, FETArray<vec3>> buildMesh(double eps = defaultEps());
    };

}
