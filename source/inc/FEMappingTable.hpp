#pragma     once

#include    <array>
#include    <unordered_map>
#include    "FEObject.h"
#include    "FEUuid.hpp"

namespace   FE
{
    /// <summary>
    /// 类 ID 映射表:把任意可哈希类型 T 映射为紧凑的索引(size_t),
    /// 避免每个对象都直接存储 16 字节的 classId,降低磁盘与内存开销。
    /// 写入过程:add 收集数据后调用 buidIndex 建立索引;
    /// 读取过程:indexOf 用索引快速定位,再 get 取出数据
    /// </summary>
    /// <typeparam name="T">可比较、可哈希的键类型(通常为 FEUuid)</typeparam>
    template<typename T>
    class   FEMappingTable :public FEObject
    {
    protected:
        /// <summary>
        /// 原始数据容器,按加入顺序保存所有元素,索引即下标
        /// </summary>
        std::vector<T>                  _data;
        /// <summary>
        /// 主要用作查询的哈希索引,由 buidIndex 构建;
        /// 频繁插入删除后索引会失效,需重新构建
        /// </summary>
        std::unordered_map<T,size_t>    _index;
    public:
        /// <summary>
        /// 构造映射表,可预分配数据容量
        /// </summary>
        /// <param name="reserve">预留的元素数量,0 表示不预分配</param>
        FEMappingTable(size_t reserve = 0)
        {
            if (reserve != 0)
                _data.reserve(reserve);
        }
        /// <summary>
        /// 根据当前 _data 重建哈希索引。建议在加入全部元素后调用一次;
        /// 典型场景:FEMappingTable&lt;FEUuid&gt; idMap; idMap.add(uuid); ...;
        /// idMap.buidIndex(); idMap.indexOf(uuid) 返回其索引
        /// </summary>
        void    buidIndex()
        {
            for (size_t i = 0; i < _data.size(); i++)
            {
                _index[_data[i]]    =   i;
            }
        }
        /// <summary>
        /// 根据值查询其索引
        /// </summary>
        /// <param name="val">待查询的值</param>
        /// <returns>元素索引,不存在时返回 size_t(-1)</returns>
        size_t  indexOf(const T& val) const
        {
            auto    itr =   _index.find(val);
            if (itr == _index.end())
                return  size_t(-1);
            else
                return  itr->second;
        }
        /// <summary>
        /// 添加数据到系统,返回其索引;已存在则直接返回原有索引
        /// </summary>
        /// <param name="val">待添加的值</param>
        /// <returns>该值在表中的索引</returns>
        size_t  add(const T& val)
        {
            auto    itr     =   std::find(_data.begin(),_data.end(),val);
            if (itr != _data.end())
                return  std::distance(itr,_data.begin());
            auto    size    =   _data.size();
            _data.emplace_back(val);
            return  size;
        }
        /// <summary>
        /// 按下标获取数据
        /// </summary>
        /// <param name="index">元素索引</param>
        /// <param name="data">输出参数,成功时写入取出的数据</param>
        /// <returns>true 表示索引有效并已取出</returns>
        bool    get(size_t index,T& data)
        {
            if (index < _data.size())
            {
                data  = _data[index];
                return  true;
            }
            return  false;
        }
    };
}
