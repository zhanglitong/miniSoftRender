#pragma     once

#include    "FEObject.h"
#include    "FEObjectHelper.hpp"

namespace   FE
{

    /// <summary>
    /// 父子层级条目基类:维护子对象列表与父对象指针,
    /// 派生类通过 onAddChild/onRemoveChild 完成具体的挂接与解绑逻辑
    /// </summary>
    /// <typeparam name="T">派生自 FEItem 的具体条目类型(CRTP 自类型)</typeparam>
    template<class T>
    class   FEItem :public FEObject,public FECountGuard<T>
    {
    public:
        using   Item    =   SharedPtr<T>;
        using   Items   =   std::vector<Item>;
    public:
        /// <summary>
        /// 构造条目
        /// </summary>
        /// <param name="ctx">所属上下文</param>
        FEItem(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造,子对象通过 FEObjectHelper 深拷贝
        /// </summary>
        /// <param name="other">被拷贝的条目</param>
        FEItem(const FEItem& other)
            :FEObject(other)
        {
            _childs =   FEObjectHelper::clone(other._childs);
        }

        /// <summary>
        /// 获取子对象(只读)
        /// </summary>
        /// <returns>子对象列表的常量引用</returns>
        const   Items&  children()  const
        {
            return  _childs;
        }
        /// <summary>
        /// 获取子对象(可修改)
        /// </summary>
        /// <returns>子对象列表的可写引用</returns>
        inline  Items&  children()
        {
            return  _childs;
        }
        /// <summary>
        /// 获取父对象
        /// </summary>
        /// <returns>父对象;顶层条目返回空</returns>
        inline  Item    parent() const
        {
            return  _parent;
        }
        /// <summary>
        /// 添加子节点
        /// </summary>
        /// <param name="child">被添加对象</param>
        /// <returns>true 表示添加成功</returns>
        virtual bool    addChild(Item child)
        {
            /// auto    itr =   std::find(_childs.begin(),_childs.end(),child);
            /// if (itr != _childs.end())
            ///     return  false;
            _childs.emplace_back(child);
            child->setParent(this);
            onAddChild(child);
            return  true;
        }
        /// <summary>
        /// 添加字对象，返回添加成功的个数
        /// </summary>
        /// <param name="objects">被添加item对象列表</param>
        /// <returns>实际添加成功的子对象个数(已存在的会被跳过)</returns>
        virtual size_t  addChildren(const Items& objects)
        {
            size_t  result  =   0;
            for (auto var: objects)
            {
                auto    itr =   std::find(_childs.begin(),_childs.end(),var);
                if (itr != _childs.end())
                    continue;
                var->setParent(this);
                _childs.emplace_back(var);
                onAddChild(var);
                ++result;
            }
            return  result;
        }
        /// <summary>
        /// 移除子对象
        /// </summary>
        /// <param name="child">要移除的子对象</param>
        /// <returns>true 表示移除成功,false 表示不是其子对象</returns>
        virtual bool    removeChild(Item child)
        {
            auto    itr =   std::find(_childs.begin(),_childs.end(),child);
            if (itr == _childs.end())
                return  false;
            /// 先保存引用再 erase:erase 后 itr 已失效(指向后一元素或 end()),
            /// 解引用 *itr 属未定义行为,移除末尾孩子时会直接踩内存
            Item    item    =   *itr;
            _childs.erase(itr);
            item->setParent(nullptr);
            onRemoveChild(item);
            return  true;
        }
        /// <summary>
        /// 根据对象id移除
        /// </summary>
        /// <param name="id">要移除的子对象唯一标识</param>
        /// <returns>true 表示移除成功,false 表示未找到该子对象</returns>
        virtual bool    removeChild(const FEUuid& id)
        {
            auto    itr =   std::find_if(_childs.begin(),_childs.end(),[&id](const Item& object)
            {
                return  object->objectId() == id;
            });
            if (itr == _childs.end())
                return  false;
            Item    item    =   *itr;
            _childs.erase(itr);
            item->setParent(nullptr);
            onRemoveChild(item);
            return  true;
        }
        /// <summary>
        /// 移除
        /// </summary>
        /// <param name="objects">要移除的子对象列表</param>
        /// <returns>实际移除的子对象个数</returns>
        virtual size_t  removeChildren(const Items& objects)
        {
            size_t  result  =   0;
            for (auto var: objects)
            {
                auto    itr =   std::find(_childs.begin(),_childs.end(),var);
                if (itr == _childs.end())
                    continue;
                _childs.erase(itr);
                var->setParent(nullptr);
                onRemoveChild(var);
                ++result;
            }
            if (result)
            {

            }
            return  result;
        }
        /// <summary>
        /// 移除所有子item
        /// </summary>
        virtual void    removeAllChildren()
        {
            for (auto& var : _childs)
            {
                onRemoveChild(var);
                var->removeAllChildren();
                var->setParent(nullptr);
            }
            _childs.clear();

        }
    protected:
        /// <summary>
        /// 子对象添加回调,由 addChild 内部在挂接完成后触发
        /// </summary>
        /// <param name="child">刚挂上的子对象</param>
        virtual void    onAddChild(Item child)     =   0;
        /// <summary>
        /// 子对象移除回调,由 removeChild 内部在解绑前触发
        /// </summary>
        /// <param name="child">即将移除的子对象</param>
        virtual void    onRemoveChild(Item child)  =   0;
        /// <summary>
        /// 设置父对象
        /// 如果要修改父节，则需要调用parent()->addChild / parent()->removeChilds 实现
        /// </summary>
        /// <param name="parent">新的父对象,传 nullptr 表示解除父子关系</param>
        inline  void    setParent(FEItem* parent)
        {
            _parent =   parent->cast<T>();
        }
    protected:
        /// <summary>
        /// 父对象,顶层条目为空
        /// </summary>
        Item            _parent;
        /// <summary>
        /// 子节点
        /// </summary>
        Items           _childs;
    };
}


