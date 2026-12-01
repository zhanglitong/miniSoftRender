#pragma     once

#include    "RSObject.h"
#include    "FEDSetLayout.h"
#include    "FEGraphicEnums.h"

namespace   FE
{
    class   FEDSetPool;
    using   DSetPool    =   SharedPtr<FEDSetPool>;

    /// <summary>
    /// 单个描述符绑定点信息
    /// </summary>
    struct  FE_API  Binding
    {
        uint16_t    _binding    =   0;                      ///< 绑定位置(shader 中的 binding = N)
        uint64s     _offsets    =   {};                     ///< 动态偏移列表
        uint64s     _ranges     =   {};                     ///< 数据区间列表
        FEDescType  _type       =   DT_UNIFORM_BUFFER;      ///< 描述符类型
        String      _name;                                  ///< 实例名称
        String      _typeName;                              ///< 类型名称,唯一标识
        Objects     _objects;                               ///< 绑定的对象列表
    };

    /// <summary>
    /// 描述符绑定点列表
    /// </summary>
    using   Bindings    =   std::vector<Binding>;
    /// <summary>
    /// 描述符集抽象基类,持有若干绑定点并与布局/池关联
    /// </summary>
    class   FE_API  FEDSet :public RSObject
    {
    public:
        /// <summary>
        /// 描述符集创建参数
        /// </summary>
        struct  CreateInfo
        {
            DSetLayout  _layout;        ///< 关联的描述符集布局
            DSetPool    _pool;          ///< 分配该描述符集的池
            Bindings    _binds;         ///< 绑定点列表
            uint        _set    =   0;  ///< 描述符集编号
        };
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEDSet(FEContext& ctx)
            :RSObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源描述符集</param>
        FEDSet(const FEDSet& other)
            :RSObject(other)
        {
            _cInfo  =   other._cInfo;
        }
        /// <summary>
        /// 获取创建信息
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const   auto&   cInfo() const
        {
            return  _cInfo;
        }
        /// <summary>
        /// 创建描述符集
        /// </summary>
        /// <param name="info">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool        create(const CreateInfo& info)  =   0;
        /// <summary>
        /// 把绑定点变更提交到 GPU
        /// </summary>
        /// <returns>是否更新成功</returns>
        virtual bool        update()    =   0;
        /// <summary>
        /// 查询 Binding
        /// </summary>
        /// <param name="binding">绑定位置</param>
        /// <returns>绑定点指针,未找到返回空</returns>
        inline  Binding*    queryBindings(uint16 binding)
        {
            for (auto& var: _cInfo._binds)
            {
                if (var._binding != binding)
                    continue;
                else
                    return  &var;
            }
            return  nullptr;
        }
        /// <summary>
        /// 关联对象
        /// </summary>
        /// <param name="binding">绑定位置</param>
        /// <param name="objects">待绑定的对象列表</param>
        /// <param name="ranges">数据区间列表</param>
        /// <param name="offsets">动态偏移列表</param>
        /// <returns>是否设置成功</returns>
        inline  bool        setBinding(uint16 binding,const Objects& objects,const uint64s& ranges = {},const uint64s& offsets = {})
        {
            Binding*    pBind   =   queryBindings(binding);
            if (pBind == nullptr)
                return  false;

            pBind->_objects =   objects;
            pBind->_offsets =   offsets;
            pBind->_ranges  =   ranges;
            _dirty  =   true;
            return  true;
        }
    protected:
        CreateInfo  _cInfo;             ///< 描述符集创建参数
        bool        _dirty  =   false;  ///< 绑定点是否已变更待提交
    };


    /// <summary>
    /// 描述符集智能指针别名
    /// </summary>
    using  DSet     =   SharedPtr<FEDSet>;
    /// <summary>
    /// 描述符集指针列表
    /// </summary>
    using  DSets    =   std::vector<DSet>;
}
