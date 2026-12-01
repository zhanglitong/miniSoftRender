#pragma     once
#include    "FEMath.hpp"

namespace   FE
{
    /// <summary>
    /// 键值映射容器:在上层 map 之上封装 add/remove/query 等常用操作,
    /// key 不存在与插入失败用布尔返回值区分
    /// </summary>
    /// <typeparam name="TKey">键类型</typeparam>
    /// <typeparam name="TValue">值类型</typeparam>
    /// <typeparam name="TTree">底层容器类型,默认 std::map</typeparam>
    template<typename TKey,typename TValue,typename TTree = std::map<TKey,TValue>>
    class   FEKeyValues
    {
    public:
        using   KeyValueMap =   TTree;
    public:
        /// <summary>
        /// 构造空映射
        /// </summary>
        FEKeyValues()
        {}
        /// <summary>
        /// 添加，如果存在返回false
        /// </summary>
        /// <param name="key">键</param>
        /// <param name="value">要存入的值</param>
        /// <returns>true 表示插入成功,false 表示键已存在</returns>
        inline  bool    add(const TKey& key,const TValue& value)
        {
            auto    itr =   _valueMap.find(key);
            if (itr != _valueMap.end())
                return  false;
            else
                _valueMap[key]  =   value;
            return  true;
        }
        /// <summary>
        /// 移除,如果不存在,返回false
        /// </summary>
        /// <param name="key">要移除的键</param>
        /// <returns>true 表示移除成功,false 表示键不存在</returns>
        inline  bool    remove(const TKey& key)
        {
            auto    itr =   _valueMap.find(key);
            if (itr == _valueMap.end())
                return  false;
            else
                _valueMap.erase(itr);
            return  true;
        }
        /// <summary>
        /// 是否存在
        /// </summary>
        /// <param name="key">要查询的键</param>
        /// <returns>指向对应值的指针;键不存在时返回 nullptr</returns>
        inline  TValue* isExist(const TKey& key)
        {
            auto    itr =   _valueMap.find(key);
            if (itr == _valueMap.end())
                return  nullptr;
            else
                return  &itr->second;
        }
        /// <summary>
        /// 是否存在(只读版本)
        /// </summary>
        /// <param name="key">要查询的键</param>
        /// <returns>指向对应值的常量指针;键不存在时返回 nullptr</returns>
        const   TValue* isExist(const TKey& key) const
        {
            auto    itr =   _valueMap.find(key);
            if (itr == _valueMap.end())
                return  nullptr;
            else
                return  &itr->second;
        }
        /// <summary>
        /// 查询
        /// </summary>
        /// <param name="key">要查询的键</param>
        /// <param name="value">输出参数,命中时写入对应的值</param>
        /// <returns>true 表示键存在并已取回值,false 表示键不存在</returns>
        inline  bool    query(const TKey& key,TValue& value)
        {
            auto    itr =   _valueMap.find(key);
            if (itr == _valueMap.end())
                return  false;
            else
                value   =   itr->second;
            return  true;
        }
        /// <summary>
        /// 如果存在返回,不存在创建
        /// </summary>
        /// <param name="key">键</param>
        /// <returns>对应值的引用;键不存在时先默认构造再返回</returns>
        inline  TValue& queryOrCreate(const TKey& key)
        {
            return  _valueMap[key];
        }
        /// <summary>
        /// 清除
        /// </summary>
        inline  void    clear()
        {
            _valueMap.clear();
        }
        /// <summary>
        /// 获取底层容器(只读)
        /// </summary>
        /// <returns>底层 map 的常量引用</returns>
        const   auto&   data() const
        {
            return  _valueMap;
        }
        /// <summary>
        /// 获取底层容器(可修改)
        /// </summary>
        /// <returns>底层 map 的可写引用</returns>
        inline  auto&   data()
        {
            return  _valueMap;
        }
    protected:
        /// <summary>
        /// 底层键值容器
        /// </summary>
        KeyValueMap   _valueMap;
    };
}
