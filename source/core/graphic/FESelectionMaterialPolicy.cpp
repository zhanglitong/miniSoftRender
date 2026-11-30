#include "graphic/FESelectionMaterialPolicy.h"

#include "FEMutex.hpp"
#include "graphic/FEDevice.h"
#include "material/FEPassMaterial.h"

namespace FE
{
    Material FESelectionMaterialPolicy::resolve(const FEPassMaterialContext& ctx)
    {
        if (ctx._pass == nullptr || ctx._base == nullptr)
            return nullptr;

        /// 材质显式拒绝本趟
        if (!ctx._base->supportsPass("selection"))
            return nullptr;

        /// 没有 shaderProgram 的材质不提供按趟片元着色器(如文本/天空)
        if (ctx._base->shaderProgram().empty())
            return nullptr;

        auto mask = getOrCreate(ctx._base, ctx._primitive);
        if (mask == nullptr)
            return nullptr;

        return Material(new FEPassMaterial(const_cast<FEContext&>(ctx._base->ctx()),
                                           ctx._base,
                                           ctx._pass->_id,
                                           ctx._pass->_state,
                                           mask));
    }

    void FESelectionMaterialPolicy::invalidate(const FEMaterial* base)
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

    void FESelectionMaterialPolicy::clear()
    {
        _pipelines.clear();
    }

    Pipeline FESelectionMaterialPolicy::getOrCreate(const Material& base,
                                                    EPrimitive pri)
    {
        const Key key{ base.get(), pri };
        auto it = _pipelines.find(key);
        if (it != _pipelines.end())
            return it->second;

        auto basePipeline = base->pipeline(pri);
        if (basePipeline == nullptr)
            return nullptr;

        /// 加载 pass shader 可能访问设备缓存,先取再锁,避免与管线创建重复加锁
        auto fs = base->passFragmentShader("selection");
        if (fs == nullptr)
        {
            /// 缓存"无 selection 着色器"的结果:避免每帧逐组重复尝试加载文件
            _pipelines.emplace(key,nullptr);
            return nullptr;
        }

        FEMutex::ScopeLock lock(const_cast<FEContext&>(base->ctx()).device().gpuMutex());

        it = _pipelines.find(key);
        if (it != _pipelines.end())
            return it->second;

        FEPipeline::CreateInfo cInfo = basePipeline->cInfo();

        /// 复用母版管线的描述符集布局:selection 片元着色器不声明任何绑定,
        /// 若按反射重建 set0,会与绘制时绑定的母版材质描述符集不兼容
        cInfo._dsLayouts    =   basePipeline->cInfo()._dsLayouts;

        /// 按 stage 类型替换片元着色器:XML 的 shader 顺序不固定
        for (auto& shader : cInfo._shaders)
        {
            if (shader != nullptr && shader->cInfo()._shaderType == ST_FRAGMENT_BIT)
                shader = fs;
        }

        /// 遮罩目标固定为单采样颜色 + 深度:输出选中位,不需要混合
        cInfo._colorAttachmentCount = 1;
        cInfo._sampleCount          = 1;
        cInfo._enableDepthTest      = true;
        cInfo._enableDepthWrite     = true;
        cInfo._enableColorBlend     = false;
        cInfo._premultipliedAlpha   = false;

        auto pl = const_cast<FEContext&>(base->ctx()).device().createGPipeline();
        if (pl == nullptr || !pl->create(cInfo))
            return nullptr;

        pl->setName(basePipeline->name() + ".selection");
        /// 显式转换:GPipeline(SharedPtr<FEGPipeline>)→ Pipeline(SharedPtr<FEPipeline>)
        /// 若隐式转换会先后触发两次用户定义转换(C4927)
        Pipeline    result(pl.get());
        _pipelines.emplace(key, result);
        return result;
    }
}
