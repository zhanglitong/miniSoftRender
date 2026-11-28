#include "material/FEPassMaterial.h"
#include "graphic/FECmdBuffer.h"

namespace FE
{
    FEPassMaterial::FEPassMaterial(FEContext& ctx,
                                   Material base,
                                   FEPassId pass,
                                   const FEPassState& state,
                                   Pipeline pipeline)
        : FEMaterial(ctx)
        , _base(std::move(base))
        , _pass(pass)
        , _state(state)
    {
        /// 非虚的 pipeline(pri) 读的就是 _pipelines,这里填入本趟解析结果
        for (uint8 i = 0; i < PRI_MAX; ++i)
            _pipelines[i] = pipeline;

        /// 视图不复制资源,只共享母版材质的描述符集句柄
        if (_base != nullptr)
            _dsets = _base->dsets();
    }

    uint FEPassMaterial::renderQueue() const
    {
        return _base != nullptr ? _base->renderQueue() : FEMaterial::renderQueue();
    }

    uint FEPassMaterial::pushConstantSize() const
    {
        return _base != nullptr ? _base->pushConstantSize() : 0;
    }

    PCVOID FEPassMaterial::pushConstantData() const
    {
        return _base != nullptr ? _base->pushConstantData() : nullptr;
    }

    bool FEPassMaterial::isTransparent() const
    {
        return _base != nullptr ? _base->isTransparent() : false;
    }

    bool FEPassMaterial::isTransmission() const
    {
        return _base != nullptr ? _base->isTransmission() : false;
    }

    void FEPassMaterial::appDynamicState(CMDPtr cmd, EPrimitive pri)
    {
        if (cmd == nullptr)
            return;

        /// 先让母版材质刷新自身动态状态与 push constant
        /// (如文本按视口尺寸刷新屏幕参数),再按本趟状态覆盖光栅化设置
        if (_base != nullptr)
            _base->appDynamicState(cmd, pri);
        else
            FEMaterial::appDynamicState(cmd, pri);

        cmd->setPrimitiveTopology(pri);

        const bool  isLine  =   (pri == PRI_LINES || pri == PRI_LINE_STRIP);
        if (_state._cullMode >= 0)
            cmd->setCullMode(CullMode(_state._cullMode));
        else
            cmd->setCullMode(isLine ? CullMode::CM_NULL : CullMode::CM_BACK);

        cmd->setDepthTest(_state._depthTest);
        if (isLine)
            cmd->setLineWidth(1.0f);
    }
}
