#pragma     once

#include    "../../FEObject.h"
#include    "../../FEMath.hpp"
#include    "FEGeometryNormal.hpp"
#include    <algorithm>
#include    <limits>

namespace   FE
{
    /// <summary>
    /// 放样参数: 依次连接多个截面轮廓, 形成按截面渐变的曲面/体
    /// 各截面点数取最小值, 多余点忽略
    /// </summary>
    struct  FEParamLoft
    {
        /// <summary>
        /// 截面轮廓列表(每个截面是一圈 3D 点, 点数应一致)
        /// </summary>
        std::vector<float3s>    sections;
        /// <summary>
        /// 截面轮廓是否闭合(闭合为管状, 否则为带状)
        /// </summary>
        bool                    closedProfile   =   true;
        /// <summary>
        /// 是否把最后一个截面连接回首截面, 形成闭合放样
        /// </summary>
        bool                    closed          =   false;
    };

    /// <summary>
    /// 放样几何数据: 按顺序连接相邻截面的对应顶点
    /// </summary>
    class   FELoftImpl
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
        /// 依据参数生成放样网格并写入结果对象
        /// </summary>
        /// <param name="params">放样参数</param>
        /// <param name="result">输出几何数据</param>
        template<bool bNormal,bool bUV>
        static  void    build(const FEParamLoft& params,FELoftImpl& result)
        {
            build<bNormal,bUV>(params,result.vertices,result.normals,result.uvs,result.indices);
        }
        /// <summary>
        /// 依据参数生成放样网格, 输出到指定的顶点/索引容器
        /// </summary>
        /// <param name="params">放样参数</param>
        /// <param name="vs">输出顶点位置</param>
        /// <param name="ns">输出顶点法线</param>
        /// <param name="us">输出顶点 UV</param>
        /// <param name="ids">输出三角形索引</param>
        template<bool bNormal,bool bUV>
        static  void    build(   const FEParamLoft& params
                                ,floats&    vs
                                ,floats&    ns
                                ,floats&    us
                                ,uints&     ids)
        {
            const uint  sectionCount    =   (uint)params.sections.size();
            if (sectionCount < 2)
                return;

            /// 以最少的截面点数对齐, 避免越界
            uint    profileCount    =   (std::numeric_limits<uint>::max)();
            for (const auto& section : params.sections)
                profileCount    =   (std::min)(profileCount,(uint)section.size());
            if (profileCount < 2)
                return;

            const uint  ringCount   =   params.closedProfile ? profileCount + 1 : profileCount;
            const uint  ringTotal   =   params.closed ? sectionCount + 1 : sectionCount;

            /// 生成顶点: 外层为截面序号, 内层为截面上的点序号
            for (uint s = 0; s < ringTotal; ++s)
            {
                const auto& section =   params.sections[s % sectionCount];
                for (uint j = 0; j < ringCount; ++j)
                {
                    const float3&   p   =   section[j % profileCount];
                    vs.insert(vs.end(),{p.x,p.y,p.z});
                }
            }

            /// 索引: 相邻两个截面组成四边形
            for (uint s = 0; s + 1 < ringTotal; ++s)
            {
                for (uint j = 0; j + 1 < ringCount; ++j)
                {
                    const uint  a   =   s * ringCount + j;
                    const uint  b   =   (s + 1) * ringCount + j;
                    const uint  c   =   (s + 1) * ringCount + j + 1;
                    const uint  d   =   s * ringCount + j + 1;
                    ids.insert(ids.end(),{a,b,d});
                    ids.insert(ids.end(),{b,c,d});
                }
            }

            if constexpr (bUV)
            {
                for (uint s = 0; s < ringTotal; ++s)
                {
                    for (uint j = 0; j < ringCount; ++j)
                        us.insert(us.end(),{ (float)(s) / (float)(ringTotal - 1)
                                            ,(float)(j) / (float)(ringCount - 1) });
                }
            }

            if constexpr (bNormal)
            {
                computeSmoothNormals(vs,ids,ns);

                /// 闭合截面: 首尾两列顶点重合, 平均法线消除接缝
                if (params.closedProfile)
                {
                    for (uint s = 0; s < ringTotal; ++s)
                        averageNormal(ns,(s * ringCount) + 0,(s * ringCount) + ringCount - 1);
                }
                /// 闭合放样: 末截面与首截面重合, 平均法线消除接缝
                if (params.closed)
                {
                    for (uint j = 0; j < ringCount; ++j)
                        averageNormal(ns,j,((ringTotal - 1) * ringCount) + j);
                }
            }
        }
    protected:
        /// <summary>
        /// 平均两个顶点的法线并写回, 用于消除接缝处的法线突变
        /// </summary>
        /// <param name="ns">法线数据(xyz 交错)</param>
        /// <param name="v0">第一个顶点索引</param>
        /// <param name="v1">第二个顶点索引</param>
        static  void    averageNormal(floats& ns,uint v0,uint v1)
        {
            float3  n(ns[v0 * 3 + 0] + ns[v1 * 3 + 0]
                     ,ns[v0 * 3 + 1] + ns[v1 * 3 + 1]
                     ,ns[v0 * 3 + 2] + ns[v1 * 3 + 2]);
            const float len =   FE::length(n);
            n   =   (len > 1e-8f) ? (n / len) : float3(0,1,0);

            ns[v0 * 3 + 0]  =   n.x;
            ns[v0 * 3 + 1]  =   n.y;
            ns[v0 * 3 + 2]  =   n.z;
            ns[v1 * 3 + 0]  =   n.x;
            ns[v1 * 3 + 1]  =   n.y;
            ns[v1 * 3 + 2]  =   n.z;
        }
    };
}
