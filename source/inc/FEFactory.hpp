#pragma     once

#include    "FEObject.h"
#include    "FEPriority.hpp"

namespace   FE
{
    /// <summary>
    /// 工厂基类:按更新/绘制/拾取三个阶段分优先级聚合待处理对象,
    /// 对象增删改通过 FactoryFlag 通知派生工厂在 update 时消费
    /// </summary>
    class   FE_API FEFactory :public FEObject
    {
    public:
        /// <summary>
        /// 优先级阶段类型:更新、绘制、拾取,PT_Max 为阶段数量
        /// </summary>
        enum    PriorityType:uint32_t
        {
            /// <summary>
            /// 更新优先级
            /// </summary>
            PT_Update,
            /// <summary>
            /// 绘制优先级
            /// </summary>
            PT_Render,
            /// <summary>
            /// 拾取优先级
            /// </summary>
            PT_Pickup,
            /// <summary>
            /// 优先级阶段总数,同时作为优先级数组的长度
            /// </summary>
            PT_Max,
        };
        using   Prioritys     =   std::array<FEPriority,PT_Max>;
        /// <summary>
        /// 组件系统在 PT_Update 阶段内的执行顺序约定(数值小者先执行):
        /// 动画采样 -> 约束求解 -> 蒙皮,后一阶段依赖前一阶段写好的节点/关节世界矩阵。
        /// 依赖骨骼姿态的系统统一引用这里的取值,不要再各自写魔法数
        /// </summary>
        enum    UpdateOrder : int16_t
        {
            /// <summary>
            /// 未声明依赖的普通系统:默认排在骨骼管线之前,
            /// 需要读取骨骼姿态的系统必须显式声明为 UO_Skin 之后的值
            /// </summary>
            UO_Default      =   MaxInt16 - 3,
            /// <summary>
            /// 采样动画关键帧,写节点本地变换
            /// </summary>
            UO_Animation    =   MaxInt16 - 2,
            /// <summary>
            /// 约束求解,读取动画采样后的世界变换
            /// </summary>
            UO_Constraint   =   MaxInt16 - 1,
            /// <summary>
            /// 蒙皮,读取最终的关节世界矩阵
            /// </summary>
            UO_Skin         =   MaxInt16,
        };
        static_assert(UO_Default    < UO_Animation,"默认系统必须排在动画之前");
        static_assert(UO_Animation  < UO_Constraint,"动画必须在约束之前执行");
        static_assert(UO_Constraint < UO_Skin,"约束必须在蒙皮之前执行");
    public:
        /// <summary>
        /// 工厂待处理标志位:对象添加/移除/修改/图元 LOD 变化
        /// </summary>
        enum  FactoryFlag
        {
            /// <summary>
            /// 添加对象
            /// </summary>
            FLAG_ADD_OBJECT     =   ObjectFlag::FLAG_LAST,
            /// <summary>
            /// 移除对象
            /// </summary>
            FLAG_REMOVE_OBJECT  =   (FLAG_ADD_OBJECT)<<1,
            /// <summary>
            /// 对象修改
            /// </summary>
            FLAG_MODIFY_OBJECT  =   (FLAG_REMOVE_OBJECT)<<1,
            /// <summary>
            /// 图元 LOD 数据变化(FEPrimitive::setLod 通知),工厂 update 时消费
            /// </summary>
            FLAG_LOD_CHANGED    =   (FLAG_MODIFY_OBJECT)<<1,
        };
        /// <summary>
        /// 构造工厂,各阶段优先级保持默认值
        /// </summary>
        /// <param name="ctx">所属上下文</param>
        FEFactory(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造,复制各阶段优先级
        /// </summary>
        /// <param name="other">被拷贝的工厂</param>
        FEFactory(const FEFactory& other)
            :FEObject(other)
        {
            _prioritys  =   other._prioritys;
        }
        /// <summary>
        /// 按下标获取优先级(直接索引,不做取模)
        /// </summary>
        /// <param name="index">优先级阶段下标(PT_Update/PT_Render/PT_Pickup)</param>
        /// <returns>该阶段的优先级</returns>
        FEPriority  operator[](size_t index) const
        {
            return  _prioritys[index];
        }
        /// <summary>
        /// 按下标获取优先级,下标对阶段数量取模,越界自动回绕
        /// </summary>
        /// <param name="index">优先级阶段下标</param>
        /// <returns>该阶段的优先级</returns>
        FEPriority  priority(size_t index) const
        {
            return  _prioritys[index%_prioritys.size()];
        }
        /// <summary>
        /// 按下标获取优先级引用,可原地修改,下标对阶段数量取模
        /// </summary>
        /// <param name="index">优先级阶段下标</param>
        /// <returns>该阶段优先级的引用</returns>
        FEPriority& riority(size_t index)
        {
            return  _prioritys[index%_prioritys.size()];
        }
        /// <summary>
        /// 图元 LOD 数据变化通知(FEPrimitive::setLod 调用),
        /// 派生工厂据此在下次 update 时重建 LOD 相关数据
        /// </summary>
        virtual void    lodChanged() {}
    protected:
        /// <summary>
        /// 各阶段优先级(PT_Update/PT_Render/PT_Pickup),派生工厂可调整
        /// </summary>
        Prioritys   _prioritys;
    };

    using   Factory     =   SharedPtr<FEFactory>;
    using   Factorys    =   std::vector<Factory>;

}

