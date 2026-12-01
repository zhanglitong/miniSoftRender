#pragma once

#include <map>

#include "graphic/FEPassMaterialResolver.h"

namespace FE
{
    /// <summary>
    /// 选中描边遮罩趟策略:把母版材质包成"只输出选中遮罩"的视图。
    /// 管线由本策略克隆母版管线并替换片元着色器生成,材质本身不再认识描边。
    /// </summary>
    class FE_API FESelectionMaterialPolicy : public FEPassMaterialPolicy
    {
    public:
        /// <summary>
        /// 解析描边遮罩趟实际绘制材质
        /// </summary>
        /// <param name="ctx">解析输入</param>
        /// <returns>实际绘制材质;nullptr 表示本趟跳过</returns>
        Material resolve(const FEPassMaterialContext& ctx) override;

        /// <summary>
        /// 母版材质卸载/重载:释放其描边变体管线
        /// </summary>
        /// <param name="base">被卸载/重载的母版材质</param>
        void invalidate(const FEMaterial* base) override;
        /// <summary>
        /// 清空全部描边变体管线(设备销毁前调用)
        /// </summary>
        void clear() override;

    private:
        struct Key
        {
            const FEMaterial*   _base   =   nullptr;
            EPrimitive          _pri    =   PRI_TRIANGLES;

            bool operator<(const Key& other) const
            {
                if (_base != other._base)
                    return _base < other._base;
                return _pri < other._pri;
            }
        };

        /// <summary>
        /// 按母版材质/图元缓存描边变体管线
        /// </summary>
        /// <param name="base">母版材质</param>
        /// <param name="pri">图元类型</param>
        /// <returns>描边变体管线;不可用时为 nullptr</returns>
        Pipeline getOrCreate(const Material& base,
                             EPrimitive pri);

    private:
        std::map<Key, Pipeline> _pipelines;
    };
}
