#pragma     once

#include    "FEVec3.hpp"

namespace   FE
{
    /// <summary>
    /// 3x3 矩阵模板别名(列主序)
    /// </summary>
    template<typename T>
    using tmat3 = glm::mat<3,3, T, glm::defaultp>;
}

