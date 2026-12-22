#pragma     once

#include    <vector>
#include    "../FEFormatHelper.hpp"
#include    "../graphic/FEGraphicEnums.h"

namespace   FE
{
    /// <summary>
    /// 材质参数表中的一个参数项:描述参数名、格式与在参数块内的字节偏移。
    /// 参数项只用于文档化布局与调试检查,GPU 上传按整块字节拷贝完成
    /// </summary>
    struct  FEMaterialSchemaParam
    {
        /// <summary>
        /// 参数名,与着色器参数块内的成员名一致
        /// </summary>
        String      _name;
        /// <summary>
        /// 参数格式:决定单个元素的字节数,数组参数按 _count 展开
        /// </summary>
        FEFormat    _format  =   FMT_NONE;
        /// <summary>
        /// 参数在参数块内的字节偏移
        /// </summary>
        uint32      _offset  =   0;
        /// <summary>
        /// 元素个数(数组参数,如 vec4[12] 的 12);1 表示标量
        /// </summary>
        uint32      _count   =   1;
        /// <summary>
        /// 参数占用字节数:元素字节数 × 元素个数
        /// </summary>
        /// <returns>字节数,格式未知时为 0</returns>
        uint32      size() const
        {
            return  uint32(FEFormatHelper::sizeOf(_format)) * (_count > 0 ? _count : 1);
        }
    };
    /// <summary>
    /// 参数项列表(顺序即参数块内的声明顺序)
    /// </summary>
    using   SchemaParams    =   std::vector<FEMaterialSchemaParam>;
    /// <summary>
    /// 材质参数表 schema,对应管线 XML 的 materials 段。
    /// 同一类型的所有材质实例共用一块 storage buffer,以实例 matId 作数组下标:
    /// 材质实例不再各自持有参数 UBO,着色器据 matId 直接取本实例参数
    /// </summary>
    struct  FEMaterialSchema
    {
        /// <summary>
        /// 参数块名(着色器内 buffer 块名,用于调试核对)
        /// </summary>
        String      _block;
        /// <summary>
        /// 描述符集编号
        /// </summary>
        uint16      _set        =   0;
        /// <summary>
        /// 绑定槽位
        /// </summary>
        uint16      _binding    =   0;
        /// <summary>
        /// 每个实例槽位占用的字节数(storage buffer 数组步长)
        /// </summary>
        uint32      _stride     =   0;
        /// <summary>
        /// 预先分配的实例槽位数量,超出后按需扩容
        /// </summary>
        uint32      _capacity   =   0;
        /// <summary>
        /// 参数项列表
        /// </summary>
        SchemaParams    _params;
        /// <summary>
        /// schema 是否可用:必须声明了步长与至少一个参数项
        /// </summary>
        /// <returns>true 表示可用于建立参数表</returns>
        bool        valid() const
        {
            return  _stride > 0 && !_params.empty();
        }
    };
}
