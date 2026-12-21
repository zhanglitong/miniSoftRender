#pragma     once

#include    "RSObject.h"
#include    "FEGraphicEnums.h"

namespace   FE
{
    class   FEDSet;
    using   DSet    =   SharedPtr<FEDSet>;

    /// <summary>
    /// 描述符集布局项,描述单个 binding 的类型、数量与绑定阶段
    /// </summary>
    struct  FE_API FEDSetBinding
    {
        /// <summary>
        /// 描述符集编号(shader 中的 set = N)
        /// </summary>
        uint16_t        _set            =   0;
        /// <summary>
        /// 绑定位置(shader 中的 binding = N)
        /// </summary>
        uint16_t        _binding;
        /// <summary>
        /// 描述符数量
        /// </summary>
        uint16_t        _descriptorCount;
        /// <summary>
        /// 描述UBO大小
        /// </summary>
        uint32_t        _size;
        /// <summary>
        /// 类型
        /// </summary>
        FEDescType      _descriptorType;
        /// <summary>
        /// 可见的着色器阶段标志
        /// </summary>
        ShaderTypes     _stageFlags;
        /// <summary>
        /// 实例名称
        /// </summary>
        String          _name;
        /// <summary>
        /// 类型名称,唯一标识,材质中使用它建立对应关系
        /// </summary>
        String          _typeName;
    };
    /// <summary>
    /// 描述符集布局项列表
    /// </summary>
    using   FEDSetBindings  =   std::vector<FEDSetBinding>;
    /// <summary>
    /// 描述符集布局抽象基类
    /// </summary>
    class   FE_API FEDSetLayout :public RSObject
    {
    public:
        /// <summary>
        /// 描述符集布局创建参数
        /// </summary>
        struct  CreateInfo
        {
            uint32_t        _setNumber     =   0;   ///< 描述符集编号
            FEDSetBindings  _bindings;              ///< 布局项列表
            /// <summary>
            /// 使用 push descriptor 布局:该 set 不分配描述符集,
            /// 由命令缓冲在绘制前用 vkCmdPushDescriptorSetKHR 直接推送
            /// </summary>
            bool            _pushDescriptor =   false;
            /// <summary>
            /// 该 set 承载 descriptor index(bindless)资源:
            /// 布局按"更新后绑定"创建,允许材质运行期改写数组中的单个槽位。
            /// 管线布局反射出的同 set 布局必须带同样标记,否则两者不兼容
            /// </summary>
            bool            _descriptorIndexing    =   false;
        };
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEDSetLayout(FEContext& ctx)
            :RSObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源布局对象</param>
        FEDSetLayout(const FEDSetLayout& other)
            :RSObject(other)
        {
        }
        /// <summary>
        /// 获取布局创建参数
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const   auto&   cInfo() const
        {
            return  _cInfo;
        }
        /// <summary>
        /// 创建描述符集布局
        /// </summary>
        /// <param name="info">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool    create(const CreateInfo& info)  =   0;

        /// <summary>
        /// 创建描述符集实例
        /// </summary>
        /// <returns>描述符集指针</returns>
        virtual DSet    createDSet()    =   0;
    protected:
        CreateInfo  _cInfo;     ///< 布局创建参数
    };

    /// <summary>
    /// 描述符集布局智能指针别名
    /// </summary>
    using   DSetLayout  =   SharedPtr<FEDSetLayout>;
    /// <summary>
    /// 描述符集布局指针列表
    /// </summary>
    using   DSetLayouts =   std::vector<DSetLayout>;
}
