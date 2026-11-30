/// test.mesh.metrics
/// FEMesh::volume() / FEMesh::surfaceArea() 验证(纯 CPU, 不需要显卡):
///   用参数化几何体生成网格, 与解析公式对比
///   FEGeometryCylinder(圆柱/圆台/棱台) / FEGeometryCone(圆锥) / FEGeometryBox(长方体) / FEGeometrySphere(球体)
/// 返回 0 全部通过, 非 0 存在失败项

#include    <cstdio>
#include    <cmath>
#include    <algorithm>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/mesh/FEMesh.hpp"
#include    "../../inc/geometry/FEGeometryCylinder.hpp"
#include    "../../inc/geometry/FEGeometryCone.hpp"
#include    "../../inc/geometry/FEGeometryBox.hpp"
#include    "../../inc/geometry/FEGeometrySphere.hpp"

using   namespace   FE;

namespace
{
    int     g_pass  =   0;
    int     g_fail  =   0;

    void    check(bool ok,const char* label)
    {
        if (ok)     {   ++g_pass;   printf("[PASS] %s\n",label);    }
        else        {   ++g_fail;   printf("[FAIL] %s\n",label);    }
        fflush(stdout);
    }

    /// <summary>相对误差比较</summary>
    bool    nearRel(double actual,double expected,double tol)
    {
        const   double  denom   =   (std::max)(std::fabs(expected),1e-12);
        return  std::fabs(actual - expected) <= tol * denom;
    }

    const   Attrs   kPosOnly    =   {   FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT)   };

    /// <summary>生成网格后对比体积与表面积</summary>
    void    verify(const char* name,Mesh mesh,double expectVolume,double expectArea,double tol)
    {
        if (mesh == nullptr)
        {
            printf("[FAIL] %s: 网格生成失败\n",name);
            ++g_fail;
            return;
        }
        const   double  vol     =   mesh->volume();
        const   double  area    =   mesh->surfaceArea();
        const   double  errV    =   std::fabs(vol  - expectVolume) / (std::max)(std::fabs(expectVolume),1e-12);
        const   double  errA    =   std::fabs(area - expectArea  ) / (std::max)(std::fabs(expectArea  ),1e-12);
        const   bool    ok      =   (errV <= tol) && (errA <= tol);
        printf("[%s] %-8s volume=%.6f expected=%.6f (err=%.1e)  area=%.6f expected=%.6f (err=%.1e)\n",
               ok ? "PASS" : "FAIL",name,
               vol,expectVolume,errV,
               area,expectArea,errA);
        fflush(stdout);
        if (ok)     ++g_pass;
        else        ++g_fail;
    }

    /// <summary>正 n 边形(外接圆半径 r)的面积</summary>
    double  polyArea(double r,uint n)
    {
        return  0.5 * double(n) * r * r * std::sin(double(TWO_PI) / double(n));
    }

    /// <summary>正 n 边形棱柱/棱台体积: V = h/3 * (A0 + A1 + sqrt(A0*A1))</summary>
    double  frustumVolume(double r0,double r1,double h,uint n)
    {
        const   double  a0  =   polyArea(r0,n);
        const   double  a1  =   polyArea(r1,n);
        return  h / 3.0 * (a0 + a1 + std::sqrt(a0 * a1));
    }

    /// <summary>正 n 边形棱柱/棱台侧面积: 每个侧面为梯形, 斜高 sqrt(h^2 + (内切圆半径差)^2)</summary>
    double  frustumLateral(double r0,double r1,double h,uint n)
    {
        const   double  half    =   double(PI) / double(n);
        const   double  s0      =   2.0 * r0 * std::sin(half);
        const   double  s1      =   2.0 * r1 * std::sin(half);
        const   double  apothem =   std::cos(half);
        const   double  slant   =   std::sqrt(h * h + (r1 - r0) * apothem * (r1 - r0) * apothem);
        return  double(n) * 0.5 * (s0 + s1) * slant;
    }
}

int     main(int,char**)
{
    FEContext&  ctx =   FEContext::instance();
    printf("==== mesh volume / surfaceArea tests ====\n");

    /// 1. 圆柱: 半径 2, 高 5, 圆周 256 段
    {
        const   double  r   =   2.0;
        const   double  h   =   5.0;
        const   uint    n   =   256;
        FEGeometryCylinder  geo(ctx);
        geo.param().radiusTop       =   float(r);
        geo.param().radiusBottom    =   float(r);
        geo.param().height          =   float(h);
        geo.param().radialSegments  =   n;
        verify("圆柱",geo.triangular(kPosOnly)
              ,frustumVolume(r,r,h,n)
              ,frustumLateral(r,r,h,n) + 2.0 * polyArea(r,n)
              ,1e-4);
    }

    /// 2. 圆台: 下半径 2, 上半径 1, 高 4, 圆周 256 段
    {
        const   double  r0  =   2.0;
        const   double  r1  =   1.0;
        const   double  h   =   4.0;
        const   uint    n   =   256;
        FEGeometryCylinder  geo(ctx);
        geo.param().radiusBottom    =   float(r0);
        geo.param().radiusTop       =   float(r1);
        geo.param().height          =   float(h);
        geo.param().radialSegments  =   n;
        verify("圆台",geo.triangular(kPosOnly)
              ,frustumVolume(r0,r1,h,n)
              ,frustumLateral(r0,r1,h,n) + polyArea(r0,n) + polyArea(r1,n)
              ,1e-4);
    }

    /// 3. 圆锥: 底半径 2, 高 5, 圆周 256 段
    {
        const   double  r   =   2.0;
        const   double  h   =   5.0;
        const   uint    n   =   256;
        FEGeometryCone  geo(ctx);
        geo.param().radiusBottom    =   float(r);
        geo.param().height          =   float(h);
        geo.param().radialSegments  =   n;
        verify("圆锥",geo.triangular(kPosOnly)
              ,frustumVolume(r,0.0,h,n)
              ,frustumLateral(r,0.0,h,n) + polyArea(r,n)
              ,1e-4);
    }

    /// 4. 长方体: 3 x 4 x 5
    {
        FEGeometryBox   geo(ctx);
        geo.param()._size   =   float3(3.0f,4.0f,5.0f);
        geo.param()._segs   =   uint3(1,1,1);
        verify("长方体",geo.triangular(kPosOnly)
              ,3.0 * 4.0 * 5.0
              ,2.0 * (3.0 * 4.0 + 3.0 * 5.0 + 4.0 * 5.0)
              ,1e-4);
    }

    /// 5. 棱台: 正四棱台(圆周 4 段), 下半径 2, 上半径 1, 高 3
    {
        const   double  r0  =   2.0;
        const   double  r1  =   1.0;
        const   double  h   =   3.0;
        const   uint    n   =   4;
        FEGeometryCylinder  geo(ctx);
        geo.param().radiusBottom    =   float(r0);
        geo.param().radiusTop       =   float(r1);
        geo.param().height          =   float(h);
        geo.param().radialSegments  =   n;
        verify("棱台",geo.triangular(kPosOnly)
              ,frustumVolume(r0,r1,h,n)
              ,frustumLateral(r0,r1,h,n) + polyArea(r0,n) + polyArea(r1,n)
              ,1e-4);
    }

    /// 6. 球体: 半径 1.5, 解析公式对比(离散误差 O(1/n^2))
    {
        const   double  r   =   1.5;
        FEGeometrySphere    geo(ctx);
        geo.param().radius          =   float(r);
        geo.param().widthSegments   =   256;
        geo.param().heightSegments  =   128;
        verify("球体",geo.triangular(kPosOnly)
              ,4.0 / 3.0 * double(PI) * r * r * r
              ,4.0 * double(PI) * r * r
              ,2e-3);
    }

    /// 非法输入: 无位置属性时返回 0
    {
        check(std::fabs(FEMesh(ctx).volume()) < 1e-9 && std::fabs(FEMesh(ctx).surfaceArea()) < 1e-9,
              "空网格 volume/surfaceArea 返回 0");
    }

    printf("==== summary: %d passed, %d failed ====\n",g_pass,g_fail);
    return  g_fail == 0 ? 0 : 1;
}
