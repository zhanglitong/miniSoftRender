#pragma     once
#include    "FEVec3.hpp"

namespace   FE
{
    /// <summary>
    /// 四元数模板别名
    /// </summary>
    template<typename T>
    using   tquat   =   glm::tquat<T,   glm::defaultp>;

    /// <summary>
    /// 四元数球面线性插值
    /// </summary>
    /// <param name="a">起始四元数</param>
    /// <param name="b">目标四元数</param>
    /// <param name="t">插值参数(0~1)</param>
    /// <returns>插值结果</returns>
    template<typename T>
    inline tquat<T> slerp(const tquat<T>& a,const tquat<T>& b,T t)
    {
        return glm::slerp(a, b, t);
    }
}
