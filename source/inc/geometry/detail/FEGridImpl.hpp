#pragma     once

#include    "../../FEObject.h"
#include    "../../FEColor.hpp"

namespace   FE
{
    struct  FEParamGrid
    {
        /// <summary>
        /// 网格的总边长
        /// </summary>
        uint32_t    _size;
        /// <summary>
        /// 网格的等分数(横纵各划分为多少格)
        /// </summary>
        uint32_t    _divs;
        /// <summary>
        /// X 方向中心线的颜色
        /// </summary>
        Rgba8        _color1;
        /// <summary>
        /// XY 平面 Y 方向中心线的颜色
        /// </summary>
        Rgba8        _color2;
        /// <summary>
        /// XZ 平面 Z 方向中心线的颜色
        /// </summary>
        Rgba8        _color3;
        /// <summary>
        /// 普通网格线的颜色
        /// </summary>
        Rgba8       _color4;
        /// <summary>
        /// 网格所在平面: 0 为 XY 平面, 1 为 XZ 平面
        /// </summary>
        int         _dir    =   0;
    };

    /// <summary>
    /// 网格线几何数据: 按方向提取 XY 或 XZ 平面上的正交线段
    /// </summary>
    class   FEGridImpl
    {
    public:
        /// <summary>
        /// 顶点位置数据(每 2 个顶点组成一条线段)
        /// </summary>
        float3s     vertices;
        /// <summary>
        /// 顶点颜色数据(与顶点一一对应)
        /// </summary>
        Rgba8s      colors;

    public:
        /// <summary>
        /// 依据方向生成网格线段, 可选生成每条线段的颜色
        /// </summary>
        /// <param name="param">网格参数</param>
        /// <param name="result">输出几何数据</param>
        template<bool bColor>
        static  void    build(const FEParamGrid& param,FEGridImpl& result)
        {
            if (param._dir == 0)
            {
                result.vertices    =   extractXYLines(param);
                if constexpr (bColor)
                    result.colors  =   extractXYColor(param);
            }
            else if (param._dir == 1)
            {
                result.vertices    =   extractXZLines(param);
                if constexpr (bColor)
                    result.colors  =   extractXZColor(param);
            }
        }

        /// <summary>
        /// 获取 XY 平面的线段数据，两个点组成一个线段
        /// </summary>
        /// <param name="param">网格参数</param>
        /// <returns>线段端点列表</returns>
        static  float3s     extractXYLines(const FEParamGrid& param)
        {
            const auto  step    =   (float)(param._size) / (float)(param._divs);
            const auto  halfSize=   (float)(param._size) * 0.5f;
            float       k       =   -halfSize;
            uint32_t    nCnt    =   (param._divs + 1) * 4;
            float3s     verts(nCnt);

            for (uint32_t i = 0; i <= param._divs; i++)
            {
                verts[i*4 + 0]      =   {-halfSize, k,   0};
                verts[i*4 + 1]      =   {+halfSize, k,   0};

                verts[i*4 + 2]      =   {k, -halfSize,   0};
                verts[i*4 + 3]      =   {k, +halfSize,   0};

                k += step;
            }
            return  verts;
        }

        /// <summary>
        /// 获取 XZ 平面的线段数据，两个点组成一个线段
        /// </summary>
        /// <param name="param">网格参数</param>
        /// <returns>线段端点列表</returns>
        static  float3s     extractXZLines(const FEParamGrid& param)
        {
            const auto  step    =   (float)(param._size) / (float)(param._divs);
            const auto  halfSize=   (float)(param._size) * 0.5f;
            float       k       =   -halfSize;
            uint32_t    nCnt    =   (param._divs + 1) * 4;
            float3s     verts(nCnt);

            for (uint32_t i = 0; i <= param._divs; i++)
            {
                verts[i*4 + 0]      =   {-halfSize, 0,  k};
                verts[i*4 + 1]      =   {+halfSize, 0,  k};

                verts[i*4 + 2]      =   {k,  0, -halfSize};
                verts[i*4 + 3]      =   {k,  0, +halfSize};

                k += step;
            }
            return  verts;
        }

        /// <summary>
        /// 按位置生成 XY 平面线段颜色(中心线用 _color1/_color2, 其余用 _color4)
        /// </summary>
        /// <param name="param">网格参数</param>
        /// <returns>与线段端点一一对应的颜色列表</returns>
        static  Rgba8s      extractXYColor(const FEParamGrid& param)
        {
            const auto  center  =   param._divs / 2;
            uint32_t    nCnt    =   (param._divs + 1) * 4;
            Rgba8s      colors(nCnt);
            for (uint32_t i = 0; i <= param._divs; i++)
            {
                if (i == center)
                {
                    colors[i*4 + 0]     =   param._color1;
                    colors[i*4 + 1]     =   param._color1;

                    colors[i*4 + 2]     =   param._color2;
                    colors[i*4 + 3]     =   param._color2;
                }
                else
                {
                    colors[i*4 + 0]     =   param._color4;
                    colors[i*4 + 1]     =   param._color4;

                    colors[i*4 + 2]     =   param._color4;
                    colors[i*4 + 3]     =   param._color4;
                }
            }
            return  colors;
        }

        /// <summary>
        /// 按位置生成 XZ 平面线段颜色(中心线用 _color1/_color3, 其余用 _color4)
        /// </summary>
        /// <param name="param">网格参数</param>
        /// <returns>与线段端点一一对应的颜色列表</returns>
        static  Rgba8s      extractXZColor(const FEParamGrid& param)
        {
            const auto  center  =   param._divs / 2;
            uint32_t    nCnt    =   (param._divs + 1) * 4;
            Rgba8s      colors(nCnt);
            for (uint32_t i = 0; i <= param._divs; i++)
            {
                if (i == center)
                {
                    colors[i*4 + 0]     =   param._color1;
                    colors[i*4 + 1]     =   param._color1;

                    colors[i*4 + 2]     =   param._color3;
                    colors[i*4 + 3]     =   param._color3;
                }
                else
                {
                    colors[i*4 + 0]     =   param._color4;
                    colors[i*4 + 1]     =   param._color4;

                    colors[i*4 + 2]     =   param._color4;
                    colors[i*4 + 3]     =   param._color4;
                }
            }
            return  colors;
        }
    };
}
