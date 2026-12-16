#pragma     once
#include    <map>
#include    "./FECollider.h"
#include    "./FEShared.h"
#include    "./FESparseIndices.h"
#include    "../include/FETArray.h"
#include    "../include/FEManifold.h"
#include    "../include/FEPolyVert.h"

namespace   FE
{

    using TriRefs   = FETArray<TriRef>;
    using IVec3s    = FETArray<ivec3>;
    using Vec3s     = FETArray<vec3>;
    using Vec4s     = FETArray<vec4>;
    using Doubes    = FETArray<double>;
    using Bools     = FETArray<bool>;
    using Ints      = FETArray<int>;
    using Uint8s    = FETArray<uint8_t>;
    using ViewVec3s = FETArrayView<vec3>;

    /// <summary>
    /// FEManifold 的内部实现，保存半边拓扑、顶点位置与属性，并提供构造、布尔运算与拓扑清理等操作。
    /// </summary>
    struct FEManifold::Impl
    {
        /// <summary>
        /// 记录网格实例与原始网格之间的对应关系，包含原始 ID、变换矩阵与是否位于背面。
        /// </summary>
        struct Relation
        {
            /// <summary>
            /// 原始网格的 ID，非原始网格为 -1
            /// </summary>
            int originalID = -1;
            /// <summary>
            /// 从原始网格到本实例的变换矩阵
            /// </summary>
            mat3x4 transform = mat3x4(1.0);
            /// <summary>
            /// 该实例是否位于原始网格的背面
            /// </summary>
            bool backSide = false;
        };

        /// <summary>
        /// 网格 ID 到对应关系 Relation 的映射。
        /// </summary>
        using RelationMap = std::map<int, Relation>;
        /// <summary>
        /// 网格属性数据：每条三角形引用的来源信息及各顶点属性的重映射关系。
        /// </summary>
        struct MeshRelationD
        {
            /// <summary>
            /// 若本流形为原始网格，则为其 originalID；否则为 -1。
            /// </summary>
            int originalID = -1;
            /// <summary>
            /// 每个顶点的属性向量维度
            /// </summary>
            int numProp = 0;
            /// <summary>
            /// 属性数据数组
            /// </summary>
            Doubes properties;
            /// <summary>
            /// 网格 ID 到对应关系的映射
            /// </summary>
            RelationMap meshIDtransform;
            /// <summary>
            /// 每个三角形的来源引用
            /// </summary>
            TriRefs triRef;
            /// <summary>
            /// 每个三角形的属性顶点索引
            /// </summary>
            IVec3s triProperties;
        };
        /// <summary>
        /// 细分时用于定位顶点重心坐标的索引区间。
        /// </summary>
        struct BaryIndices
        {
            /// <summary>
            /// 所属三角形索引
            /// </summary>
            int tri;
            /// <summary>
            /// 在重心坐标数组中的起始下标
            /// </summary>
            int start4;
            /// <summary>
            /// 在重心坐标数组中的结束下标
            /// </summary>
            int end4;
        };
        /// <summary>
        /// 用于构造基本凸体的形状类型。
        /// </summary>
        enum class Shape
        {
            /// <summary>
            /// 四面体
            /// </summary>
            Tetrahedron,
            /// <summary>
            /// 立方体
            /// </summary>
            Cube,
            /// <summary>
            /// 八面体
            /// </summary>
            Octahedron
        };

        /// <summary>
        /// 可通过 GetProperty 查询的几何属性类型。
        /// </summary>
        enum class Property
        {
            /// <summary>
            /// 体积
            /// </summary>
            Volume,
            /// <summary>
            /// 表面积
            /// </summary>
            SurfaceArea
        };

    public:
        /// <summary>
        /// 包围盒
        /// </summary>
        Box _bBox;
        /// <summary>
        /// 容差（epsilon），-1 表示尚未计算
        /// </summary>
        double _epsilon = -1;
        /// <summary>
        /// 网格容差，-1 表示尚未设置
        /// </summary>
        double _tolerance = -1;
        /// <summary>
        /// 当前错误状态
        /// </summary>
        Error _status = Error::NoError;
        /// <summary>
        /// 顶点位置
        /// </summary>
        Vec3s _vertPos;
        /// <summary>
        /// 半边数组，每三个半边构成一个三角形
        /// </summary>
        FETArray<Halfedge> _halfedge;
        /// <summary>
        /// 顶点法线
        /// </summary>
        Vec3s _vertNormal;
        /// <summary>
        /// 面法线
        /// </summary>
        Vec3s _faceNormal;
        /// <summary>
        /// 半边切线，w 分量表示平滑度
        /// </summary>
        Vec4s _halfedgeTangent;
        /// <summary>
        /// 网格属性与原始网格的对应关系
        /// </summary>
        MeshRelationD _meshRelation;
        /// <summary>
        /// 碰撞检测加速结构
        /// </summary>
        FECollider _collider;

        /// <summary>
        /// 用于分配全局唯一网格 ID 的计数器
        /// </summary>
        static std::atomic<uint32_t> _meshIDCounter;
        /// <summary>
        /// 预留一段连续的网格 ID。
        /// </summary>
        /// <param name="count">需要预留的 ID 数量</param>
        /// <returns>预留区间的起始 ID</returns>
        static uint32_t ReserveIDs(uint32_t);

        /// <summary>
        /// 构造一个空流形。
        /// </summary>
        Impl()
        {
        }

        /// <summary>
        /// 由基本形状构造几何体。
        /// </summary>
        /// <remarks>参数依次为基本形状类型与可选的变换矩阵。</remarks>
        Impl(Shape, const mat3x4 = mat3x4(1.0));

        /// <summary>
        /// 由 MeshGL 输入网格构造流形，并完成合法性校验、拓扑构建与清理。
        /// </summary>
        /// <typeparam name="Precision">顶点坐标的精度类型</typeparam>
        /// <typeparam name="I">索引使用的整型类型</typeparam>
        /// <param name="meshGL">输入网格数据</param>
        /// <remarks>输入不合法时会通过 MarkFailure 记录错误状态并提前返回。</remarks>
        template<typename Precision, typename I>
        Impl(const MeshGLP<Precision, I>& meshGL)
        {
            const uint32_t numVert = (uint32_t)meshGL.NumVert();
            const uint32_t numTri  = (uint32_t)meshGL.NumTri();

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
                meshGL.runOriginalID.size() != meshGL.runIndex.size())
            {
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
                const uint32_t from = (uint32_t)meshGL.mergeFromVert[i];
                const uint32_t to   = (uint32_t)meshGL.mergeToVert[i];
                if (from >= numVert || to >= numVert)
                {
                    MarkFailure(Error::MergeIndexOutOfBounds);
                    return;
                }
                prop2vert[from] = to;
            }

            const auto numProp    = meshGL.numProp - 3;
            _meshRelation.numProp = int(numProp);
            _meshRelation.properties.resize(meshGL.NumVert() * numProp);
            _tolerance = meshGL.tolerance;
            // 此处会产生未被引用的重复顶点位置，随后由
            // Impl::RemoveUnreferencedVerts() 移除。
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
                auto       runIndex = meshGL.runIndex;
                const auto runEnd   = meshGL.triVerts.size();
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
                    const int meshID     = startID + int(i);
                    const int originalID = meshGL.runOriginalID[i];
                    for (size_t tri = runIndex[i] / 3; tri < runIndex[i + 1] / 3; ++tri)
                    {
                        TriRef& _ref    = triRef[tri];
                        _ref.meshID     = meshID;
                        _ref.originalID = originalID;
                        _ref.tri        = (int)(meshGL.faceID.empty() ? tri : meshGL.faceID[tri]);
                        _ref.faceID     = (int)tri;
                    }

                    if (meshGL.runTransform.empty())
                    {
                        _meshRelation.meshIDtransform[meshID] = {originalID};
                    }
                    else
                    {
                        const Precision* m                    = meshGL.runTransform.data() + 12 * i;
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

            // 由输入网格创建的流形永远不会是原始网格——
            // 输入网格本身才是原始网格。
            _meshRelation.originalID = -1;
        }

        /// <summary>
        /// 遍历与给定半边共享同一顶点的所有出射半边，并对每个半边调用回调。
        /// </summary>
        /// <param name="halfedge">起始半边</param>
        /// <param name="func">对每个出射半边调用的回调</param>
        inline void ForVert(int halfedge, std::function<void(int halfedge)> func)
        {
            int current = halfedge;
            do
            {
                current = NextHalfedge(_halfedge[current]._pairedHalfedge);
                func(current);
            } while (current != halfedge);
        }

        /// <summary>
        /// 遍历与给定半边共享同一顶点的所有出射半边，对相邻两个值执行二元运算。
        /// </summary>
        /// <typeparam name="T">在每个半边上计算出的值类型</typeparam>
        /// <param name="halfedge">起始半边</param>
        /// <param name="transform">由半边计算值的映射函数</param>
        /// <param name="binaryOp">处理当前值与下一个值的二元操作</param>
        template<typename T>
        void ForVert(int halfedge, std::function<T(int halfedge)> transform, std::function<void(int halfedge, const T& here, T& next)> binaryOp)
        {
            T   here    = transform(halfedge);
            int current = halfedge;
            do
            {
                auto nextHalfedge = NextHalfedge(_halfedge[current]._pairedHalfedge);
                T    next         = transform(nextHalfedge);
                binaryOp(current, here, next);
                here    = next;
                current = nextHalfedge;
            } while (current != halfedge);
        }

        /// <summary>
        /// 依据半边结构构建面列表。
        /// </summary>
        void CreateFaces();
        /// <summary>
        /// 删除未被任何三角形引用的顶点。
        /// </summary>
        void RemoveUnreferencedVerts();
        /// <summary>
        /// 初始化原始网格 ID 信息。
        /// </summary>
        /// <param name="keepFaceID">是否保留已有的面 ID</param>
        void InitializeOriginal(bool keepFaceID = false);
        /// <summary>
        /// 由三角形顶点索引构建完整的半边配对关系。
        /// </summary>
        /// <param name="triVerts">三角形的三个顶点索引</param>
        void CreateHalfedges(const IVec3s& triVerts);
        /// <summary>
        /// 计算顶点法线与面法线。
        /// </summary>
        void CalculateNormals();
        /// <summary>
        /// 递增全局网格 ID 计数器。
        /// </summary>
        void IncrementMeshIDs();

        /// <summary>
        /// 重建派生数据并更新内部状态。
        /// </summary>
        void Update();
        /// <summary>
        /// 记录错误状态。
        /// </summary>
        /// <param name="status">错误码</param>
        void MarkFailure(Error status);
        /// <summary>
        /// 用自定义函数对每个顶点位置施加变形。
        /// </summary>
        /// <param name="warpFunc">接收顶点位置引用的变形函数</param>
        void Warp(std::function<void(vec3&)> warpFunc);
        /// <summary>
        /// 批量对顶点位置施加变形，便于并行处理。
        /// </summary>
        /// <param name="warpFunc">接收顶点位置视图的变形函数</param>
        void WarpBatch(std::function<void(ViewVec3s)> warpFunc);
        /// <summary>
        /// 返回应用变换矩阵后的流形副本。
        /// </summary>
        /// <param name="transform">变换矩阵</param>
        /// <returns>变换后的流形</returns>
        Impl Transform(const mat3x4& transform) const;
        /// <summary>
        /// 计算本流形与 B 的边-边相交候选对。
        /// </summary>
        /// <param name="B">另一个流形</param>
        /// <param name="inverted">是否交换两个流形的角色</param>
        /// <returns>稀疏索引形式的相交候选对</returns>
        FESparseIndices EdgeCollisions(const Impl& B, bool inverted = false) const;
        /// <summary>
        /// 沿 Z 轴投影，计算给定顶点与本流形三角形的相交候选对。
        /// </summary>
        /// <param name="vertsIn">待检测的顶点集合</param>
        /// <param name="inverted">是否交换两个流形的角色</param>
        /// <returns>稀疏索引形式的相交候选对</returns>
        FESparseIndices VertexCollisionsZ(FETArrayView<const vec3> vertsIn,
                                        bool                   inverted = false) const;

        /// <summary>
        /// 判断流形是否为空（不含三角形）。
        /// </summary>
        /// <returns>为空返回 true</returns>
        bool IsEmpty() const
        {
            return NumTri() == 0;
        }
        /// <summary>
        /// 返回顶点数量。
        /// </summary>
        /// <returns>顶点数</returns>
        size_t NumVert() const
        {
            return _vertPos.size();
        }
        /// <summary>
        /// 返回边的数量（半边数组长度的一半）。
        /// </summary>
        /// <returns>边数</returns>
        size_t NumEdge() const
        {
            return _halfedge.size() / 2;
        }
        /// <summary>
        /// 返回三角形数量（半边数组长度的三分之一）。
        /// </summary>
        /// <returns>三角形数</returns>
        size_t NumTri() const
        {
            return _halfedge.size() / 3;
        }
        /// <summary>
        /// 返回每个顶点的属性向量维度。
        /// </summary>
        /// <returns>属性维度</returns>
        size_t NumProp() const
        {
            return _meshRelation.numProp;
        }
        /// <summary>
        /// 返回属性顶点数量。
        /// </summary>
        /// <returns>属性顶点数</returns>
        size_t NumPropVert() const
        {
            return NumProp() == 0 ? NumVert() : _meshRelation.properties.size() / NumProp();
        }
        /// <summary>
        /// 计算并返回指定的几何属性值。
        /// </summary>
        /// <param name="prop">要查询的属性类型</param>
        /// <returns>属性值</returns>
        double GetProperty(Property prop) const;
        /// <summary>
        /// 计算高斯曲率与平均曲率并写入属性通道。
        /// </summary>
        /// <param name="gaussianIdx">高斯曲率属性索引，-1 表示忽略</param>
        /// <param name="meanIdx">平均曲率属性索引，-1 表示忽略</param>
        void CalculateCurvature(int gaussianIdx, int meanIdx);
        /// <summary>
        /// 重新计算包围盒。
        /// </summary>
        void CalculateBBox();
        /// <summary>
        /// 检查所有顶点坐标是否均为有限值。
        /// </summary>
        /// <returns>全部有限返回 true</returns>
        bool IsFinite() const;
        /// <summary>
        /// 检查三角形顶点索引是否越界。
        /// </summary>
        /// <param name="triVerts">待检查的三角形顶点索引</param>
        /// <returns>索引均合法返回 true</returns>
        bool IsIndexInBounds(FETArrayView<const ivec3> triVerts) const;
        /// <summary>
        /// 依据包围盒尺寸设置容差。
        /// </summary>
        /// <param name="minEpsilon">容差下限，-1 表示不设下限</param>
        /// <param name="useSingle">是否按单精度浮点数计算容差</param>
        void SetEpsilon(double minEpsilon = -1, bool useSingle = false);
        /// <summary>
        /// 检查网格是否为流形（每条边恰被两个三角形共享且绕向一致）。
        /// </summary>
        /// <returns>是流形返回 true</returns>
        bool IsManifold() const;
        /// <summary>
        /// 检查网格是否为二维流形（每个顶点的邻域可参数化）。
        /// </summary>
        /// <returns>是二维流形返回 true</returns>
        bool Is2Manifold() const;
        /// <summary>
        /// 检查网格是否自相交。
        /// </summary>
        /// <returns>存在自相交返回 true</returns>
        bool IsSelfIntersecting() const;
        /// <summary>
        /// 检查三角形绕向是否与面法线一致。
        /// </summary>
        /// <returns>全部一致返回 true</returns>
        bool MatchesTriNormals() const;
        /// <summary>
        /// 返回退化三角形的数量。
        /// </summary>
        /// <returns>退化三角形数</returns>
        int NumDegenerateTris() const;
        /// <summary>
        /// 计算本流形与另一流形之间的最小间隙。
        /// </summary>
        /// <param name="other">另一个流形</param>
        /// <param name="searchLength">搜索距离上限</param>
        /// <returns>最小间隙</returns>
        double MinGap(const Impl& other, double searchLength) const;

        // sort.cpp
        /// <summary>
        /// 完成构造流程：排序顶点与面，并整理出最终紧凑的数据结构。
        /// </summary>
        void Finish();
        /// <summary>
        /// 按位置对顶点排序，便于合并重复顶点。
        /// </summary>
        void SortVerts();
        /// <summary>
        /// 按映射表重排顶点数据。
        /// </summary>
        /// <param name="vertNew2Old">新顶点索引到旧顶点索引的映射</param>
        /// <param name="numOldVert">重排前的顶点数</param>
        void ReindexVerts(const Ints& vertNew2Old, size_t numOldVert);
        /// <summary>
        /// 压缩属性数组，去除未使用的属性顶点。
        /// </summary>
        void CompactProps();
        /// <summary>
        /// 计算每个面的包围盒及其 Morton code。
        /// </summary>
        /// <param name="faceBox">输出的面包围盒数组</param>
        /// <param name="faceMorton">输出的面 Morton code 数组</param>
        void GetFaceBoxMorton(Boxs& faceBox, FETArray<uint32_t>& faceMorton) const;
        /// <summary>
        /// 按 Morton code 对面进行空间排序。
        /// </summary>
        /// <param name="faceBox">面包围盒数组</param>
        /// <param name="faceMorton">面 Morton code 数组</param>
        void SortFaces(Boxs& faceBox, FETArray<uint32_t>& faceMorton);
        /// <summary>
        /// 按面的重映射表重新排列本流形的面数据。
        /// </summary>
        /// <param name="faceNew2Old">新面索引到旧面索引的映射</param>
        void GatherFaces(const Ints& faceNew2Old);
        /// <summary>
        /// 从 old 流形中按面的重映射表收集面数据。
        /// </summary>
        /// <param name="old">数据来源流形</param>
        /// <param name="faceNew2Old">新面索引到旧面索引的映射</param>
        void GatherFaces(const Impl& old, const Ints& faceNew2Old);

        // face_op.cpp
        /// <summary>
        /// 由面的边索引与半边引用构建三角形。
        /// </summary>
        /// <param name="faceEdge">面的边索引</param>
        /// <param name="halfedgeRef">每个半边对应的原始三角引用</param>
        void Face2Tri(const Ints& faceEdge, const TriRefs& halfedgeRef);
        /// <summary>
        /// 将一段半边转换为带索引的二维多边形。
        /// </summary>
        /// <param name="start">半边范围的起始迭代器</param>
        /// <param name="end">半边范围的结束迭代器</param>
        /// <param name="projection">三维到二维的投影矩阵</param>
        /// <returns>带索引的多边形集合</returns>
        PolygonsIdx Face2Polygons(FETArrayView<Halfedge>::IterC start,
                                  FETArrayView<Halfedge>::IterC end,
                                  mat2x3                      projection) const;
        /// <summary>
        /// 在指定高度处对网格切片，返回二维截面多边形。
        /// </summary>
        /// <param name="height">切片所在高度</param>
        /// <returns>截面多边形集合</returns>
        Polygons Slice(double height) const;
        /// <summary>
        /// 将网格投影到二维平面，返回投影后的多边形。
        /// </summary>
        /// <returns>投影多边形集合</returns>
        Polygons Project() const;

        // edge_op.cpp
        /// <summary>
        /// 清理拓扑：修正绕向、合并重复边并移除折叠的三角形。
        /// </summary>
        void CleanupTopology();
        /// <summary>
        /// 简化拓扑：迭代执行塌边与边交换以减少退化结构。
        /// </summary>
        void SimplifyTopology();
        /// <summary>
        /// 去除与相邻半边重复的边。
        /// </summary>
        /// <param name="edge">要处理的边索引</param>
        void DedupeEdge(int edge);
        /// <summary>
        /// 塌缩指定边，并记录受影响的边。
        /// </summary>
        /// <param name="edge">要塌缩的边索引</param>
        /// <param name="edges">受影响边的输出列表</param>
        void CollapseEdge(int edge, std::vector<int>& edges);
        /// <summary>
        /// 递归执行边交换（翻边），以消除质量较差的三角形。
        /// </summary>
        /// <param name="edge">起始边索引</param>
        /// <param name="tag">用于标记访问状态的标签</param>
        /// <param name="visited">已访问的边集合</param>
        /// <param name="edgeSwapStack">待处理的边交换栈</param>
        /// <param name="edges">受影响边的输出列表</param>
        void RecursiveEdgeSwap(int edge, int& tag, std::vector<int>& visited,
                               std::vector<int>& edgeSwapStack,
                               std::vector<int>& edges);
        /// <summary>
        /// 若边处于折叠状态则将其移除。
        /// </summary>
        /// <param name="edge">边索引</param>
        void RemoveIfFolded(int edge);
        /// <summary>
        /// 将两条边配对。
        /// </summary>
        /// <param name="edge0">第一条边</param>
        /// <param name="edge1">第二条边</param>
        void PairUp(int edge0, int edge1);
        /// <summary>
        /// 更新顶点在起始边到结束边范围内的半边。
        /// </summary>
        /// <param name="vert">顶点索引</param>
        /// <param name="startEdge">起始边</param>
        /// <param name="endEdge">结束边</param>
        void UpdateVert(int vert, int startEdge, int endEdge);
        /// <summary>
        /// 从当前半边出发将环闭合成完整环。
        /// </summary>
        /// <param name="current">当前半边</param>
        /// <param name="end">终止半边</param>
        void FormLoop(int current, int end);
        /// <summary>
        /// 移除由三条边构成的退化三角形。
        /// </summary>
        /// <param name="triEdge">三角形的三条边索引</param>
        void CollapseTri(const ivec3& triEdge);
        /// <summary>
        /// 拆分被夹住（pinched）的顶点，使网格满足流形条件。
        /// </summary>
        void SplitPinchedVerts();

        // subdivision.cpp
        /// <summary>
        /// 返回与指定三角形共享边的相邻三角形。
        /// </summary>
        /// <param name="tri">三角形索引</param>
        /// <returns>相邻三角形索引</returns>
        int GetNeighbor(int tri) const;
        /// <summary>
        /// 返回指定三角形的边（含对边）对应的半边索引。
        /// </summary>
        /// <param name="tri">三角形索引</param>
        /// <returns>半边索引组成的四元组</returns>
        ivec4 GetHalfedges(int tri) const;
        /// <summary>
        /// 返回半边对应的细分重心坐标索引区间。
        /// </summary>
        /// <param name="halfedge">半边索引</param>
        /// <returns>重心坐标索引</returns>
        BaryIndices GetIndices(int halfedge) const;
        /// <summary>
        /// 填充细分时保留顶点的重心坐标。
        /// </summary>
        /// <param name="vertBary">输出的顶点重心坐标数组</param>
        void FillRetainedVerts(FETArray<Barycentric>& vertBary) const;
        /// <summary>
        /// 对网格执行一次细分（Catmull–Clark 式）。
        /// </summary>
        /// <remarks>参数依次为判断三角形是否需要继续细分的谓词、是否对新顶点属性做插值。</remarks>
        /// <returns>保留顶点的重心坐标数组</returns>
        FETArray<Barycentric> Subdivide(std::function<int(vec3, vec4, vec4)>, bool = false);

        // smoothing.cpp
        /// <summary>
        /// 判断半边是否位于四边形内部。
        /// </summary>
        /// <param name="halfedge">半边索引</param>
        /// <returns>位于四边形内部返回 true</returns>
        bool IsInsideQuad(int halfedge) const;
        /// <summary>
        /// 判断半边是否被标记为位于四边形内部。
        /// </summary>
        /// <param name="halfedge">半边索引</param>
        /// <returns>已标记返回 true</returns>
        bool IsMarkedInsideQuad(int halfedge) const;
        /// <summary>
        /// 返回指定半边在给定法线通道上的法线。
        /// </summary>
        /// <param name="halfedge">半边索引</param>
        /// <param name="normalIdx">法线属性通道索引</param>
        /// <returns>法线向量</returns>
        vec3 GetNormal(int halfedge, int normalIdx) const;
        /// <summary>
        /// 由法线推导半边对应的切线。
        /// </summary>
        /// <param name="normal">法线向量</param>
        /// <param name="halfedge">半边索引</param>
        /// <returns>切线向量</returns>
        vec4 TangentFromNormal(const vec3& normal, int halfedge) const;
        /// <summary>
        /// 更新锐化边的平滑度。
        /// </summary>
        /// <remarks>参数为当前的锐化边列表。</remarks>
        /// <returns>更新后的平滑度列表</returns>
        std::vector<Smoothness> UpdateSharpenedEdges(const std::vector<Smoothness>&) const;
        /// <summary>
        /// 返回每个面是否为平面区域的标记。
        /// </summary>
        /// <returns>面的平面标记数组</returns>
        Bools FlatFaces() const;
        /// <summary>
        /// 返回每个顶点所属的平面面索引。
        /// </summary>
        /// <remarks>参数为各面是否为平面区域的标记。</remarks>
        /// <returns>顶点到平面面的映射</returns>
        Ints VertFlatFace(const Bools&) const;
        /// <summary>
        /// 返回每个顶点对应的一个出射半边。
        /// </summary>
        /// <returns>顶点对应的半边索引</returns>
        Ints VertHalfedge() const;
        /// <summary>
        /// 按最小锐角与最小平滑度计算需要锐化的边。
        /// </summary>
        /// <param name="minSharpAngle">触发锐化的最小二面角</param>
        /// <param name="minSmoothness">最小平滑度</param>
        /// <returns>锐化边及其平滑度</returns>
        std::vector<Smoothness> SharpenEdges(double minSharpAngle,
                                             double minSmoothness) const;
        /// <summary>
        /// 降低指定半边的平滑度，使其成为锐边。
        /// </summary>
        /// <param name="halfedge">半边索引</param>
        /// <param name="smoothness">目标平滑度</param>
        void SharpenTangent(int halfedge, double smoothness);
        /// <summary>
        /// 按给定法线通道与最小锐角设置法线。
        /// </summary>
        /// <param name="normalIdx">法线属性通道索引</param>
        /// <param name="minSharpAngle">触发锐化的最小二面角</param>
        void SetNormals(int normalIdx, double minSharpAngle);
        /// <summary>
        /// 对平面区域的切线做线性化处理。
        /// </summary>
        void LinearizeFlatTangents();
        /// <summary>
        /// 在已固定切线的半边之间分配切线。
        /// </summary>
        /// <param name="fixedHalfedges">各半边切线是否已固定的标记</param>
        void DistributeTangents(const Bools& fixedHalfedges);
        /// <summary>
        /// 按指定法线通道生成切线。
        /// </summary>
        /// <param name="normalIdx">法线属性通道索引</param>
        void CreateTangents(int normalIdx);
        /// <summary>
        /// 按给定的边平滑度生成切线。
        /// </summary>
        /// <remarks>参数为锐化边及其平滑度列表。</remarks>
        void CreateTangents(std::vector<Smoothness>);
        /// <summary>
        /// 对网格执行一次细化。
        /// </summary>
        /// <remarks>参数依次为判断三角形是否需要继续细分的谓词、是否对新顶点属性做插值。</remarks>
        void Refine(std::function<int(vec3, vec4, vec4)>, bool = false);

        // quickhull.cpp
        /// <summary>
        /// 计算给定点集的凸包。
        /// </summary>
        /// <param name="vertPos">点集的顶点位置</param>
        void Hull(ViewVec3s vertPos);
    };

    using ImplPtr  = std::shared_ptr<FEManifold::Impl>;
    using CImplPtr = std::shared_ptr<const FEManifold::Impl>;

}
