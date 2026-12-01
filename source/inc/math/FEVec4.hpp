#pragma     once

#include    "glm/glm.hpp"

namespace   FE
{
    /// <summary>
    /// 四维向量模板别名(列向量)
    /// </summary>
    template<typename T>
    using tvec4 = glm::vec<4, T, glm::defaultp>;
}
