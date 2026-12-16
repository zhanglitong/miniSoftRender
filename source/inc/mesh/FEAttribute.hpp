#pragma     once

#include    <type_traits>
#include    <functional>
#include    "../FEObject.h"
#include    "../FEFormat.hpp"
#include    "../FEFormatHelper.hpp"
#include    "../graphic/FEGraphicEnums.h"
namespace   FE
{
    /// <summary>
    /// 顶点属性描述:由输入槽位(slot,语义)与数据格式(format)组成一个属性标识
    /// </summary>
    class   FEAttribute
    {
    public:
        /// <summary>
        /// 构造属性
        /// </summary>
        /// <param name="slot">输入槽位(POS/NORMAL/UV/COLOR 等语义)</param>
        /// <param name="fmt">属性数据的格式</param>
        FEAttribute(FEInputSlot slot = IS_VERTEX_POS,FEFormat fmt = FMT_R32G32B32_FLOAT)
        {
            this->_slot     =   slot;
            this->_format   =   fmt;
        }
        /// <summary>
        /// 业务层命名，POS,NORMAL,UV,COLOR...
        /// </summary>
        FEInputSlot _slot;
        /// <summary>
        /// 属性数据的数据格式
        /// </summary>
        FEFormat    _format;
    public:
        /// <summary>
        /// 获取输入槽位
        /// </summary>
        /// <returns>输入槽位</returns>
        auto        slot() const
        {
            return  _slot;
        }
        /// <summary>
        /// 获取属性数据格式
        /// </summary>
        /// <returns>数据格式</returns>
        auto        format() const
        {
            return  _format;
        }
        /// <summary>
        /// 获取单个元素占用的字节数
        /// </summary>
        /// <returns>元素字节大小</returns>
        uint16      stride() const
        {
            return  FEFormatHelper::sizeOf(_format);
        }
    };

    using   Attrs   =   std::vector<FEAttribute>;
}

