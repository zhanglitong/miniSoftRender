#include    "../../../inc/skin/render/FEFactorySkeleton.hpp"
#include    "../../../inc/FEContext.hpp"

namespace   FE
{
    namespace
    {
        /// <summary>
        /// 64 位混合哈希:与 std::hash 类似的多项式折叠,
        /// 对连续内存块(矩阵/数组)逐字节折叠
        /// </summary>
        /// <param name="seed">初始种子</param>
        /// <param name="value">待混合的 64 位值</param>
        /// <returns>混合后的新种子</returns>
        inline  uint64  mixHash(uint64 seed,uint64 value)
        {
            /// 与 boost::hash_combine 同构:乘黄金分割常数折叠,分布均匀
            seed    ^=  value + 0x9E3779B97F4A7C15ULL + (seed << 6) + (seed >> 2);
            return  seed;
        }
    }

    FEFactorySkeleton::FEFactorySkeleton(FEContext& ctx)
        :FEFactoryRender(ctx)
    {}

    FEFactorySkeleton::~FEFactorySkeleton()
    {}

    void    FEFactorySkeleton::onDestroy()
    {
        _templates.clear();
        _instanceToTemplate.clear();
    }

    uint64  FEFactorySkeleton::computeTemplateKey(const SkeletonPtr& data)
    {
        if (data == nullptr)
            return  0;
        const   Bones&  bones   =   data->bones();
        uint64          seed    =   0xCBF29CE484222325ULL;
        seed    =   mixHash(seed,uint64(bones.size()));
        /// inverseBind 按字节折叠:同一拓扑矩阵逐位一致才同指纹
        for (const FEBone& bone : bones)
        {
            const   mat4r&  ibm     =   bone.inverseBind;
            const   uint64* bytes   =   reinterpret_cast<const uint64*>(&ibm);
            /// mat4r = 16 个 double = 128 字节 = 16 个 uint64
            for (int i = 0;i < 16;++i)
                seed    =   mixHash(seed,bytes[i]);
        }
        /// 朝向修正也参与指纹:Y-up/Z-up 朝向不同的模型不能共用模板
        const   mat4r&  worldRot =   data->worldRotation();
        const   uint64* wrBytes =   reinterpret_cast<const uint64*>(&worldRot);
        for (int i = 0;i < 16;++i)
            seed    =   mixHash(seed,wrBytes[i]);
        return  seed;
    }

    size_t  FEFactorySkeleton::findOrCreateTemplate(uint64 tplKey,uint16 jointCount)
    {
        /// 模板表按指纹有序,二分定位
        auto    itr =   std::lower_bound(_templates.begin(),_templates.end(),tplKey,
                        [](const SkinTemplate& t,uint64 key){ return t._templateKey < key; });
        if (itr != _templates.end() && itr->_templateKey == tplKey)
            return  size_t(itr - _templates.begin());
        const   size_t      idx =   size_t(itr - _templates.begin());
        SkinTemplate        tpl;
        tpl._templateKey    =   tplKey;
        tpl._jointCount     =   jointCount;
        tpl._instanceCount  =   0;
        _templates.insert(itr,tpl);
        return  idx;
    }

    size_t  FEFactorySkeleton::registerInstance(Node node,Skin skin)
    {
        if (node == nullptr || skin == nullptr || skin->data() == nullptr)
            return  SIZE_MAX;
        SkeletonPtr     data    =   skin->data();
        const   uint64  tplKey  =   computeTemplateKey(data);
        if (tplKey == 0)
            return  SIZE_MAX;
        const   size_t  tplIdx  =   findOrCreateTemplate(tplKey,uint16(data->jointCount()));
        /// 节点已登记过:同模板直接返回,换模板则先回退旧模板计数再改挂
        auto    itr =   _instanceToTemplate.find(node.get());
        if (itr != _instanceToTemplate.end())
        {
            if (itr->second == tplIdx)
                return  tplIdx;
            auto&   oldTpl  =   _templates[itr->second];
            if (oldTpl._instanceCount > 0)
                --oldTpl._instanceCount;
            itr->second =   tplIdx;
        }
        else
            _instanceToTemplate.emplace(node.get(),tplIdx);
        ++_templates[tplIdx]._instanceCount;
        return  tplIdx;
    }

    size_t  FEFactorySkeleton::removeNodesSorted(const Nodes& nodes)
    {
        const   size_t  removed =   FEFactoryRender::removeNodesSorted(nodes);
        if (removed == 0)
            return  0;
        /// 节点已从材质组摘除:同步摘掉实例的模板登记并回退对应模板计数
        for (const Node& node : nodes)
        {
            auto    itr =   _instanceToTemplate.find(node.get());
            if (itr == _instanceToTemplate.end())
                continue;
            auto&   tpl =   _templates[itr->second];
            if (tpl._instanceCount > 0)
                --tpl._instanceCount;
            _instanceToTemplate.erase(itr);
        }
        return  removed;
    }

    uint32  FEFactorySkeleton::instanceCount() const
    {
        uint32  total   =   0;
        for (const SkinTemplate& tpl : _templates)
            total   +=  tpl._instanceCount;
        return  total;
    }
}
