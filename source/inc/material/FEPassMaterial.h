#pragma once

#include "FEMaterial.hpp"
#include "graphic/FEPassMaterialResolver.h"

namespace FE
{
    /// <summary>
    /// 材质视图:把母版材质包装成"某一趟实际用于绘制的材质"。
    /// 不复制任何 GPU 资源,只把管线/描述符集/动态状态指向本趟结果。
    /// </summary>
    class FE_API FEPassMaterial : public FEMaterial
    {
    public:
        /// <summary>
        /// 构造视图
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        /// <param name="base">母版材质</param>
        /// <param name="pass">趟标识</param>
        /// <param name="state">趟状态</param>
        /// <param name="pipeline">本趟解析出的管线</param>
        FEPassMaterial(FEContext& ctx,
                       Material base,
                       FEPassId pass,
                       const FEPassState& state,
                       Pipeline pipeline);

        /// <summary>
        /// 普通材质接口:全部委托母版材质
        /// </summary>
        uint        renderQueue() const override;
        uint        pushConstantSize() const override;
        PCVOID      pushConstantData() const override;
        bool        isTransparent() const override;
        bool        isTransmission() const override;

        /// <summary>
        /// 动态状态:按本趟状态与解析出的管线设置
        /// </summary>
        void        appDynamicState(CMDPtr cmd, EPrimitive pri) override;

        /// <summary>
        /// 母版材质
        /// </summary>
        Material            base() const { return _base; }
        /// <summary>
        /// 趟标识
        /// </summary>
        FEPassId            passId() const { return _pass; }
        /// <summary>
        /// 趟状态
        /// </summary>
        const FEPassState&  passState() const { return _state; }

    private:
        Material        _base;
        FEPassId        _pass   =   0;
        FEPassState     _state;
    };
}
