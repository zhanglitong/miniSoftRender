#pragma once

#include <map>
#include <memory>

#include "material/FEMaterial.hpp"
#include "graphic/FEGraphicEnums.h"

namespace FE
{
    class FEPipelineCache;
    class FEPassMaterial;

    /// <summary>
    /// 趟标识:各 feature 用 FE_PASS_ID("shadow") 之类的常量注册,
    /// 避免 draw 时比较字符串
    /// </summary>
    using FEPassId = uint32;

    /// <summary>
    /// 编译期趟哈希(FNV-1a)
    /// </summary>
    constexpr FEPassId FE_PASS_ID(const char* name)
    {
        uint32 h = 2166136261u;
        while (*name)
        {
            h ^= (uint8)*name++;
            h *= 16777619u;
        }
        return h;
    }

    /// <summary>
    /// 一趟的帧缓冲/光栅状态:只回答"这一趟怎么光栅化",
    /// 不包含任何具体效果语义
    /// </summary>
    struct FEPassState
    {
        uint32      _colorCount   =   1;
        FEFormat    _colorFormat  =   FMT_NONE;
        uint32      _sampleCount  =   1;
        bool        _depthTest    =   true;
        bool        _depthWrite   =   true;
        bool        _blend        =   false;
        int         _cullMode     =   -1;                       ///< -1=程序默认
        String      _shaderPass   =   "base";                   ///< "base"/"shadow"/"oit"...
    };

    /// <summary>
    /// 趟描述:标识 + 状态
    /// </summary>
    struct FEPassDesc
    {
        FEPassId    _id     =   0;
        FEPassState _state;
    };

    /// <summary>
    /// 一次材质解析的输入
    /// </summary>
    struct FEPassMaterialContext
    {
        const FEPassDesc*   _pass       =   nullptr;             ///< 不能为空
        Material            _base       =   nullptr;             ///< 母版材质,不能为空
        EPrimitive          _primitive  =   PRI_TRIANGLES;       ///< 当前图元
        FEPipelineCache*    _pipelines  =   nullptr;             ///< 可选:管线缓存
    };

    /// <summary>
    /// 趟材质策略:阴影/OIT/深度预pass 各自实现。
    /// 返回 nullptr 表示本趟跳过该材质。
    /// </summary>
    class FE_API FEPassMaterialPolicy
    {
    public:
        virtual ~FEPassMaterialPolicy() = default;

        /// <summary>
        /// 解析本趟实际用于绘制的材质
        /// </summary>
        /// <param name="ctx">解析输入</param>
        /// <returns>实际绘制材质;nullptr 表示跳过</returns>
        virtual Material resolve(const FEPassMaterialContext& ctx) = 0;

        /// <summary>
        /// 母版材质卸载/重载:释放与其相关的克隆管线等缓存
        /// </summary>
        /// <param name="base">被卸载/重载的母版材质</param>
        virtual void invalidate(const FEMaterial* base)
        {
            (void)base;
        }
        /// <summary>
        /// 清空全部克隆管线等缓存(设备销毁前调用)
        /// </summary>
        virtual void clear() {}
    };

    /// <summary>
    /// 材质解析器:把 (趟, 母版材质, 图元) 解析成实际绘制材质。
    /// 返回值可能是 base 本身、共享材质(MaterialShadow)或视图(FEPassMaterial)。
    /// </summary>
    class FE_API FEPassMaterialResolver
    {
    public:
        FEPassMaterialResolver();
        ~FEPassMaterialResolver();

        FEPassMaterialResolver(const FEPassMaterialResolver&) = delete;
        FEPassMaterialResolver& operator=(const FEPassMaterialResolver&) = delete;

        /// <summary>
        /// 注册/替换某个趟的策略;未注册的趟默认返回 base
        /// </summary>
        bool registerPolicy(FEPassId pass, std::shared_ptr<FEPassMaterialPolicy> policy);
        /// <summary>
        /// 注销策略
        /// </summary>
        void unregisterPolicy(FEPassId pass);

        /// <summary>
        /// 解析入口。默认返回 base;策略可返回共享材质或视图。
        /// </summary>
        /// <param name="pass">趟描述</param>
        /// <param name="base">母版材质</param>
        /// <param name="pri">图元类型</param>
        /// <returns>实际绘制材质;nullptr 表示本趟不绘制</returns>
        Material resolve(const FEPassDesc& pass,
                         const Material& base,
                         EPrimitive pri);

        /// <summary>
        /// 注入管线缓存(可选)
        /// </summary>
        void setPipelineCache(FEPipelineCache* cache);
        /// <summary>
        /// 获取管线缓存
        /// </summary>
        FEPipelineCache* pipelineCache() const;

        /// <summary>
        /// 材质卸载/重载时失效对应缓存
        /// </summary>
        void invalidate(const FEMaterial* base);
        /// <summary>
        /// 清空全部缓存(设备重建/场景切换)
        /// </summary>
        void invalidateAll();
        /// <summary>
        /// 清空缓存与全部策略:释放策略持有的克隆管线,
        /// 需在设备销毁前调用
        /// </summary>
        void reset();

    private:
        struct Impl;
        std::unique_ptr<Impl> _impl;
    };
}
