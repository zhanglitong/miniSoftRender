#include "graphic/FEPassMaterialResolver.h"

#include <cstring>

namespace FE
{
    namespace
    {
        uint32 hashString(const String& value)
        {
            uint32 h = 2166136261u;
            for (char c : value)
            {
                h ^= uint8(c);
                h *= 16777619u;
            }
            return h;
        }

        uint32 hashState(const FEPassState& state)
        {
            uint32 h = 2166136261u;
            auto mix = [&h](uint32 v)
            {
                h ^= v;
                h *= 16777619u;
            };
            mix(state._colorCount);
            mix(uint32(state._colorFormat));
            mix(state._sampleCount);
            mix(state._depthTest ? 1u : 0u);
            mix(state._depthWrite ? 1u : 0u);
            mix(state._blend ? 1u : 0u);
            mix(uint32(state._cullMode));
            mix(hashString(state._shaderPass));
            return h;
        }
    }

    struct FEPassMaterialResolver::Impl
    {
        struct Key
        {
            FEPassId            _pass   =   0;
            const FEMaterial*   _base   =   nullptr;
            EPrimitive          _pri    =   PRI_TRIANGLES;
            uint32              _state  =   0;

            bool operator<(const Key& other) const
            {
                if (_pass != other._pass)
                    return _pass < other._pass;
                if (_base != other._base)
                    return _base < other._base;
                if (_pri != other._pri)
                    return _pri < other._pri;
                return _state < other._state;
            }
        };

        std::map<FEPassId, std::shared_ptr<FEPassMaterialPolicy>>   _policies;
        std::map<Key, Material>                               _cache;
        FEPipelineCache*                                      _pipelines  =   nullptr;
    };

    FEPassMaterialResolver::FEPassMaterialResolver()
        : _impl(new Impl())
    {
    }

    FEPassMaterialResolver::~FEPassMaterialResolver() = default;

    bool FEPassMaterialResolver::registerPolicy(FEPassId pass,
                                                std::shared_ptr<FEPassMaterialPolicy> policy)
    {
        if (pass == 0 || policy == nullptr)
            return false;

        /// 策略替换后旧的解析结果不再可信
        for (auto it = _impl->_cache.begin(); it != _impl->_cache.end();)
        {
            if (it->first._pass == pass)
                it = _impl->_cache.erase(it);
            else
                ++it;
        }

        _impl->_policies[pass] = std::move(policy);
        return true;
    }

    void FEPassMaterialResolver::unregisterPolicy(FEPassId pass)
    {
        _impl->_policies.erase(pass);
        for (auto it = _impl->_cache.begin(); it != _impl->_cache.end();)
        {
            if (it->first._pass == pass)
                it = _impl->_cache.erase(it);
            else
                ++it;
        }
    }

    Material FEPassMaterialResolver::resolve(const FEPassDesc& pass,
                                             const Material& base,
                                             EPrimitive pri)
    {
        if (base == nullptr)
            return nullptr;

        auto policyIt = _impl->_policies.find(pass._id);
        if (policyIt == _impl->_policies.end())
            return base;

        const Impl::Key key
        {
            pass._id,
            base.get(),
            pri,
            hashState(pass._state),
        };

        auto cacheIt = _impl->_cache.find(key);
        if (cacheIt != _impl->_cache.end())
            return cacheIt->second;

        FEPassMaterialContext ctx;
        ctx._pass       =   &pass;
        ctx._base       =   base;
        ctx._primitive  =   pri;
        ctx._pipelines  =   _impl->_pipelines;

        Material result = policyIt->second->resolve(ctx);
        _impl->_cache.emplace(key, result);
        return result;
    }

    void FEPassMaterialResolver::setPipelineCache(FEPipelineCache* cache)
    {
        _impl->_pipelines = cache;
    }

    FEPipelineCache* FEPassMaterialResolver::pipelineCache() const
    {
        return _impl->_pipelines;
    }

    void FEPassMaterialResolver::invalidate(const FEMaterial* base)
    {
        if (base == nullptr)
            return;

        for (auto it = _impl->_cache.begin(); it != _impl->_cache.end();)
        {
            if (it->first._base == base)
                it = _impl->_cache.erase(it);
            else
                ++it;
        }

        /// 策略可能持有由该母版材质克隆出的管线,一并失效
        for (auto& var : _impl->_policies)
            var.second->invalidate(base);
    }

    void FEPassMaterialResolver::invalidateAll()
    {
        _impl->_cache.clear();
        for (auto& var : _impl->_policies)
            var.second->clear();
    }

    void FEPassMaterialResolver::reset()
    {
        _impl->_cache.clear();
        /// 策略持有克隆管线,设备销毁前必须一并释放
        _impl->_policies.clear();
    }
}
