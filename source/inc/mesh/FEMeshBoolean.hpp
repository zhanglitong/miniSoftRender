#pragma once

#include "FEMesh.hpp"

namespace FE
{
    /// <summary>
    /// FEMesh 布尔运算类型
    /// </summary>
    enum class FEBooleanOp
    {
        /// <summary>
        /// 并集 A ∪ B
        /// </summary>
        Union,
        /// <summary>
        /// 差集 A - B
        /// </summary>
        Difference,
        /// <summary>
        /// 交集 A ∩ B
        /// </summary>
        Intersection,
    };

    /// <summary>
    /// FEMesh 布尔运算工具类:把 FEMesh 转换为 manifold 实体网格做布尔计算,
    /// 结果再转换回 FEMesh(位置 + 法线 + 索引三角面)。
    /// 输入网格需为封闭流形;非流形或空网格会返回 nullptr。
    /// </summary>
    class FE_API FEMeshBoolean
    {
    public:
        /// <summary>
        /// 通用布尔运算
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="lhs">左操作数网格</param>
        /// <param name="rhs">右操作数网格</param>
        /// <param name="op">运算类型</param>
        /// <returns>结果网格;输入为空、非三角网格或非流形时返回 nullptr</returns>
        static Mesh boolean(FEContext& ctx, const FEMesh& lhs, const FEMesh& rhs, FEBooleanOp op);
        /// <summary>
        /// 并集 A ∪ B
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="lhs">左操作数网格</param>
        /// <param name="rhs">右操作数网格</param>
        /// <returns>结果网格;失败返回 nullptr</returns>
        static Mesh unite(FEContext& ctx, const FEMesh& lhs, const FEMesh& rhs);
        /// <summary>
        /// 差集 A - B
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="lhs">左操作数网格</param>
        /// <param name="rhs">右操作数网格</param>
        /// <returns>结果网格;失败返回 nullptr</returns>
        static Mesh difference(FEContext& ctx, const FEMesh& lhs, const FEMesh& rhs);
        /// <summary>
        /// 差集 A - B, 其中 B 由“一个切削体 + N 个实例变换”描述:
        /// 只转换一次切削体, 按变换实例化后批量求并, 再与 A 做一次差集
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="lhs">左操作数网格</param>
        /// <param name="cutter">切削体原型网格(被各实例复用)</param>
        /// <param name="transforms">每个实例相对切削体的变换矩阵</param>
        /// <returns>结果网格;输入为空、非三角网格或非流形时返回 nullptr</returns>
        static Mesh difference(FEContext& ctx, const FEMesh& lhs, const FEMesh& cutter, const mat4rs& transforms);
        /// <summary>
        /// 交集 A ∩ B
        /// </summary>
        /// <param name="ctx">上下文对象</param>
        /// <param name="lhs">左操作数网格</param>
        /// <param name="rhs">右操作数网格</param>
        /// <returns>结果网格;失败返回 nullptr</returns>
        static Mesh intersect(FEContext& ctx, const FEMesh& lhs, const FEMesh& rhs);
        /// <summary>
        /// 判断网格是否具备布尔运算所需的输入数据(位置属性 + 索引三角面)
        /// </summary>
        /// <param name="mesh">待检测网格</param>
        /// <returns>true 表示可作为布尔输入</returns>
        static bool isBooleanReady(const FEMesh& mesh);
    };
}
