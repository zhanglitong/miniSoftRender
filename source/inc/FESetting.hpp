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
        /// <summary>
        /// 未设置任何值
        /// </summary>
        None        =   0,
        /// <summary>
        /// 代码内置默认值
        /// </summary>
        Builtin     =   1,
        /// <summary>
        /// 系统级配置
        /// </summary>
        System      =   2,
        /// <summary>
        /// 应用层配置,唯一写回层
        /// </summary>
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
            /// <summary>
            /// 候选项文本列表
            /// </summary>
            Strings     _options;
            /// <summary>
            /// 当前选中下标,-1 表示未选中
            /// </summary>
            int32       _index  =   -1;
            /// <summary>
            /// 比较两个下拉值是否相同(候选项与选中下标都一致)
            /// </summary>
            /// <param name="rhs">另一个下拉值</param>
            /// <returns>相同返回 true</returns>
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
        /// <summary>
        /// 配置节点:持有一个 variant 值、低层回退值及若干子节点,并维护值变更通知
        /// </summary>
        class   Item
        {
        public:
            using   ItemPtr     =   std::shared_ptr<Item>;
            using   ItemPtrs    =   std::vector<ItemPtr>;
        public:
            /// <summary>
            /// 构造节点并设置名字
            /// </summary>
            /// <param name="name">节点名,nullptr 按空串处理</param>
            Item(const char* name)
                :   _name(name ? name : "")
            {
            }
            /// <summary>
            /// 禁止拷贝构造(节点由 shared_ptr 管理,不可复制)
            /// </summary>
            Item(const Item&)               =   delete;
            /// <summary>
            /// 禁止拷贝赋值
            /// </summary>
            Item&   operator=(const Item&)  =   delete;
            /// <summary>
            /// 添加通知,按 key 覆盖已有绑定
            /// </summary>
            /// <param name="key">绑定键(通常为对象地址),同键覆盖</param>
            /// <param name="notify">值变更回调</param>
            /// <returns>自身引用,支持链式调用</returns>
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
            /// <param name="arg">委托参数(对象+成员函数或可调用体)</param>
            /// <returns>自身引用,支持链式调用</returns>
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
            /// <param name="key">绑定键(通常为对象地址)</param>
            /// <returns>自身引用,支持链式调用</returns>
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
            /// <returns>通知表引用</returns>
            inline  auto&   changes()
            {
                return  _notifys;
            }
            /// <summary>
            /// 只读访问多播通知表
            /// </summary>
            /// <returns>通知表的常量引用</returns>
            inline  auto&   changes() const
            {
                return  _notifys;
            }
            /// <summary>
            /// 获取子节点,不存在则新建;支持 "a/b/c" 层级写法,等价于 get("a").get("b").get("c")
            /// 中间层按需创建,defaultValue 只作用于最后一级节点
            /// </summary>
            /// <param name="name">子节点路径,支持 "a/b/c" 层级写法</param>
            /// <param name="defaultValue">最后一级节点不存在时写入的默认值</param>
            /// <returns>对应子节点的引用</returns>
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
            /// <param name="name">子节点名</param>
            /// <returns>子节点指针,不存在为 nullptr</returns>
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
            /// <summary>
            /// 只读查询子节点,不存在返回 nullptr(不会创建)
            /// </summary>
            /// <param name="name">子节点名</param>
            /// <returns>子节点常量指针,不存在为 nullptr</returns>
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
            /// <param name="name">子节点名</param>
            /// <returns>存在返回 true</returns>
            inline  bool    has(const char* name) const
            {
                return  find(name) != nullptr;
            }
            /// <summary>
            /// 删除子节点(通知随节点一起销毁)
            /// </summary>
            /// <param name="name">要删除的子节点名</param>
            /// <returns>找到并删除返回 true</returns>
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
            /// <summary>
            /// 获取子节点数量
            /// </summary>
            /// <returns>子节点个数</returns>
            inline  size_t  size() const
            {
                return  _childs.size();
            }
            /// <summary>
            /// 获取节点名
            /// </summary>
            /// <returns>节点名(根节点为空串)</returns>
            inline  auto&   name() const
            {
                return  _name;
            }
            /// <summary>
            /// 原始值(用于序列化)
            /// </summary>
            /// <returns>值 variant 的引用</returns>
            inline  auto&   raw() const
            {
                return  _value;
            }
            /// <summary>
            /// 当前值来自哪一层配置
            /// </summary>
            /// <returns>值的来源层</returns>
            SettingLayer    source() const
            {
                return  _source;
            }
            /// <summary>
            /// 代码注册默认值(Builtin):仅在未设置或仍为 Builtin 时写入
            /// </summary>
            /// <param name="def">默认值,monostate 表示不写入</param>
            /// <returns>自身引用,支持链式调用</returns>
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
            /// <param name="layer">即将写入的配置层</param>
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
            /// <param name="layer">成功读取的配置层</param>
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
            /// <param name="val">低层默认值,monostate 表示忽略</param>
            /// <param name="layer">该默认值所属的配置层</param>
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
            /// <returns>确实发生了回退返回 true</returns>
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
            /// <param name="index">子节点下标</param>
            /// <returns>子节点常量指针,越界为 nullptr</returns>
            const   Item*    childAt(size_t index) const
            {
                return  index < _childs.size() ? _childs[index].get() : nullptr;
            }
            /// <summary>
            /// 只读获取值,未设置或类型不符返回 nullptr,无副作用
            /// </summary>
            /// <typeparam name="TVal">期望的值类型</typeparam>
            /// <returns>值的常量指针,未设置或类型不符为 nullptr</returns>
            template<class TVal>
            const   TVal*    valuePtr() const
            {
                static_assert(!std::is_same_v<TVal, const char*> && !std::is_same_v<TVal, char*>, "字符串请使用 String");
                return  std::get_if<TVal>(&_value);
            }
            /// <summary>
            /// 只读获取值,未设置或类型不符返回默认值
            /// </summary>
            /// <typeparam name="TVal">期望的值类型</typeparam>
            /// <param name="def">类型不符或未设置时返回的默认值</param>
            /// <returns>当前值或默认值</returns>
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
            /// <typeparam name="TVal">写入值类型(不含字符数组与 char*)</typeparam>
            /// <param name="val">新值</param>
            /// <returns>自身引用,支持链式调用</returns>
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
            /// <param name="val">字符串值,nullptr 按空串处理</param>
            /// <returns>自身引用,支持链式调用</returns>
            inline  Item&   set(const char* val)
            {
                return  set(String(val ? val : ""));
            }
            /// <summary>
            /// 反序列化专用:直接覆盖值,允许改变已有类型(跳过 set 的类型锁定)
            /// </summary>
            /// <typeparam name="TVal">写入值类型</typeparam>
            /// <param name="val">新值</param>
            /// <returns>自身引用,支持链式调用</returns>
            template<class TVal>
            inline  Item&   setUnchecked(const TVal& val)
            {
                _value  =   val;
                return  *this;
            }
            /// <summary>
            /// 未初始化时写入默认值,已初始化则保持原值
            /// </summary>
            /// <typeparam name="TVal">默认值类型</typeparam>
            /// <param name="def">未初始化时写入的默认值</param>
            /// <returns>自身引用,支持链式调用</returns>
            template<class TVal>
            inline  Item&   setIfUnset(const TVal& def)
            {
                if (std::holds_alternative<std::monostate>(_value))
                    return  set(def);
                if (!std::holds_alternative<TVal>(_value))
                    assert(false && "FESetting: value type mismatch");
                return  *this;
            }
            /// <summary>
            /// 字符串重载的未初始化写入,避免 const char* 被解释成 bool
            /// </summary>
            /// <param name="def">未初始化时写入的默认字符串,nullptr 按空串处理</param>
            /// <returns>自身引用,支持链式调用</returns>
            inline  Item&   setIfUnset(const char* def)
            {
                return  setIfUnset(String(def ? def : ""));
            }
        protected:
            /// <summary>
            /// 触发通知:先拷贝通知表,允许回调中 bind/unbind;同一 Item 的重入 set 通知会被丢弃
            /// </summary>
            /// <param name="old">变更前的旧值,nullptr 表示首次设置</param>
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
            /// <typeparam name="TVal">比较的值类型</typeparam>
            /// <param name="lhs">左值</param>
            /// <param name="rhs">右值</param>
            /// <returns>两者等价返回 true</returns>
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
            /// <summary>
            /// 是否正在派发通知,用于丢弃重入的 set 通知
            /// </summary>
            mutable bool    _notifying  =   false;
            /// <summary>
            /// 当前值
            /// </summary>
            Value           _value;
            /// <summary>
            /// 当前值的配置来源层
            /// </summary>
            SettingLayer    _source     =   SettingLayer::None;
            /// <summary>
            /// 被覆盖的低层值来源层
            /// </summary>
            SettingLayer    _baseSource =   SettingLayer::None;
            /// <summary>
            /// 被 App 层覆盖时保存的低层回退值
            /// </summary>
            Value           _baseValue;
            /// <summary>
            /// 节点名
            /// </summary>
            String          _name;
            /// <summary>
            /// 子节点列表
            /// </summary>
            ItemPtrs        _childs;
            /// <summary>
            /// 值变更通知表
            /// </summary>
            NotifyChanges   _notifys;
        };
        using   ItemPtr     =   std::shared_ptr<Item>;
        using   ItemPtrs    =   std::vector<ItemPtr>;
    public:
        /// <summary>
        /// 构造:创建一个空名字的根节点
        /// </summary>
        FESetting()
        {
            _root   =   std::make_shared<Item>("");
        }
        /// <summary>
        /// 禁止拷贝构造
        /// </summary>
        FESetting(const FESetting&)             =   delete;
        /// <summary>
        /// 禁止拷贝赋值
        /// </summary>
        FESetting&  operator=(const FESetting&) =   delete;
        /// <summary>
        /// 获取根下的节点,支持 "scene/camera" 层级写法,不存在则新建
        /// </summary>
        /// <param name="name">节点路径</param>
        /// <param name="defaultValue">新建节点时写入的默认值</param>
        /// <returns>对应节点的引用</returns>
        inline  Item&   get(const char* name,const Value& defaultValue = Value())
        {
            return  _root->get(name,defaultValue);
        }
        /// <summary>
        /// 根节点(供通用遍历/属性面板等适配器使用)
        /// </summary>
        /// <returns>根节点指针</returns>
        inline  auto    root()
        {
            return  _root.get();
        }
        /// <summary>
        /// 只读获取根节点
        /// </summary>
        /// <returns>根节点常量指针</returns>
        const   Item*   root() const
        {
            return  _root.get();
        }
        /// <summary>
        /// 查找子节点,不存在返回 nullptr
        /// </summary>
        /// <param name="name">节点名</param>
        /// <returns>节点指针,不存在为 nullptr</returns>
        inline  Item*   find(const char* name)
        {
            return  _root->find(name);
        }
        /// <summary>
        /// 只读查找子节点,不存在返回 nullptr
        /// </summary>
        /// <param name="name">节点名</param>
        /// <returns>节点常量指针,不存在为 nullptr</returns>
        const   Item*   find(const char* name) const
        {
            return  _root->find(name);
        }
        /// <summary>
        /// 是否存在指定子节点
        /// </summary>
        /// <param name="name">节点名</param>
        /// <returns>存在返回 true</returns>
        inline  bool    has(const char* name) const
        {
            return  _root->has(name);
        }
        /// <summary>
        /// 删除指定子节点
        /// </summary>
        /// <param name="name">节点名</param>
        /// <returns>找到并删除返回 true</returns>
        inline  bool    remove(const char* name)
        {
            return  _root->remove(name);
        }
        /// <summary>
        /// 清空所有子节点
        /// </summary>
        inline  void    clear()
        {
            _root->clear();
        }
        /// <summary>
        /// 代码注册默认值(Builtin 层),重复注册安全
        /// </summary>
        /// <param name="name">节点路径</param>
        /// <param name="defaultValue">Builtin 层默认值</param>
        /// <returns>注册后的节点引用</returns>
        inline  Item&   registerDefault(const char* name,const Value& defaultValue)
        {
            Item&   item    =   get(name);
            item.setDefault(defaultValue);
            return  item;
        }
        /// <summary>
        /// 保存为 XML 文件:默认只导出 App 层差异
        /// </summary>
        /// <param name="path">目标文件路径</param>
        /// <returns>保存成功返回 true</returns>
        bool    save(const std::filesystem::path& path) const;
        /// <summary>
        /// 保存 source >= from 的项;from = None 时导出全部(调试用)
        /// </summary>
        /// <param name="path">目标文件路径</param>
        /// <param name="from">导出项的最低来源层</param>
        /// <returns>保存成功返回 true</returns>
        bool    save(const std::filesystem::path& path,SettingLayer from) const;
        /// <summary>
        /// 从 XML 文件加载,已存在的节点保留,值按层覆盖(高层优先)
        /// </summary>
        /// <param name="path">源文件路径</param>
        /// <returns>加载成功返回 true</returns>
        bool    load(const std::filesystem::path& path);
        /// <summary>
        /// 按指定层加载:高层的值覆盖低层,类型冲突的键被忽略
        /// </summary>
        /// <param name="path">源文件路径</param>
        /// <param name="layer">本批数据所属的配置层</param>
        /// <returns>加载成功返回 true</returns>
        bool    load(const std::filesystem::path& path,SettingLayer layer);
        /// <summary>
        /// 恢复默认:被 App 覆盖的键还原低层值,App 独有的键被移除。
        /// 支持 "a/b/c" 层级写法
        /// </summary>
        /// <param name="name">要恢复的节点路径</param>
        /// <returns>确实发生还原返回 true</returns>
        bool    reset(const char* name);
    protected:
        /// <summary>
        /// 根节点
        /// </summary>
        ItemPtr     _root;
    };

    using   Setting  =   SharedPtr<FESetting>;
}
