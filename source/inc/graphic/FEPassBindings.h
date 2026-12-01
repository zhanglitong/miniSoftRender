#pragma     once

#include    "FEDSet.h"

namespace   FE
{
    /// <summary>
    /// 趟级描述符绑定:建趟方填充材质 set 0 之后需要额外绑定的描述符集
    /// (如 OIT 透明层 SSBO 的共享 set),随 FERenderPassInfo 下发。
    /// 渲染工厂按顺序绑定,不关心这些 set 具体承载什么效果
    /// </summary>
    class   FEPassBindings
    {
    public:
        /// <summary>
        /// 获取全局描述符集列表(非 const)
        /// </summary>
        /// <returns>描述符集列表引用</returns>
        DSets&          globalDSets()       { return _globalDSets; }
        /// <summary>
        /// 获取全局描述符集列表(const)
        /// </summary>
        /// <returns>描述符集列表常量引用</returns>
        const   DSets&  globalDSets() const { return _globalDSets; }

    protected:
        DSets   _globalDSets;   ///< 全局描述符集列表
    };
}
