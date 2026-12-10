#pragma     once

#include    "FEFactoryRender.hpp"

namespace   FE
{
    class   FEUpdateObject;
    /// <summary>
    /// 更新回调类型
    /// </summary>
    using   UpdateNotify    =   std::function<void(CMDPtr,FEUpdateObject&)>;
    /// <summary>
    /// 单个待更新对象的数据
    /// </summary>
    class   FEUpdateObject
    {
    public:
        /// <summary>
        /// 绑定更新的对象s
        /// </summary>
        Object          _object;
        /// <summary>
        /// 通知
        /// </summary>
        UpdateNotify    _notify;
        /// <summary>
        /// 更新的优先级
        /// </summary>
        FEPriority      _priority;
        /// <summary>
        /// gpu
        /// </summary>
        GPUBuffer       _cpu;       ///< CPU 侧缓冲
        GPUBuffer       _gpu;       ///< GPU 侧缓冲
    };
    /// <summary>
    /// 待更新对象列表
    /// </summary>
    using   UpdateObjects   =   std::vector<FEUpdateObject>;

    /// <summary>
    /// 按优先级排序的逐帧更新队列
    /// </summary>
    class   FEUpdateQueue
    {
    public:
        /// <summary>
        /// 添加需要更新的对象
        /// </summary>
        /// <param name="object">待更新的对象</param>
        /// <param name="notify">更新回调</param>
        /// <param name="pri">更新优先级</param>
        /// <returns>是否添加成功(已存在返回 false)</returns>
        inline  bool    addObject(Object object,const UpdateNotify& notify,FEPriority pri = {})
        {
            FEUpdateObject  uData =   {object,notify,pri};
            auto    itr =   std::lower_bound(_queue.begin(),_queue.end(),uData,[](const FEUpdateObject& left,const FEUpdateObject& right)
            {
                if (left._priority.priority() == right._priority.priority())
                {
                    if(left._priority.order() == right._priority.order())
                        return  left._object.get() < right._object.get();
                    else
                        return  left._priority.order() < right._priority.order();
                }
                else
                {
                    return  left._priority.priority() < right._priority.priority();
                }
            });
            if (itr != _queue.end() && (*itr)._object == object)
                return  false;
            else
                _queue.insert(itr,uData);
            return  true;
        }
        /// <summary>
        /// 移除更新对象
        /// </summary>
        /// <param name="object">待移除的对象</param>
        /// <returns>是否移除成功</returns>
        inline  bool    removeObject(Object object)
        {
            size_t  count   =   _queue.size();
            auto    itr     =   std::remove_if(_queue.begin(),_queue.end(),[&](const FEUpdateObject& value)
            {
                return  value._object == object;
            });
            _queue.erase(itr,_queue.end());
            return  count > _queue.size();
        }
        /// <summary>
        /// 获取更新队列(const)
        /// </summary>
        /// <returns>更新对象列表常量引用</returns>
        const   auto&   queue() const
        {
            return  _queue;
        }
        /// <summary>
        /// 获取更新队列
        /// </summary>
        /// <returns>更新对象列表引用</returns>
        inline  auto&   queue()
        {
            return  _queue;
        }
        /// <summary>
        /// 执行更新
        /// </summary>
        /// <param name="cmd">用于录制更新命令的命令缓冲</param>
        inline  void    update(CMDPtr cmd)
        {
            for (auto& var : _queue)
            {
                if (var._object == nullptr || !var._notify)
                    continue;
                else if(var._object->flags().hasFlag(FLAG_NEEDS_UPDATE))
                    var._notify(cmd,var);
            }
        }
    protected:
        UpdateObjects   _queue;     ///< 按优先级排序的更新对象列表
    };
}
