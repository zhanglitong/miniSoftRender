#pragma     once
#include    "./utils.h"
#include    "manifold/manifold.h"

namespace manifold 
{
    enum class CsgNodeType 
    { 
        Union, 
        Intersection, 
        Difference, 
        Leaf 
    };

    class   CsgLeafNode;

    using   ImplPtr     =   std::shared_ptr<Manifold::Impl>;
    using   CImplPtr    =   std::shared_ptr<const Manifold::Impl>;


    class   CsgNode : public std::enable_shared_from_this<CsgNode> 
    {
    public:
        using   CsgNodePtr      =   std::shared_ptr<CsgNode>;
        using   CsgLeafNodePtr  =   std::shared_ptr<CsgLeafNode>;
        using   CsgNodePtrs     =   std::vector<CsgNodePtr>;
        using   CsgLeafNodePtrs =   std::vector<CsgLeafNodePtr>;
     public:
        virtual CsgLeafNodePtr  ToLeafNode() const = 0;
        virtual CsgNodePtr      Transform(const mat3x4 &m) const = 0;
        virtual CsgNodeType     GetNodeType() const = 0;

        virtual CsgNodePtr      Boolean(const CsgNodePtr &second, OpType op);

        CsgNodePtr Translate(const vec3 &t) const;
        CsgNodePtr Scale(const vec3 &s) const;
        CsgNodePtr Rotate(double xDegrees = 0, double yDegrees = 0,double zDegrees = 0) const;
    };

    class   CsgLeafNode final : public CsgNode 
    {
    public:
        CsgLeafNode();
        CsgLeafNode(CImplPtr _pImpl);
        CsgLeafNode(CImplPtr _pImpl, mat3x4 _transform);

        CImplPtr GetImpl() const;

        CsgLeafNodePtr ToLeafNode() const override;

        CsgNodePtr Transform(const mat3x4 &m) const override;

        CsgNodeType GetNodeType() const override;

        static CsgLeafNodePtr Compose(const CsgLeafNodePtrs &nodes);

     private:
        mutable CImplPtr    _pImpl;
        mutable mat3x4      _transform = mat3x4(1.0);
    };

    class   CsgOpNode final : public CsgNode 
    {
     public:
        CsgOpNode();
        CsgOpNode(const CsgNodePtrs &children, OpType op);

        CsgNodePtr      Boolean(const CsgNodePtr &second,OpType op) override;

        CsgNodePtr      Transform(const mat3x4 &m) const override;

        CsgLeafNodePtr  ToLeafNode() const override;

        CsgNodeType     GetNodeType() const override;

        ~CsgOpNode();

    private:
        mutable ConcurrentSharedPtr<CsgNodePtrs> impl_ =    ConcurrentSharedPtr<CsgNodePtrs>({});
        OpType      _op;
        mat3x4      _transform  =   mat3x4(1.0);
        // the following fields are for lazy evaluation, so they are mutable
        mutable CsgLeafNodePtr _cache = nullptr;
    };


    using   CsgNodePtr      =   std::shared_ptr<CsgNode>;
    using   CsgLeafNodePtr  =   std::shared_ptr<CsgLeafNode>;
    using   CsgNodePtrs     =   std::vector<CsgNodePtr>;
    using   CsgLeafNodePtrs =   std::vector<CsgLeafNodePtr>;

}
