#pragma once

#include <map>

#include "graphic/FEPassMaterialResolver.h"

namespace FE
{
    /// <summary>
    /// OIT 收集趟策略:把母版材质包成"无颜色输出、只写透明层"的视图。
    /// 管线由本策略克隆母版管线并替换片元着色器生成,材质本身不再认识 OIT。
    /// </summary>
    class FE_API FEOITMaterialPolicy : public FEPassMaterialPolicy
    {
    public:
        /// <summary>
        /// 解析 OIT 收集趟实际绘制材质
        /// </summary>
        Material resolve(const FEPassMaterialContext& ctx) override;

        /// <summary>
        /// 母版材质卸载/重载:释放其 OIT 变体管线
        /// </summary>
        void invalidate(const FEMaterial* base) override;
        /// <summary>
        /// 清空全部 OIT 变体管线(设备销毁前调用)
        /// </summary>
        void clear() override;

    private:
        struct Key
        {
            const FEMaterial*   _base   =   nullptr;
            EPrimitive          _pri    =   PRI_TRIANGLES;
            uint32              _sample =   1;

            bool operator<(const Key& other) const
            {
                if (_base != other._base)
                    return _base < other._base;
                if (_pri != other._pri)
                    return _pri < other._pri;
                return _sample < other._sample;
            }
        };

        /// <summary>
        /// 按母版材质/图元/采样数缓存 OIT 变体
        /// </summary>
        Pipeline getOrCreate(const Material& base,
                             EPrimitive pri,
                             uint32 sampleCount);

    private:
        std::map<Key, Pipeline> _pipelines;
    };
}
