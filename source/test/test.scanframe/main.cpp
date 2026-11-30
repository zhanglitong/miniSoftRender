
#include    <cmath>
#include    <cstdio>
#include    "../../inc/fileFormat/FEScanFrame.hpp"

using   namespace   FE;

namespace
{
    int     g_failed    =   0;

    bool    nearlyEqual(double a,double b,double eps = 1e-10)
    {
        return  std::fabs(a - b) <= eps;
    }

    /// <summary>
    /// 模拟两级节点的变换链: 工程坐标下父子合并后的世界坐标，
    /// 与读取器换算后的引擎变换链结果必须一致(含单位、轴向与顶点换轴)
    /// </summary>
    void    checkComposition()
    {
        const   double  rootCenter[3]   =   {512345.5,3210987.25,12345.75};
        const   double  rootHalf[3]     =   {20000.0,18000.0,6000.0};
        const   double  childCenter[3]  =   {518000.0,3205000.0,12100.0};
        const   double  childHalf[3]    =   {2500.0,2200.0,800.0};
        const   double  v[3]            =   {0.5,-0.75,1.0};

        double  transRaw[3];
        double  scaleRaw[3];
        for (int k = 0; k < 3; ++k)
        {
            transRaw[k] =   (childCenter[k] - rootCenter[k]) / rootHalf[k];
            scaleRaw[k] =   childHalf[k] / rootHalf[k];
        }
        double  expectRaw[3];
        for (int k = 0; k < 3; ++k)
            expectRaw[k]    =   rootCenter[k] + rootHalf[k] * (transRaw[k] + scaleRaw[k] * v[k]);
        double  expect[3];
        FEScanFrame::point(expectRaw,expect);

        double  rootTrans[3];
        double  rootScale[3];
        double  childTrans[3];
        double  childScale[3];
        double  vertex[3];
        FEScanFrame::point(rootCenter,rootTrans);
        FEScanFrame::scale(rootHalf,rootScale);
        FEScanFrame::vector(transRaw,childTrans);
        FEScanFrame::axes(scaleRaw,childScale);
        FEScanFrame::vector(v,vertex);

        for (int k = 0; k < 3; ++k)
        {
            const   double  actual  =   rootTrans[k] + rootScale[k] * (childTrans[k] + childScale[k] * vertex[k]);
            if (!nearlyEqual(actual,expect[k],1e-9))
            {
                std::printf("[FAIL] composition axis%d: %.12f != %.12f\n",k,actual,expect[k]);
                ++g_failed;
            }
        }
    }
}

int     main(int ,char** )
{
    {
        const   double  src[3]      =   {1000.0,2000.0,3000.0};
        const   double  expect[3]   =   {1.0,3.0,-2.0};
        double          dst[3];
        FEScanFrame::point(src,dst);
        for (int k = 0; k < 3; ++k)
        {
            if (!nearlyEqual(dst[k],expect[k]))
            {
                std::printf("[FAIL] point axis%d: %f != %f\n",k,dst[k],expect[k]);
                ++g_failed;
            }
        }
    }
    {
        if (!nearlyEqual(FEScanFrame::length(2500.0),2.5))
        {
            std::printf("[FAIL] length\n");
            ++g_failed;
        }
    }
    {
        const   double  src[3]      =   {2.0,4.0,8.0};
        const   double  expect[3]   =   {2.0,8.0,4.0};
        double          dst[3];
        FEScanFrame::axes(src,dst);
        for (int k = 0; k < 3; ++k)
        {
            if (!nearlyEqual(dst[k],expect[k]))
            {
                std::printf("[FAIL] axes axis%d\n",k);
                ++g_failed;
            }
        }
    }
    {
        const   double  minIn[3]    =   {0.0,0.0,0.0};
        const   double  maxIn[3]    =   {1000.0,2000.0,3000.0};
        const   double  minExp[3]   =   {0.0,0.0,-2.0};
        const   double  maxExp[3]   =   {1.0,3.0,0.0};
        double          minOut[3];
        double          maxOut[3];
        FEScanFrame::bounds(minIn,maxIn,minOut,maxOut);
        for (int k = 0; k < 3; ++k)
        {
            if (!nearlyEqual(minOut[k],minExp[k]) || !nearlyEqual(maxOut[k],maxExp[k]))
            {
                std::printf("[FAIL] bounds axis%d\n",k);
                ++g_failed;
            }
        }
    }
    checkComposition();

    if (g_failed != 0)
    {
        std::printf("test.scanframe: %d check(s) failed\n",g_failed);
        return  1;
    }
    std::printf("test.scanframe: all checks passed\n");
    return  0;
}
