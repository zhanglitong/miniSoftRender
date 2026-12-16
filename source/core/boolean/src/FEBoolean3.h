#pragma once
#include    "./FEImpl.h"

#ifdef MANIFOLD_DEBUG
    #define PRINT(msg)                \
        if (ManifoldParams().verbose) \
            std::cout << msg << std::endl;
#else
    #define PRINT(msg)
#endif
/*
 * 由于相关函数较为复杂，这些文件中的记号做了简写。约定输入流形为 P 与 Q，
 * 输出为 R，这些字母的大小写形式都指代相应对象。维度约定为：顶点 0、边 1、
 * 面 2、体 3。X 表示本算法原始论文中的绕数类量，S 与其密切相关，但只包含
 * 其中"阴影"（位于正确一侧）的那部分 X 值。
 *
 * 这里几乎一切都是稀疏数组，例如 p2q1 中的每一对表示 P 的一个面与 Q 的一条
 * 半边的相交项；与之相邻的 x21 等数组则给出每个稀疏索引对对应的 X 值。
 *
 * 注意许多函数被设计为对称工作，例如同时适用于 p2q1 与 p1q2。在这些函数内部，
 * P 与 Q 按正序标注，但可能包含一个布尔量 "reverse" 表示 P 与 Q 已被交换。
 */

namespace   FE
{
    /// <summary>
    /// 两个流形布尔运算的核心算法，缓存 P 与 Q 的相交信息，并按算子生成结果。
    /// </summary>
    class FEBoolean3
    {
    public:
        /// <summary>
        /// 计算输入流形 P 与 Q 的相交信息，为后续按算子求结果做准备。
        /// </summary>
        /// <param name="inP">输入流形 P</param>
        /// <param name="inQ">输入流形 Q</param>
        /// <param name="op">布尔运算类型</param>
        FEBoolean3(const FEManifold::Impl& inP, const FEManifold::Impl& inQ, OpType op);
        /// <summary>
        /// 按给定算子生成布尔运算结果流形。
        /// </summary>
        /// <param name="op">布尔运算类型</param>
        /// <returns>结果流形</returns>
        FEManifold::Impl Result(OpType op) const;

    private:
        const FEManifold::Impl& _inP;
        const FEManifold::Impl& _inQ;
        const double          _expandP;
        FESparseIndices         _p1q2;
        FESparseIndices         _p2q1;
        Ints                  _x12;
        Ints                  _x21;
        Ints                  _w03;
        Ints                  _w30;
        Vec3s                 _v12;
        Vec3s                 _v21;
    };
}
