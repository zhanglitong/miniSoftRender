#pragma     once

#include    "../../FEObject.h"
#include    "../../FEMath.hpp"
#include    <algorithm>
#include    <cmath>

namespace   FE
{
    /// <summary>
    /// NURBS 曲面参数: 控制点网格 + 双方向次数/节点向量, 支持有理权重
    /// </summary>
    struct  FEParamNurbsSurface
    {
        /// <summary>
        /// 控制点网格行数(V 方向)
        /// </summary>
        uint        rows        =   4;
        /// <summary>
        /// 控制点网格列数(U 方向)
        /// </summary>
        uint        cols        =   4;
        /// <summary>
        /// U 方向次数(会被限制为不超过 cols-1)
        /// </summary>
        uint        degreeU     =   3;
        /// <summary>
        /// V 方向次数(会被限制为不超过 rows-1)
        /// </summary>
        uint        degreeV     =   3;
        /// <summary>
        /// 控制点(行优先, 共 rows*cols 个, 行对应 V, 列对应 U)
        /// </summary>
        float3s     controlPoints;
        /// <summary>
        /// 控制点权重(为空时全部按 1 处理)
        /// </summary>
        floats      weights;
        /// <summary>
        /// U 方向节点向量(为空或长度不符时自动生成 clamped uniform 节点)
        /// </summary>
        floats      knotsU;
        /// <summary>
        /// V 方向节点向量(为空或长度不符时自动生成 clamped uniform 节点)
        /// </summary>
        floats      knotsV;
        /// <summary>
        /// U 方向细分段数
        /// </summary>
        uint        segmentsU   =   32;
        /// <summary>
        /// V 方向细分段数
        /// </summary>
        uint        segmentsV   =   32;
    };

    /// <summary>
    /// NURBS 曲面求值器: 双方向 de Boor 基函数求点, 中心差分求法线
    /// 参数 u/v 均为归一化到 [0,1] 的曲面参数, 内部映射到节点区间
    /// </summary>
    class   FENurbsSurface
    {
    public:
        /// <summary>
        /// 由参数构造求值器, 内部拷贝参数并预生成节点向量
        /// </summary>
        /// <param name="param">NURBS 曲面参数</param>
        explicit    FENurbsSurface(const FEParamNurbsSurface& param)
            : _param(param)
        {
            _rows   =   param.rows;
            _cols   =   param.cols;
            _degreeU=   (_cols > 0) ? (std::min)(param.degreeU,_cols - 1) : 0;
            _degreeV=   (_rows > 0) ? (std::min)(param.degreeV,_rows - 1) : 0;

            _knotsU =   makeKnots(param.knotsU,_cols,_degreeU);
            _knotsV =   makeKnots(param.knotsV,_rows,_degreeV);

            _uMin   =   _knotsU.empty() ? 0.0f : _knotsU[_degreeU];
            _uMax   =   _knotsU.empty() ? 1.0f : _knotsU[_cols];
            _vMin   =   _knotsV.empty() ? 0.0f : _knotsV[_degreeV];
            _vMax   =   _knotsV.empty() ? 1.0f : _knotsV[_rows];
        }
        /// <summary>
        /// 参数是否有效(行列与控制点数量匹配)
        /// </summary>
        /// <returns>有效返回 true</returns>
        bool    valid() const
        {
            return  _rows >= 2 && _cols >= 2
                &&  _param.controlPoints.size() == (size_t)_rows * (size_t)_cols;
        }
        /// <summary>
        /// 曲面在归一化参数 (u,v) 处的点
        /// </summary>
        /// <param name="u">U 方向参数, 取值 [0,1]</param>
        /// <param name="v">V 方向参数, 取值 [0,1]</param>
        /// <returns>曲面点, 无效参数返回原点</returns>
        float3  point(float u,float v) const
        {
            if (!valid())
                return  float3(0,0,0);

            const float uu  =   _uMin + FE::clamp(u,0.0f,1.0f) * (_uMax - _uMin);
            const float vv  =   _vMin + FE::clamp(v,0.0f,1.0f) * (_vMax - _vMin);

            const int   spanU   =   findSpan((int)_cols - 1,(int)_degreeU,uu,_knotsU);
            const int   spanV   =   findSpan((int)_rows - 1,(int)_degreeV,vv,_knotsV);

            floats  Nu;
            floats  Nv;
            basisFuns(spanU,uu,(int)_degreeU,_knotsU,Nu);
            basisFuns(spanV,vv,(int)_degreeV,_knotsV,Nv);

            float3  numerator(0,0,0);
            float   denominator =   0.0f;
            for (int i = 0; i <= (int)_degreeV; ++i)
            {
                const uint  row =   (uint)(spanV - (int)_degreeV + i);
                for (int j = 0; j <= (int)_degreeU; ++j)
                {
                    const uint  col =   (uint)(spanU - (int)_degreeU + j);
                    const float w   =   Nv[i] * Nu[j] * weight(row,col);
                    numerator   +=  w * control(row,col);
                    denominator +=  w;
                }
            }
            return  (std::abs(denominator) > 1e-8f) ? (numerator / denominator) : numerator;
        }
        /// <summary>
        /// 曲面在归一化参数 (u,v) 处的单位法线(中心差分)
        /// </summary>
        /// <param name="u">U 方向参数, 取值 [0,1]</param>
        /// <param name="v">V 方向参数, 取值 [0,1]</param>
        /// <returns>单位法线, 退化处返回 +Y</returns>
        float3  normal(float u,float v) const
        {
            const float delta   =   1e-3f;
            const float u0      =   FE::clamp(u - delta,0.0f,1.0f);
            const float u1      =   FE::clamp(u + delta,0.0f,1.0f);
            const float v0      =   FE::clamp(v - delta,0.0f,1.0f);
            const float v1      =   FE::clamp(v + delta,0.0f,1.0f);

            const float3    du  =   point(u1,v) - point(u0,v);
            const float3    dv  =   point(u,v1) - point(u,v0);
            float3          n   =   FE::cross(du,dv);

            const float     len =   FE::length(n);
            return  (len > 1e-8f) ? (n / len) : float3(0,1,0);
        }
    protected:
        /// <summary>
        /// 生成 clamped uniform 节点向量, 传入节点长度正确时直接使用
        /// </summary>
        /// <param name="knots">外部提供的节点向量</param>
        /// <param name="count">控制点数量</param>
        /// <param name="degree">次数</param>
        /// <returns>长度为 count+degree+1 的节点向量</returns>
        static  floats  makeKnots(const floats& knots,uint count,uint degree)
        {
            if (count == 0)
                return  {};
            const uint  expected    =   count + degree + 1;
            if (knots.size() == expected)
                return  knots;

            floats  result(expected,0.0f);
            for (uint i = 0; i < expected; ++i)
            {
                if (i <= degree)
                    result[i]   =   0.0f;
                else if (i >= count)
                    result[i]   =   1.0f;
                else
                    result[i]   =   (float)(i - degree) / (float)(count - degree);
            }
            return  result;
        }
        /// <summary>
        /// 查找参数 u 所在的节点区间下标(NURBS Book A2.1)
        /// </summary>
        /// <param name="n">控制点最大下标(count-1)</param>
        /// <param name="p">次数</param>
        /// <param name="u">参数值</param>
        /// <param name="knots">节点向量</param>
        /// <returns>区间起始下标</returns>
        static  int     findSpan(int n,int p,float u,const floats& knots)
        {
            if (u >= knots[n + 1])
                return  n;
            if (u <= knots[p])
                return  p;

            int low     =   p;
            int high    =   n + 1;
            int mid     =   (low + high) / 2;
            while (u < knots[mid] || u >= knots[mid + 1])
            {
                if (u < knots[mid])
                    high    =   mid;
                else
                    low     =   mid;
                mid =   (low + high) / 2;
            }
            return  mid;
        }
        /// <summary>
        /// 计算参数 u 处的非零基函数值(NURBS Book A2.2)
        /// </summary>
        /// <param name="span">所在节点区间下标</param>
        /// <param name="u">参数值</param>
        /// <param name="p">次数</param>
        /// <param name="knots">节点向量</param>
        /// <param name="N">输出 p+1 个基函数值</param>
        static  void    basisFuns(int span,float u,int p,const floats& knots,floats& N)
        {
            N.assign(p + 1,0.0f);
            floats  left(p + 1,0.0f);
            floats  right(p + 1,0.0f);
            N[0]    =   1.0f;
            for (int j = 1; j <= p; ++j)
            {
                left[j]     =   u - knots[span + 1 - j];
                right[j]    =   knots[span + j] - u;
                float   saved   =   0.0f;
                for (int r = 0; r < j; ++r)
                {
                    const float denom   =   right[r + 1] + left[j - r];
                    const float temp    =   (std::abs(denom) > 1e-8f) ? (N[r] / denom) : 0.0f;
                    N[r]    =   saved + right[r + 1] * temp;
                    saved   =   left[j - r] * temp;
                }
                N[j]    =   saved;
            }
        }
        /// <summary>
        /// 取控制点
        /// </summary>
        /// <param name="row">V 方向行号</param>
        /// <param name="col">U 方向列号</param>
        /// <returns>控制点坐标</returns>
        float3  control(uint row,uint col) const
        {
            return  _param.controlPoints[(size_t)row * _cols + col];
        }
        /// <summary>
        /// 取控制点权重, 无权重表时返回 1
        /// </summary>
        /// <param name="row">V 方向行号</param>
        /// <param name="col">U 方向列号</param>
        /// <returns>控制点权重</returns>
        float   weight(uint row,uint col) const
        {
            if (_param.weights.size() != (size_t)_rows * (size_t)_cols)
                return  1.0f;
            return  _param.weights[(size_t)row * _cols + col];
        }
    protected:
        /// <summary>
        /// 参数快照(保证求值器生命周期独立)
        /// </summary>
        FEParamNurbsSurface     _param;
        /// <summary>
        /// 控制点行数(V 方向)
        /// </summary>
        uint                    _rows       =   0;
        /// <summary>
        /// 控制点列数(U 方向)
        /// </summary>
        uint                    _cols       =   0;
        /// <summary>
        /// U 方向实际次数
        /// </summary>
        uint                    _degreeU    =   0;
        /// <summary>
        /// V 方向实际次数
        /// </summary>
        uint                    _degreeV    =   0;
        /// <summary>
        /// U 方向参数下界
        /// </summary>
        float                   _uMin       =   0.0f;
        /// <summary>
        /// U 方向参数上界
        /// </summary>
        float                   _uMax       =   1.0f;
        /// <summary>
        /// V 方向参数下界
        /// </summary>
        float                   _vMin       =   0.0f;
        /// <summary>
        /// V 方向参数上界
        /// </summary>
        float                   _vMax       =   1.0f;
        /// <summary>
        /// U 方向节点向量
        /// </summary>
        floats                  _knotsU;
        /// <summary>
        /// V 方向节点向量
        /// </summary>
        floats                  _knotsV;
    };

    /// <summary>
    /// NURBS 曲面几何数据: 在规则参数网格上采样求值器
    /// </summary>
    class   FENurbsSurfaceImpl
    {
    public:
        /// <summary>
        /// 三角形索引
        /// </summary>
        uints       indices;
        /// <summary>
        /// 顶点位置数据(xyz 交错)
        /// </summary>
        floats      vertices;
        /// <summary>
        /// 顶点法线数据
        /// </summary>
        floats      normals;
        /// <summary>
        /// 顶点 UV 数据
        /// </summary>
        floats      uvs;
    public:
        /// <summary>
        /// 依据参数生成 NURBS 曲面网格并写入结果对象
        /// </summary>
        /// <param name="params">NURBS 曲面参数</param>
        /// <param name="result">输出几何数据</param>
        template<bool bNormal,bool bUV>
        static  void    build(const FEParamNurbsSurface& params,FENurbsSurfaceImpl& result)
        {
            build<bNormal,bUV>(params,result.vertices,result.normals,result.uvs,result.indices);
        }
        /// <summary>
        /// 依据参数生成 NURBS 曲面网格, 输出到指定的顶点/索引容器
        /// </summary>
        /// <param name="params">NURBS 曲面参数</param>
        /// <param name="vs">输出顶点位置</param>
        /// <param name="ns">输出顶点法线</param>
        /// <param name="us">输出顶点 UV</param>
        /// <param name="ids">输出三角形索引</param>
        template<bool bNormal,bool bUV>
        static  void    build(   const FEParamNurbsSurface& params
                                ,floats&    vs
                                ,floats&    ns
                                ,floats&    us
                                ,uints&     ids)
        {
            FENurbsSurface  surface(params);
            if (!surface.valid())
                return;

            const uint  segU    =   (std::max)(1u,params.segmentsU);
            const uint  segV    =   (std::max)(1u,params.segmentsV);

            /// 顶点: 外层为 V 方向, 内层为 U 方向
            for (uint iv = 0; iv <= segV; ++iv)
            {
                const float v   =   (float)(iv) / (float)(segV);
                for (uint iu = 0; iu <= segU; ++iu)
                {
                    const float u   =   (float)(iu) / (float)(segU);

                    const float3    p   =   surface.point(u,v);
                    vs.insert(vs.end(),{p.x,p.y,p.z});

                    if constexpr (bNormal)
                    {
                        const float3    n   =   surface.normal(u,v);
                        ns.insert(ns.end(),{n.x,n.y,n.z});
                    }
                    if constexpr (bUV)
                    {
                        us.insert(us.end(),{u,v});
                    }
                }
            }

            /// 索引: 相邻参数格组成四边形, 绕向与 cross(dPdu,dPdv) 一致
            const uint  rowLen  =   segU + 1;
            for (uint iv = 0; iv < segV; ++iv)
            {
                for (uint iu = 0; iu < segU; ++iu)
                {
                    const uint  a   =   iv * rowLen + iu;
                    const uint  b   =   a + 1;
                    const uint  c   =   a + rowLen;
                    const uint  d   =   c + 1;
                    ids.insert(ids.end(),{a,b,c});
                    ids.insert(ids.end(),{b,d,c});
                }
            }
        }
    };
}
