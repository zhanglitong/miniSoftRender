#pragma     once

#include    "FEVec2.hpp"

namespace   FE
{
    /// <summary>
    /// 2x2 矩阵模板别名(列主序)
    /// </summary>
    template<typename T>
    using tmat2 = glm::mat<2,2, T, glm::defaultp>;

}
