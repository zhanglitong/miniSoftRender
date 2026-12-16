#pragma     once
#include    "./FEUtils.h"
#include    "../include/FEManifold.h"

namespace   FE
{
    /// <summary>
    /// CSG 节点类型：并集、交集、差集或叶子。
    /// </summary>
    enum class FECsgNodeType
    {
        /// <summary>
        /// 并集
        /// </summary>
        Union,
        /// <summary>
        /// 交集
        /// </summary>
        Intersection,
        /// <summary>
        /// 差集
        /// </summary>
        Difference,
        /// <summary>
        /// 叶子节点
        /// </summary>
        Leaf
    };

    class FECsgLeafNode;

    using ImplPtr  = std::shared_ptr<FEManifold::Impl>;
    using CImplPtr = std::shared_ptr<const FEManifold::Impl>;

    /// <summary>
    /// 构造实体几何（CSG）树的抽象基类，布尔运算延迟求值。
    /// </summary>
    class FECsgNode : public std::enable_shared_from_this<FECsgNode>
    {
    public:
        using CsgNodePtr      = std::shared_ptr<FECsgNode>;
        using CsgLeafNodePtr  = std::shared_ptr<FECsgLeafNode>;
        using CsgNodePtrs     = std::vector<CsgNodePtr>;
        using CsgLeafNodePtrs = std::vector<CsgLeafNodePtr>;

    public:
        /// <summary>
        /// 将本节点求值并转换为叶子节点。
        /// </summary>
        /// <returns>叶子节点指针</returns>
        virtual CsgLeafNodePtr ToLeafNode() const = 0;
        /// <summary>
        /// 返回应用变换矩阵后的新节点。
        /// </summary>
        /// <param name="m">变换矩阵</param>
        /// <returns>变换后的节点</returns>
        virtual CsgNodePtr Transform(const mat3x4& m) const = 0;
        /// <summary>
        /// 返回节点类型。
        /// </summary>
        /// <returns>节点类型</returns>
        virtual FECsgNodeType GetNodeType() const = 0;

        /// <summary>
        /// 与另一个节点执行布尔运算。
        /// </summary>
        /// <param name="second">另一个节点</param>
        /// <param name="op">布尔运算类型</param>
        /// <returns>运算结果节点</returns>
        virtual CsgNodePtr Boolean(const CsgNodePtr& second, OpType op);

        /// <summary>
        /// 返回平移后的新节点。
        /// </summary>
        /// <param name="t">平移向量</param>
        /// <returns>平移后的节点</returns>
        CsgNodePtr Translate(const vec3& t) const;
        /// <summary>
        /// 返回缩放后的新节点。
        /// </summary>
        /// <param name="s">各轴缩放系数</param>
        /// <returns>缩放后的节点</returns>
        CsgNodePtr Scale(const vec3& s) const;
        /// <summary>
        /// 返回旋转后的新节点。
        /// </summary>
        /// <param name="xDegrees">绕 X 轴旋转的角度（度）</param>
        /// <param name="yDegrees">绕 Y 轴旋转的角度（度）</param>
        /// <param name="zDegrees">绕 Z 轴旋转的角度（度）</param>
        /// <returns>旋转后的节点</returns>
        CsgNodePtr Rotate(double xDegrees = 0, double yDegrees = 0, double zDegrees = 0) const;
    };

    /// <summary>
    /// CSG 树的叶子节点，直接持有一个流形实现及其变换矩阵。
    /// </summary>
    class FECsgLeafNode final : public FECsgNode
    {
    public:
        /// <summary>
        /// 构造空的叶子节点。
        /// </summary>
        FECsgLeafNode();
        /// <summary>
        /// 由流形实现构造叶子节点。
        /// </summary>
        /// <param name="_pImpl">流形实现指针</param>
        FECsgLeafNode(CImplPtr _pImpl);
        /// <summary>
        /// 由流形实现与变换矩阵构造叶子节点。
        /// </summary>
        /// <param name="_pImpl">流形实现指针</param>
        /// <param name="_transform">变换矩阵</param>
        FECsgLeafNode(CImplPtr _pImpl, mat3x4 _transform);

        /// <summary>
        /// 返回叶子节点持有的流形实现。
        /// </summary>
        /// <returns>流形实现指针</returns>
        CImplPtr GetImpl() const;

        /// <summary>
        /// 返回自身，因为叶子节点已经是求值结果。
        /// </summary>
        /// <returns>叶子节点指针</returns>
        CsgLeafNodePtr ToLeafNode() const override;

        /// <summary>
        /// 返回应用变换矩阵后的新叶子节点。
        /// </summary>
        /// <param name="m">变换矩阵</param>
        /// <returns>变换后的节点</returns>
        CsgNodePtr Transform(const mat3x4& m) const override;

        /// <summary>
        /// 返回节点类型（Leaf）。
        /// </summary>
        /// <returns>节点类型</returns>
        FECsgNodeType GetNodeType() const override;

        /// <summary>
        /// 将多个叶子节点组合为一个叶子节点（合并流形并累加变换）。
        /// </summary>
        /// <param name="nodes">待组合的叶子节点列表</param>
        /// <returns>组合后的叶子节点</returns>
        static CsgLeafNodePtr Compose(const CsgLeafNodePtrs& nodes);

    private:
        /// <summary>
        /// 持有的流形实现
        /// </summary>
        mutable CImplPtr _pImpl;
        /// <summary>
        /// 应用于流形的变换矩阵
        /// </summary>
        mutable mat3x4 _transform = mat3x4(1.0);
    };

    /// <summary>
    /// CSG 树的运算节点，延迟对子节点执行布尔运算。
    /// </summary>
    class FECsgOpNode final : public FECsgNode
    {
    public:
        /// <summary>
        /// 构造空的运算节点。
        /// </summary>
        FECsgOpNode();
        /// <summary>
        /// 由子节点列表与算子构造运算节点。
        /// </summary>
        /// <param name="children">子节点列表</param>
        /// <param name="op">布尔运算类型</param>
        FECsgOpNode(const CsgNodePtrs& children, OpType op);

        /// <summary>
        /// 与另一个节点执行布尔运算，同类算子会被合并。
        /// </summary>
        /// <param name="second">另一个节点</param>
        /// <param name="op">布尔运算类型</param>
        /// <returns>运算结果节点</returns>
        CsgNodePtr Boolean(const CsgNodePtr& second, OpType op) override;

        /// <summary>
        /// 返回包含变换的运算节点。
        /// </summary>
        /// <param name="m">变换矩阵</param>
        /// <returns>变换后的节点</returns>
        CsgNodePtr Transform(const mat3x4& m) const override;

        /// <summary>
        /// 求值本节点并返回结果叶子节点。
        /// </summary>
        /// <returns>叶子节点指针</returns>
        CsgLeafNodePtr ToLeafNode() const override;

        /// <summary>
        /// 返回节点类型。
        /// </summary>
        /// <returns>节点类型</returns>
        FECsgNodeType GetNodeType() const override;

        /// <summary>
        /// 析构运算节点并释放延迟求值的缓存。
        /// </summary>
        ~FECsgOpNode();

    private:
        /// <summary>
        /// 子节点列表
        /// </summary>
        mutable ConcurrentSharedPtr<CsgNodePtrs> impl_ = ConcurrentSharedPtr<CsgNodePtrs>({});
        /// <summary>
        /// 布尔运算类型
        /// </summary>
        OpType _op;
        /// <summary>
        /// 临时变换矩阵
        /// </summary>
        mat3x4 _transform = mat3x4(1.0);
        // 以下字段用于延迟求值，因此声明为 mutable
        /// <summary>
        /// 延迟求值得到的结果缓存
        /// </summary>
        mutable CsgLeafNodePtr _cache = nullptr;
    };

    using CsgNodePtr      = std::shared_ptr<FECsgNode>;
    using CsgLeafNodePtr  = std::shared_ptr<FECsgLeafNode>;
    using CsgNodePtrs     = std::vector<CsgNodePtr>;
    using CsgLeafNodePtrs = std::vector<CsgLeafNodePtr>;

}
