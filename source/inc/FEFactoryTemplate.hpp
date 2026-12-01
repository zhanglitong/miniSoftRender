#pragma     once

#include    "FEFactory.hpp"

namespace   FE
{
    /// <summary>
    /// 模板工厂:按 FuncSort 维持有序对象列表,
    /// 提供去重添加、批量增删与清空,供各模块派生为具体对象工厂
    /// </summary>
    /// <typeparam name="TObject">工厂管理的对象类型</typeparam>
    /// <typeparam name="FuncSort">对象排序比较器(用于二分查找与去重)</typeparam>
    template<typename TObject, typename FuncSort>
    class   FEFactoryTemplate :public FEFactory
    {
    public:
        using   TObjects     =   std::vector<TObject>;
    public:
        /// <summary>
        /// 构造模板工厂,保存排序比较器
        /// </summary>
        /// <param name="ctx">所属上下文</param>
        /// <param name="func">对象排序比较器</param>
        FEFactoryTemplate(FEContext& ctx,FuncSort func)
            :FEFactory(ctx)
            ,_sortFunc(func)
        {}
        /// <summary>
        /// 拷贝构造,复制排序比较器与对象列表
        /// </summary>
        /// <param name="other">被拷贝的模板工厂</param>
        FEFactoryTemplate(const FEFactoryTemplate& other)
            :FEFactory(other)
            ,_sortFunc(other._sortFunc)
        {
            _objects    =   other._objects;
        }
        /// <summary>
        /// 获取对象列表
        /// </summary>
        /// <returns>按排序比较器排好序的对象列表</returns>
        const   auto&   objects() const
        {
            return  _objects;
        }
        /// <summary>
        /// 是否已经存在对象
        /// </summary>
        /// <param name="object">待查找的对象</param>
        /// <returns>true 表示列表中已有相等对象</returns>
        inline  bool    exists(const TObject& object) const
        {
            auto        itr =   std::lower_bound(_objects.begin(), _objects.end(), object,_sortFunc);
            if (itr != _objects.end() && *itr == object)
                return  true;
            else
                return  false;
        }
        /// <summary>
        /// 是否包含指定对象,等价于 exists
        /// </summary>
        /// <param name="object">待查找的对象</param>
        /// <returns>true 表示列表中已有相等对象</returns>
        inline  bool    contains(const TObject& object) const
        {
            return  exists(object);
        }
        /// <summary>
        /// 添加对象,返回0,已经存在,返回1,添加成功
        /// </summary>
        /// <param name="object">待添加的对象</param>
        /// <returns>0 表示已存在,1 表示添加成功</returns>
        virtual size_t  addObject(const TObject& object)
        {
            auto    itr     =   std::lower_bound(_objects.begin(), _objects.end(), object,_sortFunc);
            if (itr != _objects.end() && *itr == object)
                return  0;
            _objects.insert(itr, object);
            flags().addFlag(FLAG_ADD_OBJECT);
            onAddObjects();

            return  1;
        }
        /// <summary>
        /// 批量添加对象返回增加的个数
        /// </summary>
        /// <param name="objects">待添加的对象列表</param>
        /// <returns>实际新增的对象个数(已存在的被去重)</returns>
        virtual size_t  addObjects(const TObjects& objects)
        {
            /// 数据先插入到末尾
            auto    nOld    =   _objects.size();
            _objects.insert(_objects.end(),objects.begin(),objects.end());
            /// 排序
            std::sort(_objects.begin(),_objects.end());
            /// unique 会把重复的放到后面
            auto    newEnd  =   std::unique(_objects.begin(),_objects.end());
            /// 删除重复的
            _objects.erase(newEnd, _objects.end());
            auto    result  =   _objects.size() - nOld;
            if (result != 0)
            {
                flags().addFlag(FLAG_ADD_OBJECT);
                onAddObjects();
            }
            return  result;
        }
        /// <summary>
        /// 移除单个对象
        /// </summary>
        /// <param name="object">待移除的对象</param>
        /// <returns>1 表示移除成功,0 表示对象不存在</returns>
        virtual size_t  removeObject(const TObject& object)
        {
            return  removeObjectImpl(object);
        }
        /// <summary>
        /// 先复制一份,排序使用
        /// </summary>
        /// <param name="objects">待移除的对象列表</param>
        /// <returns>实际移除的对象个数</returns>
        virtual size_t  removeObjects(const TObjects& objects)
        {
            /// 先复制一份,排序使用,主要考虑性能问题
            TObjects    deletes     =   objects;
            return  removeObjectsImpl(std::move(deletes));
        }
        /// <summary>
        /// 不复制，函数会改deletes 数据顺序,但性能更好
        /// </summary>
        /// <param name="deletes">待移除的对象列表(会被排序,顺序被改变)</param>
        /// <returns>实际移除的对象个数</returns>
        virtual size_t  removeObjects(TObjects& deletes)
        {
            return  removeObjectsImpl(std::move(deletes));
        }
        /// <summary>
        /// 支持右值
        /// </summary>
        /// <param name="deletes">待移除的对象列表(右值,直接接管)</param>
        /// <returns>实际移除的对象个数</returns>
        virtual size_t  removeObjects(TObjects&& deletes)
        {
            return  removeObjectsImpl(std::move(deletes));
        }
        /// <summary>
        /// 清空所有数据
        /// </summary>
        virtual void    clearObjects()
        {
            if (!_objects.empty())
            {
                _objects.clear();
                flags().addFlag(FLAG_REMOVE_OBJECT);
                onRemoveObjects();
            }
        }
    protected:
        /// <summary>
        /// 子类可以重写，添加对象的回调函数
        /// </summary>
        virtual void    onAddObjects()
        {}
        /// <summary>
        /// 子类可以重写,移除对象后的回调函数
        /// </summary>
        virtual void    onRemoveObjects()
        {}
    protected:
        /// <summary>
        /// 移除单个对象的具体实现,二分查找命中后删除
        /// </summary>
        /// <param name="needDelete">待移除的对象</param>
        /// <returns>1 表示移除成功,0 表示对象不存在</returns>
        inline  size_t  removeObjectImpl(const TObject& needDelete)
        {
            auto    itr     =   std::lower_bound(_objects.begin(), _objects.end(), needDelete,_sortFunc);
            if (itr == _objects.end()  || *itr != needDelete)
                return  0;
            _objects.erase(itr);
            flags().addFlag(FLAG_REMOVE_OBJECT);
            onRemoveObjects();
            return  1;
        }
        /// <summary>
        /// removeObjects的具体实现函数
        /// </summary>
        /// <param name="deletes">待移除的对象列表(会先排序后被查找)</param>
        /// <returns>实际移除的对象个数</returns>
        inline  size_t  removeObjectsImpl(TObjects&& deletes)
        {
            size_t  nOld    =   _objects.size();
            /// 先排序，后续查找速度快
            std::sort(deletes.begin(),deletes.end());
            /// 删除逻辑：如果当前值在 deletes 里能找到，就删除(返回 true)
            auto    newEnd  =   std::remove_if(_objects.begin(), _objects.end(), [&](const TObject& object)
            {
                return  std::binary_search(deletes.begin(), deletes.end(), object);
            });
            _objects.erase(newEnd, _objects.end());
            auto    result  =   _objects.size() - nOld;
            if (result != 0)
            {
                onRemoveObjects();
                flags().addFlag(FLAG_REMOVE_OBJECT);
            }
            return  result;
        }
    protected:
        /// <summary>
        /// 对象排序比较器,决定列表顺序与二分查找规则
        /// </summary>
        FuncSort    _sortFunc;
        /// <summary>
        /// 按排序比较器维持有序的对象列表
        /// </summary>
        TObjects    _objects;
    };
}

