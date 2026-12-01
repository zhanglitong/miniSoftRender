#pragma     once

#include    "FEVec3.hpp"
#include    "FEVec4.hpp"
#include    "FEQuat.hpp"
#include    "glm/gtx/euler_angles.hpp"
#include    "glm/gtc/quaternion.hpp"
#include    "glm/gtc/matrix_transform.hpp"
namespace   FE
{
    /// <summary>
    /// 4x4 矩阵模板别名(列主序)
    /// </summary>
    template<typename T>
    using   tmat4       =   glm::mat<4,4, T, glm::defaultp>;

    /// <summary>
    /// 四元数转 4x4 旋转矩阵
    /// </summary>
    /// <param name="q">单位四元数</param>
    /// <returns>对应的旋转矩阵</returns>
    template<typename T>
    static inline   tmat4<T>   quatToMat4(const tquat<T>& q)
    {
        return  glm::mat4_cast(q);
    }

    /// <summary>
    /// 4x4 旋转矩阵转四元数
    /// </summary>
    /// <param name="m">旋转矩阵(不含缩放)</param>
    /// <returns>对应的单位四元数</returns>
    template<typename T>
    static inline   tquat<T>   mat4ToQuat(const tmat4<T>& m)
    {
        return  glm::quat_cast(m);
    }
}

