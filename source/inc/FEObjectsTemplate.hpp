#pragma     once

#include    "FEObject.h"

namespace   FE
{
    /// <summary>
    /// 有序对象容器模板: 元素按排序函数维持有序, 提供增删查与去重,
    /// 增删通过虚回调通知子类
    /// </summary>
    /// <typeparam name="TObject">容器元素的对象指针类型</typeparam>
    /// <typeparam name="FuncSort">元素比较函数类型, 用于排序与查找</typeparam>
    template<typename TObject, typename FuncSort>
    class   FEObjectsTemplate
    {
    public:
        using   TObjects     =   std::vector<TObject>;
    public:
        /// <summary>
        /// 构造容器
        /// </summary>
        /// <param name="func">元素比较函数, 决定容器内的排序</param>
        FEObjectsTemplate(FuncSort func)
            :_sortFunc(func)
        {}
        /// <summary>
        /// 拷贝构造, 复制比较函数与对象列表
        /// </summary>
        /// <param name="other">被拷贝的容器</param>
        FEObjectsTemplate(const FEObjectsTemplate& other)
            :_sortFunc(other._sortFunc)
        {
            _objects    =   other._objects;
        }
        /// <summary>
        /// 根据id线性查找
        /// </summary>
        /// <param name="objectId">要查找的对象 ID</param>
        /// <returns>找到的对象, 不存在时返回 nullptr</returns>
        inline  TObject query(const FEUuid& objectId) const
        {
            for (auto& obj : _objects)
            {
                if (obj->objectId() == objectId)
                    return  obj;
            }
            return  nullptr;
        }
        /// <summary>
        /// 获取对象列表
        /// </summary>
        /// <returns>内部对象列表常量引用(已排序)</returns>
        const   auto&   objects() const
        {
            return  _objects;
        }
        /// <summary>
        /// 是否已经存在对象
        /// </summary>
        /// <param name="object">要检查的对象</param>
        /// <returns>true 表示容器中已存在该对象</returns>
        inline  bool    exists(const TObject& object) const
        {
            return std::binary_search(_objects.begin(), _objects.end(), object, _sortFunc);
        }
        /// <summary>
        /// 是否包含指定对象, 等价于 exists
        /// </summary>
        /// <param name="object">要检查的对象</param>
        /// <returns>true 表示容器中已存在该对象</returns>
        inline  bool    contains(const TObject& object) const
        {
            return  exists(object);
        }
        /// <summary>
        /// 会覆盖已有的数据，不做消息触发，直接替换数据，注意排序和去重
        /// </summary>
        /// <param name="objects">替换用的对象列表(右值, 内部会被排序去重)</param>
        /// <returns>返回添加后对象个数</returns>
        inline  size_t  setObjects(TObjects&& objects)
        {
            _objects    =   std::move(objects);
            std::sort(_objects.begin(),_objects.end(),_sortFunc);
            auto    newEnd  =   std::unique(_objects.begin(),_objects.end());
            _objects.erase(newEnd, _objects.end());
            return  _objects.size();
        }
        /// <summary>
        /// 无序追加对象(O(1) 均摊):供帧内临时更新列表使用。
        /// 容器不再维持有序与去重,消费方须自行排序去重。
        /// </summary>
        inline  void    append(const TObject& object)
        {
            if (object != nullptr)
                _objects.push_back(object);
        }
        /// <summary>
        /// 添加对象,返回0,已经存在,返回1,添加成功
        /// </summary>
        /// <param name="object">要添加的对象</param>
        /// <returns>添加成功对象数</returns>
        virtual size_t  addObject(const TObject& object)
        {
            if (object == nullptr)
                return  0;
            auto    itr     =   std::lower_bound(_objects.begin(), _objects.end(), object,_sortFunc);
            if (itr != _objects.end() && *itr == object)
                return  0;
            _objects.insert(itr, object);
            onAddObject(object);
            return  1;
        }
        /// <summary>
        /// 批量添加对象返回增加的个数
        /// </summary>
        /// <param name="objects">要批量添加的对象列表</param>
        /// <returns>实际新增的对象个数</returns>
        virtual size_t  addObjects(const TObjects& objects)
        {
            /// 数据先插入到末尾
            auto    nOld    =   _objects.size();
            _objects.insert(_objects.end(),objects.begin(),objects.end());
            /// 排序
            std::sort(_objects.begin(),_objects.end(),_sortFunc);
            /// unique 会把重复的放到后面
            auto    newEnd  =   std::unique(_objects.begin(),_objects.end());
            /// 删除重复的
            _objects.erase(newEnd, _objects.end());
            auto    result  =   _objects.size() - nOld;
            if (result == 0)
                return  result;
            else if (result == objects.size())
            {
                for (auto& var : objects)
                    onAddObject(var);
            }
            else
            {
                for (auto& var : objects)
                {
                    if (exists(var))
                        onAddObject(var);
                }
            }
            return  result;
        }
        /// <summary>
        /// 移除单个对象
        /// </summary>
        /// <param name="object">要移除的对象</param>
        /// <returns>1 表示移除成功, 0 表示对象不存在</returns>
        virtual size_t  removeObject(const TObject& object)
        {
            return  removeObjectImpl(object);
        }
        /// <summary>
        /// 先复制一份,排序使用
        /// </summary>
        /// <param name="objects">要移除的对象列表(内部会复制一份)</param>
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
        /// <param name="deletes">要移除的对象列表(会被排序, 顺序被改变)</param>
        /// <returns>实际移除的对象个数</returns>
        virtual size_t  removeObjects(TObjects& deletes)
        {
            return  removeObjectsImpl(std::move(deletes));
        }
        /// <summary>
        /// 支持右值
        /// </summary>
        /// <param name="deletes">要移除的对象列表(右值)</param>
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
                for (auto& var: _objects)
                {
                    onRemoveObject(var);
                }
                _objects.clear();
            }
        }
        /// <summary>
        /// 取走内部对象列表并清空容器:不复制元素、不触发移除回调,
        /// 供消费方零拷贝消费帧内临时列表(如组件系统更新列表)
        /// </summary>
        /// <returns>原内部对象列表</returns>
        inline  TObjects takeObjects()
        {
            TObjects    result;
            result.swap(_objects);
            return  result;
        }
    protected:
        /// <summary>
        /// 子类可以重写，添加对象的回调函数
        /// </summary>
        /// <param name="">被添加的对象(按值传入)</param>
        virtual void    onAddObject (TObject)
        {}
        /// <summary>
        /// 移除对象通知，子类重写
        /// </summary>
        /// <param name="">被移除的对象(按值传入)</param>
        virtual void    onRemoveObject(TObject)
        {}
    protected:
        /// <summary>
        /// 移除单个对象的具体实现
        /// </summary>
        /// <param name="needDelete">要移除的对象</param>
        /// <returns>1 表示移除成功, 0 表示对象不存在</returns>
        inline  size_t  removeObjectImpl(const TObject& needDelete)
        {
            auto    itr     =   std::lower_bound(_objects.begin(), _objects.end(), needDelete,_sortFunc);
            if (itr == _objects.end()  || *itr != needDelete)
                return  0;
            _objects.erase(itr);
            onRemoveObject(needDelete);
            return  1;
        }
        /// <summary>
        /// removeObjects的具体实现函数
        /// </summary>
        /// <param name="deletes">要移除的对象列表(会被排序)</param>
        /// <returns>实际移除的对象个数</returns>
        inline  size_t  removeObjectsImpl(TObjects&& deletes)
        {
            /// 先排序，后续查找速度快
            std::sort(deletes.begin(),deletes.end());
            /// 删除逻辑：如果当前值在 deletes 里能找到，就删除(返回 true)
            auto    newEnd  =   std::remove_if(_objects.begin(), _objects.end(), [&](const TObject& object)
            {
                auto    result  =   std::binary_search(deletes.begin(), deletes.end(), object);
                return  result;
            });
            /// 被移除的对象先拷贝一份:erase 会让 newEnd 失效,不能再用它遍历,
            /// 同时在 onRemoveObject 里读取 _objects 时不应再看到已删除对象
            TObjects    removed(newEnd, _objects.end());
            _objects.erase(newEnd, _objects.end());
            for (auto& var : removed)
            {
                onRemoveObject(var);
            }
            return  removed.size();
        }
    protected:
        /// <summary>
        /// 元素比较函数, 用于排序与二分查找
        /// </summary>
        FuncSort    _sortFunc;
        /// <summary>
        /// 内部对象列表, 始终按 _sortFunc 有序
        /// </summary>
        TObjects    _objects;
    };
}

