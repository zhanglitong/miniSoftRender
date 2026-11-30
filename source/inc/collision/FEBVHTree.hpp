#pragma once

#include "../FEObject.h"
#include "../FEUserObject.hpp"
#include "../mesh/FEMesh.hpp"
#include "../math/FETriangle3.hpp"
#include <cassert>
#include <vector>
#include <algorithm>

namespace FE
{
    /// <summary>
    /// BVH 对外部场景的只读视图:tree 通过它按图元下标取包围盒/中心/三角形,
    /// 子类负责把具体几何数据(如 FEMesh)适配成三角形序列
    /// </summary>
    class BVHSceneView : public FEObject
    {
    public:
        using Triangle = Triangle3r;

    public:
        /// <summary>
        /// 构造场景视图
        /// </summary>
        BVHSceneView(FEContext& ctx)
            : FEObject(ctx)
        {
        }
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~BVHSceneView() = default;
        /// <summary>
        /// 初始化并采集图元数据
        /// </summary>
        /// <returns>true 表示有可用图元</returns>
        virtual bool initialize()
        {
            return false;
        }
        /// <summary>
        /// 图元总数
        /// </summary>
        virtual size_t count() const
        {
            return 0;
        }
        /// <summary>
        /// 指定图元的包围盒
        /// </summary>
        virtual aabb3r aabb(size_t index) const
        {
            UNUSED(index);
            return aabb3r();
        }
        /// <summary>
        /// 指定图元的中心点
        /// </summary>
        virtual real3 center(size_t index) const
        {
            UNUSED(index);
            return real3(real(0));
        }
        /// <summary>
        /// 指定图元的三角形数据
        /// </summary>
        virtual Triangle primitive(size_t index) const
        {
            UNUSED(index);
            return Triangle(real3(real(0)), real3(real(0)), real3(real(0)));
        }
    };
    using BVHScenePtr = SharedPtr<BVHSceneView>;

    /// <summary>
    /// 把 FEMesh 的三角形列表适配成 BVH 场景视图:
    /// 每次初始化都重新解码位置属性并按索引展开成三角形,使再次 build 能反映网格几何变更
    /// </summary>
    class FEMeshBVHScene : public BVHSceneView
    {
    public:
        /// <summary>
        /// 构造网格场景视图
        /// </summary>
        /// <param name="ctx">上下文</param>
        /// <param name="mesh">源网格</param>
        FEMeshBVHScene(FEContext& ctx, Mesh mesh)
            : BVHSceneView(ctx), _mesh(mesh)
        {
        }
        /// <summary>
        /// 解码位置属性并展开所有三角形图元
        /// </summary>
        /// <returns>true 表示采集到三角形</returns>
        bool initialize() override
        {
            if (_mesh == nullptr)
                return false;

            _triangles.clear();
            _centers.clear();

            const FEAttribyteBuffer* posBuf = nullptr;
            for (const auto& var : _mesh->buffers())
            {
                if (var.attr().slot() == IS_VERTEX_POS)
                {
                    posBuf = &var;
                    break;
                }
            }
            if (posBuf == nullptr)
                return false;

            floats decoded;
            if (!FEVertexFormat::unpack(posBuf->data(), posBuf->count(), posBuf->attr().format(), decoded))
                return false;
            const size_t vertCount = posBuf->count();
            if (vertCount == 0)
                return false;
            const size_t comps = decoded.size() / vertCount;
            if (comps < 3)
                return false;

            auto point = [&](int64 index) -> real3
            {
                const size_t off = size_t(index) * comps;
                return real3(real(decoded[off + 0]), real(decoded[off + 1]), real(decoded[off + 2]));
            };
            auto emit = [&](int64 a, int64 b, int64 c)
            {
                if (a < 0 || b < 0 || c < 0)
                    return;
                if (size_t(a) >= vertCount || size_t(b) >= vertCount || size_t(c) >= vertCount)
                    return;
                if (a == b || b == c || a == c)
                    return;
                _triangles.emplace_back(point(a), point(b), point(c));
                _centers.push_back(_triangles.back().center());
            };

            for (const auto& pri : _mesh->primitives())
            {
                if (!pri || pri->primitive() != PRI_TRIANGLES)
                    continue;
                const int64 vOffset = int64(pri->vertexOffset());
                switch (pri->type())
                {
                case DRAW_ARRAY:
                    {
                        const auto* draw = pri->as<FEDrawArray>();
                        if (draw == nullptr)
                            break;
                        const int64 first = int64(draw->start()) + vOffset;
                        for (uint32 i = 0; i + 2 < draw->count(); i += 3)
                            emit(first + i, first + i + 1, first + i + 2);
                    }
                    break;
                case DRAW_ELEMENT_UINT8:
                    {
                        const auto* draw = pri->as<FEDrawElementUint8>();
                        if (draw == nullptr)
                            break;
                        const auto&  index = draw->index();
                        const size_t first = size_t(draw->indexOffset());
                        if (first >= index.size())
                            break;
                        const size_t count = (std::min)(size_t(draw->count()), index.size() - first);
                        for (size_t i = 0; i + 2 < count; i += 3)
                            emit(int64(index[first + i]) + vOffset, int64(index[first + i + 1]) + vOffset, int64(index[first + i + 2]) + vOffset);
                    }
                    break;
                case DRAW_ELEMENT_UINT16:
                    {
                        const auto* draw = pri->as<FEDrawElementUint16>();
                        if (draw == nullptr)
                            break;
                        const auto&  index = draw->index();
                        const size_t first = size_t(draw->indexOffset());
                        if (first >= index.size())
                            break;
                        const size_t count = (std::min)(size_t(draw->count()), index.size() - first);
                        for (size_t i = 0; i + 2 < count; i += 3)
                            emit(int64(index[first + i]) + vOffset, int64(index[first + i + 1]) + vOffset, int64(index[first + i + 2]) + vOffset);
                    }
                    break;
                case DRAW_ELEMENT_UINT32:
                    {
                        const auto* draw = pri->as<FEDrawElementUint32>();
                        if (draw == nullptr)
                            break;
                        const auto&  index = draw->index();
                        const size_t first = size_t(draw->indexOffset());
                        if (first >= index.size())
                            break;
                        const size_t count = (std::min)(size_t(draw->count()), index.size() - first);
                        for (size_t i = 0; i + 2 < count; i += 3)
                            emit(int64(index[first + i]) + vOffset, int64(index[first + i + 1]) + vOffset, int64(index[first + i + 2]) + vOffset);
                    }
                    break;
                default:
                    break;
                }
            }
            /// 保留网格引用:缓存注册表按网格索引树,再次 build 需要重新解码最新几何
            return !_triangles.empty();
        }
        /// <summary>
        /// 三角形总数
        /// </summary>
        size_t count() const override
        {
            return _triangles.size();
        }
        /// <summary>
        /// 指定三角形的包围盒
        /// </summary>
        aabb3r aabb(size_t index) const override
        {
            return index < _triangles.size() ? _triangles[index].aabb() : aabb3r();
        }
        /// <summary>
        /// 指定三角形的中心点
        /// </summary>
        real3 center(size_t index) const override
        {
            return index < _centers.size() ? _centers[index] : real3(real(0));
        }
        /// <summary>
        /// 指定三角形
        /// </summary>
        Triangle primitive(size_t index) const override
        {
            return index < _triangles.size() ? _triangles[index] : Triangle(real3(real(0)), real3(real(0)), real3(real(0)));
        }

    protected:
        /// <summary>
        /// 源网格
        /// </summary>
        Mesh _mesh;
        /// <summary>
        /// 展开后的三角形列表
        /// </summary>
        std::vector<Triangle> _triangles;
        /// <summary>
        /// 三角形中心点缓存,BVH 切分时按图元下标直接取用
        /// </summary>
        real3s _centers;
    };

    /// <summary>
    /// 基于三角形图元的 BVH 树:采用数组存储节点,叶子通过索引区间引用三角形,
    /// 一个叶子最多容纳 _MAX_SIZE 个三角形
    /// </summary>
    class FEBVHTree : public FEObject, public FEUserObject
    {
    public:
        /// <summary>
        /// BVH 节点
        /// </summary>
        struct BVHNode
        {
            /// <summary>
            /// 节点包围盒
            /// </summary>
            aabb3r bounds;
            /// <summary>
            /// 左子节点下标,-1 表示无
            /// </summary>
            int leftChild = -1;
            /// <summary>
            /// 右子节点下标,-1 表示无
            /// </summary>
            int rightChild = -1;
            /// <summary>
            /// 叶子起始图元下标
            /// </summary>
            int firstPrim = -1;
            /// <summary>
            /// 叶子图元数量,大于 0 表示叶子
            /// </summary>
            int primCount = 0;
            /// <summary>
            /// 是否为叶子
            /// </summary>
            bool isLeaf() const
            {
                return primCount > 0;
            }
        };
        using BVHNodes = std::vector<BVHNode>;

    public:
        /// <summary>
        /// 构造 BVH 树
        /// </summary>
        /// <param name="ctx">上下文</param>
        /// <param name="scenePtr">场景视图</param>
        /// <param name="maxPrim">叶子最多容纳的图元数</param>
        FEBVHTree(FEContext& ctx, BVHScenePtr scenePtr, int maxPrim = 8)
            : FEObject(ctx), _MAX_SIZE((std::max)(1, maxPrim))
        {
            _scene = scenePtr;
        }
        /// <summary>
        /// 场景视图
        /// </summary>
        inline BVHSceneView* scene()
        {
            return _scene.get();
        }
        /// <summary>
        /// 场景视图(只读)
        /// </summary>
        inline const BVHSceneView* scene() const
        {
            return _scene.get();
        }
        /// <summary>
        /// 是否为空树(未采集到任何三角形),空树不参与距离/碰撞计算
        /// </summary>
        inline bool empty() const
        {
            return _indices.empty();
        }
        /// <summary>
        /// 根节点
        /// </summary>
        inline BVHNode& root()
        {
            assert(!_nodes.empty());
            return _nodes[0];
        }
        /// <summary>
        /// 根节点(只读)
        /// </summary>
        inline const BVHNode& root() const
        {
            assert(!_nodes.empty());
            return _nodes[0];
        }
        /// <summary>
        /// 构建 BVH 树
        /// </summary>
        virtual void build()
        {
            _indices.clear();
            _nodes.clear();
            if (_scene == nullptr)
                return;
            _scene->initialize();
            const size_t count = _scene->count();
            _indices.resize(count);
            for (size_t i = 0; i < count; ++i)
                _indices[i] = uint(i);
            _nodes.reserve(count * 2);
            /// 根节点
            _nodes.push_back(BVHNode());
            build(0, 0, int(count));
        }

    public:
        /// <summary>
        /// 节点数组
        /// </summary>
        BVHNodes _nodes;
        /// <summary>
        /// 三角形索引重排后的数组
        /// </summary>
        uints _indices;

    protected:
        /// <summary>
        /// 递归构建:按最长轴中位数切分
        /// </summary>
        void build(int nodeIdx, int first, int count)
        {
            BVHNode& node = _nodes[nodeIdx];
            node.bounds.setNull();
            for (int i = 0; i < count; ++i)
                node.bounds.merge(_scene->aabb(_indices[size_t(first + i)]));

            /// 停止条件:图元数量足够少,设为叶子
            if (count <= _MAX_SIZE)
            {
                node.firstPrim = first;
                node.primCount = count;
                return;
            }

            const int axis     = node.bounds.longestAxis();
            const int splitIdx = first + count / 2;

            std::nth_element(_indices.begin() + first, _indices.begin() + splitIdx, _indices.begin() + first + count, [this, axis](uint a, uint b)
                             {
                const   real3   centA   =   _scene->center(a);
                const   real3   centB   =   _scene->center(b);
                if (axis == 0)
                    return  centA.x < centB.x;
                if (axis == 1)
                    return  centA.y < centB.y;
                return  centA.z < centB.z; });

            const int leftCount = splitIdx - first;
            node.leftChild      = int(_nodes.size());
            _nodes.push_back(BVHNode());
            build(node.leftChild, first, leftCount);

            node.rightChild = int(_nodes.size());
            _nodes.push_back(BVHNode());
            build(node.rightChild, splitIdx, count - leftCount);
        }

    protected:
        /// <summary>
        /// 场景视图
        /// </summary>
        BVHScenePtr _scene;
        /// <summary>
        /// 叶子最大图元数量
        /// </summary>
        int _MAX_SIZE = 8;
    };
    using BVHPtr = SharedPtr<FEBVHTree>;

    /// <summary>
    /// 根据网格创建 BVH 树(不自动构建,调用方按需 build)
    /// </summary>
    /// <param name="mesh">源网格</param>
    /// <param name="maxPrim">叶子最多容纳的图元数</param>
    /// <returns>BVH 树,输入为空时返回 nullptr</returns>
    inline BVHPtr makeBVHTree(Mesh mesh, int maxPrim = 8)
    {
        if (mesh == nullptr)
            return nullptr;
        BVHScenePtr scene = new FEMeshBVHScene(mesh->ctx(), mesh);
        return new FEBVHTree(mesh->ctx(), scene, maxPrim);
    }
}
