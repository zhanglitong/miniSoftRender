#pragma     once
#include    "../../FEObject.h"
#include    "../../FEMath.hpp"

namespace   FE
{
    /// <summary>
    /// 圆台体参数 (Frustum with offset and tilt)
    /// </summary>
    struct  FEParamPRCN
    {
        /// <summary>
        /// 下表面圆半径
        /// </summary>
        float   bottomRadius     =   1.0f;
        /// <summary>
        /// 上表面圆半径
        /// </summary>
        float   topRadius        =   0.8f;
        /// <summary>
        /// 高度
        /// </summary>
        float   height           =   1.0f;
        /// <summary>
        /// 上表面圆心 X 方向偏移
        /// </summary>
        float   xOffset          =   0.0f;
        /// <summary>
        /// 上表面圆心 Y 方向偏移
        /// </summary>
        float   yOffset          =   0.0f;
        /// <summary>
        /// 下表面与 X 轴偏角(弧度)
        /// </summary>
        float   bottomTiltX      =   0.0f;
        /// <summary>
        /// 下表面与 Y 轴偏角(弧度)
        /// </summary>
        float   bottomTiltY      =   0.0f;
        /// <summary>
        /// 上表面与 X 轴偏角(弧度)
        /// </summary>
        float   topTiltX         =   0.0f;
        /// <summary>
        /// 上表面与 Y 轴偏角(弧度)
        /// </summary>
        float   topTiltY         =   0.0f;
        /// <summary>
        /// 圆周分段数
        /// </summary>
        uint    radialSegments   =   32;
    };

    /// <summary>
    /// 圆台体几何数据: 上下表面可各自倾斜, 上表面圆心可偏移
    /// </summary>
    class   FEPRCNImpl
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
        /// 依据上下半径、偏移与倾斜参数生成圆台体网格
        /// </summary>
        /// <param name="params">圆台体参数</param>
        /// <param name="result">输出几何数据</param>
        template<bool bNormal,bool bUV>
        static  void    build(const FEParamPRCN& params,FEPRCNImpl& result)
        {
            auto&   vs      =   result.vertices;
            auto&   ns      =   result.normals;
            auto&   us      =   result.uvs;
            auto&   ids     =   result.indices;

            const uint  segs    =   std::max(params.radialSegments, 3u);
            const float halfH   =   params.height * 0.5f;

            auto    botRot  =   tiltRotation(params.bottomTiltX, params.bottomTiltY);
            auto    topRot  =   tiltRotation(params.topTiltX, params.topTiltY);

            uint    index   =   0;
            std::vector<uint> sideBotIdx(segs + 1), sideTopIdx(segs + 1);
            std::vector<uint> capBotIdx(segs + 1), capTopIdx(segs + 1);

            /// <summary>
            /// 侧面法线斜率: (bottomRadius - topRadius) / height
            /// </summary>
            float   sideY   =   (params.bottomRadius - params.topRadius) / params.height;

            for (uint i = 0; i <= segs; ++i)
            {
                float   t       =   (float)i / (float)segs;
                float   theta   =   t * float(TWO_PI);
                float   ct      =   std::cos(theta);
                float   st      =   std::sin(theta);

                /// 底面位置
                float3  bp(ct * params.bottomRadius, -halfH, st * params.bottomRadius);
                bp      =   botRot * bp;
                /// 顶面位置
                float3  tp(ct * params.topRadius + params.xOffset, halfH, st * params.topRadius + params.yOffset);
                tp      =   topRot * tp + float3(params.xOffset, 0, params.yOffset) - topRot * float3(params.xOffset, 0, params.yOffset);

                /// 侧面法线 (径向 + 斜率)
                float3  sideNor =   FE::normalize(float3(ct, sideY, st));

                /// 侧面底顶点 (径向法线)
                vs.insert(vs.end(),{bp.x, bp.y, bp.z});
                if constexpr (bNormal) ns.insert(ns.end(),{sideNor.x, sideNor.y, sideNor.z});
                if constexpr (bUV)     us.insert(us.end(),{t, 0});
                sideBotIdx[i]   =   index++;

                /// 侧面顶顶点 (径向法线)
                vs.insert(vs.end(),{tp.x, tp.y, tp.z});
                if constexpr (bNormal) ns.insert(ns.end(),{sideNor.x, sideNor.y, sideNor.z});
                if constexpr (bUV)     us.insert(us.end(),{t, 1});
                sideTopIdx[i]   =   index++;

                /// 封口底顶点 (法线朝下)
                float3  bn  =   botRot * float3(0, -1, 0);
                vs.insert(vs.end(),{bp.x, bp.y, bp.z});
                if constexpr (bNormal) ns.insert(ns.end(),{bn.x, bn.y, bn.z});
                if constexpr (bUV)     us.insert(us.end(),{t, 0});
                capBotIdx[i]   =   index++;

                /// 封口顶顶点 (法线朝上)
                float3  tn  =   topRot * float3(0, 1, 0);
                vs.insert(vs.end(),{tp.x, tp.y, tp.z});
                if constexpr (bNormal) ns.insert(ns.end(),{tn.x, tn.y, tn.z});
                if constexpr (bUV)     us.insert(us.end(),{t, 1});
                capTopIdx[i]   =   index++;
            }

            /// 侧面
            for (uint i = 0; i < segs; ++i)
            {
                uint    b0 = sideBotIdx[i], b1 = sideBotIdx[i+1];
                uint    t0 = sideTopIdx[i], t1 = sideTopIdx[i+1];
                ids.insert(ids.end(),{b0, t0, b1});
                ids.insert(ids.end(),{b1, t0, t1});
            }

            /// <summary>
            /// 底面封口
            /// </summary>
            uint    botCenter = index;
            vs.insert(vs.end(),{0, -halfH, 0});
            if constexpr (bNormal) ns.insert(ns.end(),{0, -1, 0});
            if constexpr (bUV)     us.insert(us.end(),{0.5f, 0.5f});
            index++;
            for (uint i = 0; i < segs; ++i)
            {
                ids.insert(ids.end(),{botCenter, capBotIdx[i], capBotIdx[i+1]});
            }

            /// <summary>
            /// 顶面封口
            /// </summary>
            uint    topCenter = index;
            vs.insert(vs.end(),{params.xOffset, halfH, params.yOffset});
            if constexpr (bNormal) ns.insert(ns.end(),{0, 1, 0});
            if constexpr (bUV)     us.insert(us.end(),{0.5f, 0.5f});
            index++;
            for (uint i = 0; i < segs; ++i)
            {
                ids.insert(ids.end(),{topCenter, capTopIdx[i+1], capTopIdx[i]});
            }
        }
        /// <summary>
        /// 生成圆台体线框: 侧面每个圆周分段一条母线, 顶/底封口按圆周分段数连成圆环
        /// </summary>
        /// <param name="params">圆台体参数</param>
        /// <param name="result">输出几何数据</param>
        static  void    buildEdge(const FEParamPRCN& params,FEPRCNImpl& result)
        {
            auto&   vs      =   result.vertices;
            auto&   indices =   result.indices;

            const   uint    segs    =   std::max(params.radialSegments, 3u);
            const   float   halfH   =   params.height * 0.5f;

            const   auto    botRot  =   tiltRotation(params.bottomTiltX, params.bottomTiltY);
            const   auto    topRot  =   tiltRotation(params.topTiltX, params.topTiltY);
            const   float3  offset  (params.xOffset, 0, params.yOffset);

            /// 半径为 0 的一端退化为尖顶, 只生成一个顶点
            const   bool    hasBottom   =   params.bottomRadius > 0;
            const   bool    hasTop      =   params.topRadius    > 0;

            /// 底圈顶点: 圆环先按底面倾角旋转
            if (hasBottom)
            {
                for (uint i = 0; i < segs; ++i)
                {
                    const   auto    theta   =   ((float)i / (float)segs) * float(TWO_PI);
                    const   auto    bp      =   botRot * float3(std::cos(theta) * params.bottomRadius, -halfH, std::sin(theta) * params.bottomRadius);
                    vs.insert(vs.end(), {bp.x, bp.y, bp.z});
                }
            }
            else
            {
                const   auto    bp      =   botRot * float3(0.0f, -halfH, 0.0f);
                vs.insert(vs.end(), {bp.x, bp.y, bp.z});
            }
            const   uint    topBase     =   uint(vs.size() / 3);

            /// 顶圈顶点: 先加上表面圆心偏移, 再按顶面倾角旋转, 与网格生成保持一致
            if (hasTop)
            {
                for (uint i = 0; i < segs; ++i)
                {
                    const   auto    theta   =   ((float)i / (float)segs) * float(TWO_PI);
                    auto            tp      =   float3(  std::cos(theta) * params.topRadius + params.xOffset
                                                      ,  halfH
                                                      ,  std::sin(theta) * params.topRadius + params.yOffset);
                    tp  =   topRot * tp + offset - topRot * offset;
                    vs.insert(vs.end(), {tp.x, tp.y, tp.z});
                }
            }
            else
            {
                auto            tp      =   float3(params.xOffset, halfH, params.yOffset);
                tp  =   topRot * tp + offset - topRot * offset;
                vs.insert(vs.end(), {tp.x, tp.y, tp.z});
            }

            /// 侧面母线: 底圈顶点与顶圈对应顶点相连(尖顶共用同一个顶点)
            for (uint i = 0; i < segs; ++i)
            {
                const   uint    bottomIndex =   hasBottom ? i : 0;
                const   uint    topIndex    =   hasTop ? (topBase + i) : topBase;
                indices.insert(indices.end(), {bottomIndex, topIndex});
            }

            /// 顶/底封口圆环: 相邻顶点相连并首尾闭合
            for (uint ring = 0; ring < 2; ++ring)
            {
                if ((ring == 0) ? (!hasBottom) : (!hasTop))
                    continue;
                const   uint    base    =   (ring == 0) ? 0 : topBase;
                for (uint i = 0; i < segs; ++i)
                    indices.insert(indices.end(), {base + i, base + (i + 1) % segs});
            }
        }
    protected:
        /// <summary>
        /// 计算封口倾斜旋转: 先绕 X 轴旋转 tiltX, 再绕 Y 轴旋转 tiltY
        /// </summary>
        /// <param name="tiltX">X 轴偏角(弧度)</param>
        /// <param name="tiltY">Y 轴偏角(弧度)</param>
        /// <returns>倾斜旋转四元数</returns>
        static  glm::quat   tiltRotation(float tiltX,float tiltY)
        {
            auto    rx  =   glm::angleAxis(tiltX, float3(1,0,0));
            /// Y 轴偏角用绕 Y 轴旋转实现, 与网格生成的旋转顺序保持一致
            auto    ry  =   glm::angleAxis(tiltY, float3(0,1,0));
            return  ry * rx;
        }
    };
}
