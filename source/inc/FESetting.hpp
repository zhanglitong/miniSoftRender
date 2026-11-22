#pragma     once
#include    <cassert>
#include    <cstdint>
#include    <cstring>
#include    <filesystem>
#include    <functional>
#include    <memory>
#include    <string>
#include    <type_traits>
#include    <utility>
#include    <variant>
#include    <vector>
#include    "FEDefine.h"
#include    "FEDelegate.hpp"
#include    "FEMath.hpp"

namespace   FE
{
    /// <summary>
    /// 配置值来源层:数值越大优先级越高,App 为唯一写回层
    /// </summary>
    enum    class   SettingLayer : uint8
    {
        None        =   0,
        Builtin     =   1,
        System      =   2,
        App         =   3,
    };
    /// <summary>
    /// 分层配置容器:每个节点持有一个 variant 值、若干子节点。
    /// 值的类型在首次写入时确定,之后不允许改变(反序列化除外)。
    /// </summary>
    class   FE_API  FESetting
    {
    public:
        class   Item;
        /// <summary>
        /// 下拉列表值:options 为候选文本,index 为当前选中下标(-1 表示未选中)
        /// </summary>
        struct  Combo
        {
            Strings     _options;
            int32       _index  =   -1;
            bool    operator==(const Combo& rhs) const
            {
                return  _index == rhs._index && _options == rhs._options;
            }
        };
        using   Value   =   std::variant<std::monostate
                                        , bool,  int32_t, uint32_t, int64_t, uint64_t, float, double
                                        , int2,   int3,   int4
                                        , uint2,  uint3,  uint4
                                        , float2, float3, float4
                                        , real2,  real3,  real4
                                        , std::string
                                        , Combo>;
        /// <summary>
        /// 值变更通知:第一个参数是当前 item,第二个是旧值;为 nullptr 表示首次设置
        /// 注册方式:bind(key,fn)、bind({对象,&Class::方法}) 或 changes() += {对象,&Class::方法}
        /// </summary>
        using   NotifyChange    =   std::function<void(const Item& ,   const Value*)>;
        using   NotifyChanges   =   FETMultiDelegate<void(const Item& ,const Value*)>;
        using   NotifyArg       =   FEDelegateArg<void(const Item& ,   const Value*)>;
        class   Item
        {
        public:
            using   ItemPtr     =   std::shared_ptr<Item>;
            using   ItemPtrs    =   std::vector<ItemPtr>;
        public:
            Item(const char* name)
                :   _name(name ? name : "")
            {
            }
            Item(const Item&)               =   delete;
            Item&   operator=(const Item&)  =   delete;
            /// <summary>
            /// 添加通知,按 key 覆盖已有绑定
            /// </summary>
            inline  Item&   bind(const void* key,const NotifyChange& notify)
            {
                if (notify && key)
                {
                    auto    obj =   const_cast<void*>(key);
                    _notifys    -=  obj;
                    _notifys    +=  NotifyArg(obj,notify);
                }
                return  *this;
            }
            /// <summary>
            /// 添加通知,支持 {对象,&Class::方法}、lambda、自由函数
            /// </summary>
            inline  Item&   bind(NotifyArg arg)
            {
                if (arg.fn)
                {
                    if (arg.obj)
                        _notifys    -=  arg.obj;
                    _notifys    +=  std::move(arg);
                }
                return  *this;
            }
            /// <summary>
            /// 移除指定对象的所有通知
            /// </summary>
            inline  Item&   unbind(const void* key)
            {
                if (key)
                    _notifys    -=  const_cast<void*>(key);
                return  *this;
            }
            /// <summary>
            /// 清除全部通知
            /// </summary>
            inline  void    clearNotify()
            {
                _notifys.clear();
            }
            /// <summary>
            /// 直接访问多播通知,支持 += {对象,&Class::方法}、-= 对象
            /// </summary>
            inline  auto&   changes()
            {
                return  _notifys;
            }
            inline  auto&   changes() const
            {
                return  _notifys;
            }
            /// <summary>
            /// 获取子节点,不存在则新建;支持 "a/b/c" 层级写法,等价于 get("a").get("b").get("c")
            /// 中间层按需创建,defaultValue 只作用于最后一级节点
            /// </summary>
            inline  Item&   get(const char* name,const Value& defaultValue = Value())
            {
                const   char*   sep =   name != nullptr ? std::strchr(name,'/') : nullptr;
                if (sep != nullptr)
                {
                    /// 跳过前导分隔符,如 "/a" 等同 "a"
                    if (sep == name)
                    {
                        if (sep[1] == '\0')
                            return  *this;
                        return  get(sep + 1,defaultValue);
                    }
                    String  head(name,size_t(sep - name));
                    Item&   parent  =   get(head.c_str());
                    /// 忽略尾随分隔符,如 "a/" 等同 "a"
                    if (sep[1] == '\0')
                        return  parent;
                    return  parent.get(sep + 1,defaultValue);
                }
                auto    item    =   find(name);
                if (item == nullptr)
                {
                    auto    child   =   std::make_shared<Item>(name);
                    /// 默认值不是 monostate 时写入新节点,等价于 get(...).setIfUnset(...)
                    if (!std::holds_alternative<std::monostate>(defaultValue))
                        child->_value   =   defaultValue;
                    _childs.emplace_back(child);
                    return  *child;
                }
                return  *item;
            }
            /// <summary>
            /// 查询子节点,不存在返回 nullptr(不会创建)
            /// 返回的指针在父节点销毁或 remove 之前有效
            /// </summary>
            inline  auto    find(const char* name)
            {
                if (name == nullptr)
                    return  (Item*)nullptr;
                for (auto& var : _childs)
                {
                    if (var->_name == name)
                        return  var.get();
                }
                return  (Item*)nullptr;
            }
            const   Item*   find(const char* name) const
            {
                if (name == nullptr)
                    return  nullptr;
                for (auto& var : _childs)
                {
                    if (var->_name == name)
                        return  var.get();
                }
                return  nullptr;
            }
            /// <summary>
            /// 是否存在指定子节点
            /// </summary>
            inline  bool    has(const char* name) const
            {
                return  find(name) != nullptr;
            }
            /// <summary>
            /// 删除子节点(通知随节点一起销毁)
            /// </summary>
            inline  bool    remove(const char* name)
            {
                if (name == nullptr)
                    return  false;
                for (auto itr = _childs.begin(); itr != _childs.end(); ++itr)
                {
                    if ((*itr)->_name == name)
                    {
                        _childs.erase(itr);
                        return  true;
                    }
                }
                return  false;
            }
            /// <summary>
            /// 清空所有子节点
            /// </summary>
            inline  void    clear()
            {
                _childs.clear();
            }
            inline  size_t  size() const
            {
                return  _childs.size();
            }
            inline  auto&   name() const
            {
                return  _name;
            }
            /// <summary>
            /// 原始值(用于序列化)
            /// </summary>
            inline  auto&   raw() const
            {
                return  _value;
            }
            /// <summary>
            /// 当前值来自哪一层配置
            /// </summary>
            SettingLayer    source() const
            {
                return  _source;
            }
            /// <summary>
            /// 代码注册默认值(Builtin):仅在未设置或仍为 Builtin 时写入
            /// </summary>
            inline  Item&   setDefault(const Value& def)
            {
                if (std::holds_alternative<std::monostate>(def))
                    return  *this;
                if (_source == SettingLayer::None || _source == SettingLayer::Builtin)
                {
                    Value   old =   _value;
                    _value      =   def;
                    _source     =   SettingLayer::Builtin;
                    if (!std::holds_alternative<std::monostate>(old))
                        fire(&old);
                }
                return  *this;
            }
            /// <summary>
            /// 反序列化前调用:App 层首次覆盖低层值时,先保存被覆盖的值与来源
            /// </summary>
            inline  void    beginLoad(SettingLayer layer)
            {
                if (layer == SettingLayer::App
                    && _source != SettingLayer::None
                    && _source < SettingLayer::App)
                {
                    _baseValue  =   _value;
                    _baseSource =   _source;
                }
            }
            /// <summary>
            /// 反序列化成功后调用:标记值的来源层
            /// </summary>
            inline  void    endLoad(SettingLayer layer)
            {
                if (layer > _source)
                    _source =   layer;
            }
            /// <summary>
            /// 反序列化失败时调用:丢弃 beginLoad 保存的回退值
            /// </summary>
            inline  void    cancelLoad()
            {
                _baseValue  =   Value();
                _baseSource =   SettingLayer::None;
            }
            /// <summary>
            /// 记录低层默认值:已有更高层值时,供 reset 回退到该值
            /// </summary>
            inline  void    setBase(const Value& val,SettingLayer layer)
            {
                if (layer >= SettingLayer::App || std::holds_alternative<std::monostate>(val))
                    return;
                _baseValue  =   val;
                _baseSource =   layer;
            }
            /// <summary>
            /// 恢复为低层默认值:存在被覆盖的值时还原并返回 true
            /// </summary>
            inline  bool    reset()
            {
                if (std::holds_alternative<std::monostate>(_baseValue))
                    return  false;
                Value   old =   _value;
                _value      =   _baseValue;
                _source     =   _baseSource;
                _baseValue  =   Value();
                _baseSource =   SettingLayer::None;
                fire(&old);
                return  true;
            }
            
            /// <summary>
            /// 只读访问第 index 个子节点,越界返回 nullptr
            /// </summary>
           const   Item*    childAt(size_t index) const
            {
                return  index < _childs.size() ? _childs[index].get() : nullptr;
            }
            /// <summary>
            /// 只读获取值,未设置或类型不符返回 nullptr,无副作用
            /// </summary>
            template<class TVal>
            const   TVal*    valuePtr() const
            {
                static_assert(!std::is_same_v<TVal, const char*> && !std::is_same_v<TVal, char*>, "字符串请使用 String");
                return  std::get_if<TVal>(&_value);
            }
            /// <summary>
            /// 只读获取值,未设置或类型不符返回默认值
            /// </summary>
            template<class TVal>
            inline  TVal    value(const TVal& def = TVal()) const
            {
                static_assert(!std::is_same_v<TVal, const char*> && !std::is_same_v<TVal, char*>, "字符串请使用 String");
                auto    pVal    =   std::get_if<TVal>(&_value);
                return  pVal    ?   *pVal   :   def;
            }
            /// <summary>
            /// 设置值,类型在首次写入时确定;之后类型不符仅 Debug 断言,Release 忽略本次写入
            /// </summary>
            template<class TVal>
            inline  Item&   set(const TVal& val)
            {
                static_assert(!std::is_array_v<TVal>
                            && !std::is_same_v<TVal, const char*> && !std::is_same_v<TVal, char*>
                            , "字符串请使用 set(const char*) 或 set(const String&)");
                /// 说明还没有初始化
                if (std::holds_alternative<std::monostate>(_value))
                {
                    _value  =   val;
                    markAppSource();
                    fire(nullptr);
                    return  *this;
                }
                auto    pOld    =   std::get_if<TVal>(&_value);
                if (pOld == nullptr)
                {
                    assert(false && "FESetting: value type mismatch");
                    return  *this;
                }
                if (sameValue(*pOld,val))
                    return  *this;
                /// 运行期赋值视为应用层修改,退出时随差异一起落盘
                markAppSource();
                /// 没有监听者时不需要保存旧值
                if (_notifys.size() == 0)
                {
                    *pOld   =   val;
                    return  *this;
                }
                Value   old     =   _value;
                        *pOld   =   val;
                fire(&old);
                return  *this;
            }
            /// <summary>
            /// 字符串重载,避免 const char* 被 variant 解释成 bool
            /// </summary>
            inline  Item&   set(const char* val)
            {
                return  set(String(val ? val : ""));
            }
            /// <summary>
            /// 反序列化专用:直接覆盖值,允许改变已有类型(跳过 set 的类型锁定)
            /// </summary>
            template<class TVal>
            inline  Item&   setUnchecked(const TVal& val)
            {
                _value  =   val;
                return  *this;
            }
            /// <summary>
            /// 未初始化时写入默认值,已初始化则保持原值
            /// </summary>
            template<class TVal>
            inline  Item&   setIfUnset(const TVal& def)
            {
                if (std::holds_alternative<std::monostate>(_value))
                    return  set(def);
                if (!std::holds_alternative<TVal>(_value))
                    assert(false && "FESetting: value type mismatch");
                return  *this;
            }
            inline  Item&   setIfUnset(const char* def)
            {
                return  setIfUnset(String(def ? def : ""));
            }
        protected:
            /// <summary>
            /// 触发通知:先拷贝通知表,允许回调中 bind/unbind;同一 Item 的重入 set 通知会被丢弃
            /// </summary>
            inline  void    fire(const Value* old) const
            {
                if (_notifying || _notifys.size() == 0)
                    return;
                _notifying  =   true;
                NotifyChanges   notifys =   _notifys;
                notifys(*this,old);
                _notifying  =   false;
            }
            /// <summary>
            /// 值等价判断:可平凡复制类型按字节比较,避免浮点 NaN 永不相等、-0.0 与 0.0 被误判相等
            /// </summary>
            template<class TVal>
            static  bool    sameValue(const TVal& lhs,const TVal& rhs)
            {
                if constexpr (std::is_trivially_copyable_v<TVal>)
                    return  std::memcmp(&lhs,&rhs,sizeof(TVal)) == 0;
                else
                    return  lhs == rhs;
            }
            /// <summary>
            /// 标记为应用层写入:首次覆盖低层值时保存回退值,供 reset 恢复
            /// </summary>
            inline  void    markAppSource()
            {
                if (_source >= SettingLayer::App)
                    return;
                if (_source != SettingLayer::None)
                {
                    _baseValue  =   _value;
                    _baseSource =   _source;
                }
                _source =   SettingLayer::App;
            }
            mutable bool    _notifying  =   false;
            Value           _value;
            SettingLayer    _source     =   SettingLayer::None;
            SettingLayer    _baseSource =   SettingLayer::None;
            Value           _baseValue;
            String          _name;
            ItemPtrs        _childs;
            NotifyChanges   _notifys;
        };
        using   ItemPtr     =   std::shared_ptr<Item>;
        using   ItemPtrs    =   std::vector<ItemPtr>;
    public:
        FESetting()
        {
            _root   =   std::make_shared<Item>("");
        }
        FESetting(const FESetting&)             =   delete;
        FESetting&  operator=(const FESetting&) =   delete;
        /// <summary>
        /// 获取根下的节点,支持 "scene/camera" 层级写法,不存在则新建
        /// </summary>
        inline  Item&   get(const char* name,const Value& defaultValue = Value())
        {
            return  _root->get(name,defaultValue);
        }
        /// <summary>
        /// 根节点(供通用遍历/属性面板等适配器使用)
        /// </summary>
        inline  auto    root()
        {
            return  _root.get();
        }
        const   Item*   root() const
        {
            return  _root.get();
        }
        inline  Item*   find(const char* name)
        {
            return  _root->find(name);
        }
        const   Item*   find(const char* name) const
        {
            return  _root->find(name);
        }
        inline  bool    has(const char* name) const
        {
            return  _root->has(name);
        }
        inline  bool    remove(const char* name)
        {
            return  _root->remove(name);
        }
        inline  void    clear()
        {
            _root->clear();
        }
        /// <summary>
        /// 代码注册默认值(Builtin 层),重复注册安全
        /// </summary>
        inline  Item&   registerDefault(const char* name,const Value& defaultValue)
        {
            Item&   item    =   get(name);
            item.setDefault(defaultValue);
            return  item;
        }
        /// <summary>
        /// 保存为 XML 文件:默认只导出 App 层差异
        /// </summary>
        bool    save(const std::filesystem::path& path) const;
        /// <summary>
        /// 保存 source >= from 的项;from = None 时导出全部(调试用)
        /// </summary>
        bool    save(const std::filesystem::path& path,SettingLayer from) const;
        /// <summary>
        /// 从 XML 文件加载,已存在的节点保留,值按层覆盖(高层优先)
        /// </summary>
        bool    load(const std::filesystem::path& path);
        /// <summary>
        /// 按指定层加载:高层的值覆盖低层,类型冲突的键被忽略
        /// </summary>
        bool    load(const std::filesystem::path& path,SettingLayer layer);
        /// <summary>
        /// 恢复默认:被 App 覆盖的键还原低层值,App 独有的键被移除。
        /// 支持 "a/b/c" 层级写法
        /// </summary>
        bool    reset(const char* name);
    protected:
        ItemPtr     _root;
    };

    using   Setting  =   SharedPtr<FESetting>;
}
