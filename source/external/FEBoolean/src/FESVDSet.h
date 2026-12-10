// MIT License

// Copyright (c) 2019 wi-re
// Copyright 2023 The FEManifold Authors.

// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:

// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.

// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

// 修改自 https://github.com/wi-re/tbtSVD,去除了对 CUDA 的依赖以及
// 近似的平方根倒数。

#include    <cmath>

#include    "FECommon.h"

using FE::mat3d;
using FE::vec3;
using FE::vec4;

namespace   FE
{
    /// <summary>
    /// 辅助函数:当 c 为 true 时交换 X 与 Y
    /// </summary>
    /// <param name="c">是否交换</param>
    /// <param name="X">第一个值</param>
    /// <param name="Y">第二个值</param>
    inline void CondSwap(bool c, double& X, double& Y)
    {
        double Z = X;
        X        = c ? Y : X;
        Y        = c ? Z : Y;
    }
    /// <summary>
    /// 辅助函数:当 c 为 true 时交换 X 与 Y,并将原 X 取反后赋给 Y
    /// </summary>
    /// <param name="c">是否交换</param>
    /// <param name="X">第一个值</param>
    /// <param name="Y">第二个值</param>
    inline void CondNegSwap(bool c, double& X, double& Y)
    {
        double Z = -X;
        X        = c ? Y : X;
        Y        = c ? Z : Y;
    }
    // 对称矩阵
    /// <summary>
    /// 简单的对称 3x3 矩阵类,仅存储 6 个独立分量,不重复存储 (0, 1)、(0, 2)、(1, 2) 的对称元素
    /// </summary>
    struct Symmetric3x3
    {
        double m_00 = 1.0;
        double m_10 = 0.0;
        double m_11 = 1.0;
        double m_20 = 0.0;
        double m_21 = 0.0;
        double m_22 = 1.0;

        /// <summary>
        /// 用 6 个独立分量构造对称矩阵
        /// </summary>
        /// <param name="a11">(0,0) 分量</param>
        /// <param name="a21">(1,0) 分量</param>
        /// <param name="a22">(1,1) 分量</param>
        /// <param name="a31">(2,0) 分量</param>
        /// <param name="a32">(2,1) 分量</param>
        /// <param name="a33">(2,2) 分量</param>
        Symmetric3x3(double a11 = 1.0, double a21 = 0.0, double a22 = 1.0, double a31 = 0.0, double a32 = 0.0, double a33 = 1.0)
            : m_00(a11), m_10(a21), m_11(a22), m_20(a31), m_21(a32), m_22(a33)
        {
        }
        /// <summary>
        /// 从 3x3 矩阵构造,只取对称位置的下三角分量
        /// </summary>
        /// <param name="o">源矩阵</param>
        Symmetric3x3(mat3d o)
            : m_00(o[0][0]),
              m_10(o[0][1]),
              m_11(o[1][1]),
              m_20(o[0][2]),
              m_21(o[1][2]),
              m_22(o[2][2])
        {
        }
    };
    /// <summary>
    /// 存储 Givens 旋转的余弦与正弦分量,避免使用输出参数
    /// </summary>
    struct Givens
    {
        double ch = _cStar;
        double sh = _sStar;
    };
    /// <summary>
    /// 存储 QR 分解的正交矩阵 Q 与上三角矩阵 R,避免使用输出参数
    /// </summary>
    struct QR
    {
        mat3d Q, R;
    };
    /// <summary>
    /// 计算向量的平方范数
    /// </summary>
    /// <param name="v">输入向量</param>
    /// <returns>v 与自身的点积</returns>
    inline double dist2(vec3 v)
    {
        return glm::dot(v, v);
    }
    /// <summary>
    /// 由对称矩阵的非对角分量近似计算 Givens 四元数(仅 x 与 w 分量,y、z 为 0)
    /// </summary>
    /// <param name="A">对称输入矩阵</param>
    /// <returns>Givens 旋转的余弦与正弦分量</returns>
    /// <remarks>数学推导见 http://pages.cs.wisc.edu/~sifakis/papers/SVD_TR1690.pdf 的 Algorithm 2</remarks>
    inline Givens ApproximateGivensQuaternion(Symmetric3x3& A)
    {
        Givens g{2.0 * (A.m_00 - A.m_11), A.m_10};
        bool   b = _gamma * g.sh * g.sh < g.ch * g.ch;
        double w = 1.0 / hypot(g.ch, g.sh);
        if (!std::isfinite(w))
            b = 0;
        return Givens{b ? w * g.ch : _cStar, b ? w * g.sh : _sStar};
    }
    /// <summary>
    /// 应用一次 Givens 旋转做 Jacobi 共轭,并累积旋转四元数
    /// </summary>
    /// <param name="x">四元数 x 分量下标</param>
    /// <param name="y">四元数 y 分量下标</param>
    /// <param name="z">四元数 z 分量下标</param>
    /// <param name="S">被原地更新的对称矩阵</param>
    /// <param name="q">累积旋转四元数</param>
    inline void JacobiConjugation(const int32_t x, const int32_t y, const int32_t z, Symmetric3x3& S, vec4& q)
    {
        auto         g     = ApproximateGivensQuaternion(S);
        double       scale = 1.0 / fma(g.ch, g.ch, g.sh * g.sh);
        double       a     = fma(g.ch, g.ch, -g.sh * g.sh) * scale;
        double       b     = 2.0 * g.sh * g.ch * scale;
        Symmetric3x3 _S    = S;
        // 执行共轭运算 S = Q'*S*Q
        S.m_00 = fma(a, fma(a, _S.m_00, b * _S.m_10), b * (fma(a, _S.m_10, b * _S.m_11)));
        S.m_10 = fma(a, fma(-b, _S.m_00, a * _S.m_10), b * (fma(-b, _S.m_10, a * _S.m_11)));
        S.m_11 = fma(-b, fma(-b, _S.m_00, a * _S.m_10), a * (fma(-b, _S.m_10, a * _S.m_11)));
        S.m_20 = fma(a, _S.m_20, b * _S.m_21);
        S.m_21 = fma(-b, _S.m_20, a * _S.m_21);
        S.m_22 = _S.m_22;
        // 更新累积旋转四元数 qV
        vec3 tmp = g.sh * vec3(q);
        g.sh *= q[3];
        // (x,y,z) 对应 (p,q) = ((0,1),(1,2),(0,2)) 时的
        // ((0,1,2),(1,2,0),(2,0,1))
        q[z] = fma(q[z], g.ch, g.sh);
        q[3] = fma(q[3], g.ch, -tmp[z]); // w
        q[x] = fma(q[x], g.ch, tmp[y]);
        q[y] = fma(q[y], g.ch, -tmp[x]);
        // 重排矩阵以便下一次迭代
        _S.m_00 = S.m_11;
        _S.m_10 = S.m_21;
        _S.m_11 = S.m_22;
        _S.m_20 = S.m_10;
        _S.m_21 = S.m_20;
        _S.m_22 = S.m_00;
        S.m_00  = _S.m_00;
        S.m_10  = _S.m_10;
        S.m_11  = _S.m_11;
        S.m_20  = _S.m_20;
        S.m_21  = _S.m_21;
        S.m_22  = _S.m_22;
    }
    /// <summary>
    /// 通过多轮 Jacobi 旋转迭代求对称矩阵的特征分解
    /// </summary>
    /// <param name="S">对称输入矩阵</param>
    /// <returns>累积旋转构成的矩阵(各列为主轴方向)</returns>
    inline mat3d JacobiEigenAnalysis(Symmetric3x3 S)
    {
        vec4 q(0, 0, 0, 1);
        for (int32_t i = 0; i < JACOBI_STEPS; i++)
        {
            JacobiConjugation(0, 1, 2, S, q);
            JacobiConjugation(1, 2, 0, S, q);
            JacobiConjugation(2, 0, 1, S, q);
        }
        return mat3d({1.0 - 2.0 * (fma(q.y, q.y, q.z * q.z)), //
                     2.0 * fma(q.x, q.y, +q.w * q.z),        //
                     2.0 * fma(q.x, q.z, -q.w * q.y)},       //
                    {2 * fma(q.x, q.y, -q.w * q.z),          //
                     1 - 2 * fma(q.x, q.x, q.z * q.z),       //
                     2 * fma(q.y, q.z, q.w * q.x)},          //
                    {2 * fma(q.x, q.z, q.w * q.y),           //
                     2 * fma(q.y, q.z, -q.w * q.x),          //
                     1 - 2 * fma(q.x, q.x, q.y * q.y)});
    }
    /// <summary>
    /// 按奇异值从大到小重排 B 的列,并对 V 做相同的交换(Algorithm 3)
    /// </summary>
    /// <param name="B">待排序的矩阵</param>
    /// <param name="V">右奇异向量矩阵,随 B 同步交换</param>
    inline void SortSingularValues(mat3d& B, mat3d& V)
    {
        double rho1 = dist2(B[0]);
        double rho2 = dist2(B[1]);
        double rho3 = dist2(B[2]);
        bool   c;
        c = rho1 < rho2;
        CondNegSwap(c, B[0][0], B[1][0]);
        CondNegSwap(c, V[0][0], V[1][0]);
        CondNegSwap(c, B[0][1], B[1][1]);
        CondNegSwap(c, V[0][1], V[1][1]);
        CondNegSwap(c, B[0][2], B[1][2]);
        CondNegSwap(c, V[0][2], V[1][2]);
        CondSwap(c, rho1, rho2);
        c = rho1 < rho3;
        CondNegSwap(c, B[0][0], B[2][0]);
        CondNegSwap(c, V[0][0], V[2][0]);
        CondNegSwap(c, B[0][1], B[2][1]);
        CondNegSwap(c, V[0][1], V[2][1]);
        CondNegSwap(c, B[0][2], B[2][2]);
        CondNegSwap(c, V[0][2], V[2][2]);
        CondSwap(c, rho1, rho3);
        c = rho2 < rho3;
        CondNegSwap(c, B[1][0], B[2][0]);
        CondNegSwap(c, V[1][0], V[2][0]);
        CondNegSwap(c, B[1][1], B[2][1]);
        CondNegSwap(c, V[1][1], V[2][1]);
        CondNegSwap(c, B[1][2], B[2][2]);
        CondNegSwap(c, V[1][2], V[2][2]);
    }
    /// <summary>
    /// 构造用于消去某个下三角分量的 Givens 四元数(Algorithm 4)
    /// </summary>
    /// <param name="a1">对角线上的枢轴分量</param>
    /// <param name="a2">需要被消去的下三角分量</param>
    /// <returns>Givens 旋转的余弦与正弦分量</returns>
    inline Givens QRGivensQuaternion(double a1, double a2)
    {
        // a1 = 对角线上的枢轴点
        // a2 = 需要消去的下三角元素
        double epsilon = _SVD_EPSILON;
        double rho     = hypot(a1, a2);
        Givens g{fabs(a1) + fmax(rho, epsilon), rho > epsilon ? a2 : 0};
        bool   b = a1 < 0.0;
        CondSwap(b, g.sh, g.ch);
        double w = 1.0 / hypot(g.ch, g.sh);
        g.ch *= w;
        g.sh *= w;
        return g;
    }
    /// <summary>
    /// 对矩阵进行 QR 分解,得到正交矩阵 Q 与上三角矩阵 R
    /// </summary>
    /// <param name="B">待分解的矩阵</param>
    /// <returns>QR 分解结果,满足 B = Q * R</returns>
    /// <remarks>QR 分解将一个矩阵分解为一个正交矩阵 Q 和一个上三角矩阵 R 的乘积,详见 Sec 4.2</remarks>
    inline QR QRDecomposition(mat3d& B)
    {
        mat3d Q, R;
        // 第一次 Givens 旋转 (ch,0,0,sh)
        auto g1 = QRGivensQuaternion(B[0][0], B[0][1]);
        auto a  = fma(-2.0, g1.sh * g1.sh, 1.0);
        auto b  = 2.0 * g1.ch * g1.sh;
        // 应用 B = Q' * B
        R[0][0] = fma(a, B[0][0], b * B[0][1]);
        R[1][0] = fma(a, B[1][0], b * B[1][1]);
        R[2][0] = fma(a, B[2][0], b * B[2][1]);
        R[0][1] = fma(-b, B[0][0], a * B[0][1]);
        R[1][1] = fma(-b, B[1][0], a * B[1][1]);
        R[2][1] = fma(-b, B[2][0], a * B[2][1]);
        R[0][2] = B[0][2];
        R[1][2] = B[1][2];
        R[2][2] = B[2][2];
        // 第二次 Givens 旋转 (ch,0,-sh,0)
        auto g2 = QRGivensQuaternion(R[0][0], R[0][2]);
        a       = fma(-2.0, g2.sh * g2.sh, 1.0);
        b       = 2.0 * g2.ch * g2.sh;
        // 应用 B = Q' * B;
        B[0][0] = fma(a, R[0][0], b * R[0][2]);
        B[1][0] = fma(a, R[1][0], b * R[1][2]);
        B[2][0] = fma(a, R[2][0], b * R[2][2]);
        B[0][1] = R[0][1];
        B[1][1] = R[1][1];
        B[2][1] = R[2][1];
        B[0][2] = fma(-b, R[0][0], a * R[0][2]);
        B[1][2] = fma(-b, R[1][0], a * R[1][2]);
        B[2][2] = fma(-b, R[2][0], a * R[2][2]);
        // 第三次 Givens 旋转 (ch,sh,0,0)
        auto g3 = QRGivensQuaternion(B[1][1], B[1][2]);
        a       = fma(-2.0, g3.sh * g3.sh, 1.0);
        b       = 2.0 * g3.ch * g3.sh;
        // 此时 R 已设置为目标值
        R[0][0] = B[0][0];
        R[1][0] = B[1][0];
        R[2][0] = B[2][0];
        R[0][1] = fma(a, B[0][1], b * B[0][2]);
        R[1][1] = fma(a, B[1][1], b * B[1][2]);
        R[2][1] = fma(a, B[2][1], b * B[2][2]);
        R[0][2] = fma(-b, B[0][1], a * B[0][2]);
        R[1][2] = fma(-b, B[1][1], a * B[1][2]);
        R[2][2] = fma(-b, B[2][1], a * B[2][2]);
        // 构造累积旋转 Q=Q1 * Q2 * Q3
        // 三次四元数乘法所需的浮点运算次数,
        // 与直接写出合并矩阵的形式大致相当,
        // 但显然更节省内存!
        auto sh12 = 2.0 * fma(g1.sh, g1.sh, -0.5);
        auto sh22 = 2.0 * fma(g2.sh, g2.sh, -0.5);
        auto sh32 = 2.0 * fma(g3.sh, g3.sh, -0.5);
        Q[0][0]   = sh12 * sh22;
        Q[1][0]   = fma(4.0 * g2.ch * g3.ch, sh12 * g2.sh * g3.sh, 2.0 * g1.ch * g1.sh * sh32);
        Q[2][0]   = fma(4.0 * g1.ch * g3.ch, g1.sh * g3.sh, -2.0 * g2.ch * sh12 * g2.sh * sh32);

        Q[0][1] = -2.0 * g1.ch * g1.sh * sh22;
        Q[1][1] = fma(-8.0 * g1.ch * g2.ch * g3.ch, g1.sh * g2.sh * g3.sh, sh12 * sh32);
        Q[2][1] = fma(-2.0 * g3.ch, g3.sh, 4.0 * g1.sh * fma(g3.ch * g1.sh, g3.sh, g1.ch * g2.ch * g2.sh * sh32));

        Q[0][2] = 2.0 * g2.ch * g2.sh;
        Q[1][2] = -2.0 * g3.ch * sh22 * g3.sh;
        Q[2][2] = sh22 * sh32;
        return QR{Q, R};
    }

    /// <summary>
    /// 奇异值分解(SVD)得到的三个矩阵:A = U * S * transpose(V)
    /// </summary>
    struct FESVDSet
    {
        mat3d U, S, V;
    };

    /// <summary>
    /// 计算矩阵 A 的奇异值分解:A = U * S * transpose(V)
    /// </summary>
    /// <param name="A">待分解的矩阵</param>
    /// <returns>分解结果 {U, S, V}</returns>
    inline FESVDSet SVD(mat3d A)
    {
        mat3d V = JacobiEigenAnalysis(glm::transpose(A) * A);
        auto B = A * V;
        SortSingularValues(B, V);
        QR qr = QRDecomposition(B);
        return FESVDSet{qr.Q, qr.R, V};
    }

    /// <summary>
    /// 计算矩阵 A 的最大奇异值(谱范数)
    /// </summary>
    /// <param name="A">待测量的矩阵</param>
    /// <returns>最大奇异值</returns>
    inline double SpectralNorm(mat3d A)
    {
        FESVDSet usv = SVD(A);
        return usv.S[0][0];
    }
}
