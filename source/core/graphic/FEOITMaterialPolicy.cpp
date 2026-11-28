#include "graphic/FEOITMaterialPolicy.h"

#include "FEMutex.hpp"
#include "graphic/FEOITManager.h"
#include "material/FEPassMaterial.h"

namespace FE
{
    Material FEOITMaterialPolicy::resolve(const FEPassMaterialContext& ctx)
    {
        if (ctx._pass == nullptr || ctx._base == nullptr)
            return nullptr;

        /// 材质显式拒绝本趟(如文本叠加层跳过 OIT)
        if (!ctx._base->supportsPass("oit"))
            return nullptr;

        auto mgr = FEOITManager::active();
        if (mgr == nullptr)
            return nullptr;

        auto oit = getOrCreate(ctx._base, ctx._primitive, mgr->sampleCount());
        if (oit == nullptr)
            return nullptr;

        return Material(new FEPassMaterial(const_cast<FEContext&>(ctx._base->ctx()),
                                           ctx._base,
                                           ctx._pass->_id,
                                           ctx._pass->_state,
                                           oit));
    }

    void FEOITMaterialPolicy::invalidate(const FEMaterial* base)
    {
        if (base == nullptr)
            return;

        for (auto it = _pipelines.begin(); it != _pipelines.end();)
        {
            if (it->first._base == base)
                it = _pipelines.erase(it);
            else
                ++it;
        }
    }

    void FEOITMaterialPolicy::clear()
    {
        _pipelines.clear();
    }

    Pipeline FEOITMaterialPolicy::getOrCreate(const Material& base,
                                              EPrimitive pri,
                                              uint32 sampleCount)
    {
        const Key key{ base.get(), pri, sampleCount };
        auto it = _pipelines.find(key);
        if (it != _pipelines.end())
            return it->second;

        auto basePipeline = base->pipeline(pri);
        if (basePipeline == nullptr)
            return nullptr;

        /// 加载 pass shader 可能访问设备缓存,先取再锁,避免与管线创建重复加锁
        auto fs = base->passFragmentShader("oit");
        if (fs == nullptr)
            return nullptr;

        FEMutex::ScopeLock lock(const_cast<FEContext&>(base->ctx()).device().gpuMutex());

        it = _pipelines.find(key);
        if (it != _pipelines.end())
            return it->second;

        FEPipeline::CreateInfo cInfo = basePipeline->cInfo();

        /// 按 stage 类型替换片元着色器:XML 的 shader 顺序不固定
        for (auto& shader : cInfo._shaders)
        {
            if (shader != nullptr && shader->cInfo()._shaderType == ST_FRAGMENT_BIT)
                shader = fs;
        }

        cInfo._colorAttachmentCount = 0;
        cInfo._enableDepthWrite     = false;
        cInfo._enableColorBlend     = false;
        cInfo._sampleCount          = sampleCount;

        auto pl = const_cast<FEContext&>(base->ctx()).device().createGPipeline();
        if (pl == nullptr || !pl->create(cInfo))
            return nullptr;

        pl->setName(basePipeline->name() + ".oit");
        /// 显式转换:GPipeline(SharedPtr<FEGPipeline>)→ Pipeline(SharedPtr<FEPipeline>)
        /// 若隐式转换会先后触发两次用户定义转换(C4927)
        Pipeline    result(pl.get());
        _pipelines.emplace(key, result);
        return result;
    }
}
