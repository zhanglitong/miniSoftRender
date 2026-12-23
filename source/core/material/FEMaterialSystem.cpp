
#include    "../../inc/material/FEMaterialSystem.hpp"
#include    "../../inc/material/FEMaterialType.hpp"
#include    "../../inc/FEContext.hpp"

namespace   FE
{
    FEMaterialSystem::FEMaterialSystem(FEContext& ctx)
        : _ctx(ctx)
    {}

    FEMaterialSystem::~FEMaterialSystem()
    {
        /// 类型是引用计数对象:这里释放系统持有的引用,
        /// 仍被材质引用的类型会在最后一个引用释放时自行销毁
        FEMutex::ScopeLock  lock(_mutex);
        _types.clear();
    }

    SharedPtr<FEMaterialType>   FEMaterialSystem::type(const String& program)
    {
        if (program.empty())
            return  nullptr;
        /// 类型构造不触碰 GPU(母版管线由 ensureVariant 惰性查询),
        /// 开销很小,查找与创建统一放在同一个锁内,避免重复加锁与二次查找
        FEMutex::ScopeLock  lock(_mutex);
        auto    itr =   _types.find(program);
        if (itr != _types.end())
            return  itr->second;
        SharedPtr<FEMaterialType>   result  =   new FEMaterialType(_ctx,program);
        /// 类型编号随创建顺序分配:工厂键与实例属性都按该编号区分材质类型
        result->setId(++ _nextId);
        _types.emplace(program,result);
        return  result;
    }

    size_t  FEMaterialSystem::typeCount() const
    {
        FEMutex::ScopeLock  lock(_mutex);
        return  _types.size();
    }
}
