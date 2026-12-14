/// test.mesh.primitive
/// 几何体识别测试(纯 CPU,不需要显卡):
///   1. 平面
///   2. 长方体(含逐面拆分顶点、任意旋转)
///   3. 球体
///   4. 圆柱 / 圆锥 / 圆台
///   5. 矩形棱台 / 矩形棱锥 / 六棱柱 / 圆管 / 球冠
///   6. 退化:正方形棱柱 -> 长方体,八棱柱 -> 圆柱,近等半径圆台 -> 圆柱
///   7. 反例:圆环、双体合一、半球 -> 未识别
///   8. 场景统计报告

#include    <cstdio>
#include    <cmath>
#include    <algorithm>
#include    <string>
#include    <vector>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/mesh/FEMesh.hpp"
#include    "../../inc/mesh/FEMeshBuilder.hpp"
#include    "../../inc/mesh/FEDrawElementUint8.hpp"
#include    "../../inc/mesh/FEDrawElementUint16.hpp"
#include    "../../inc/mesh/FEDrawElementUint32.hpp"
#include    "../../inc/mesh/FEPrimitiveShape.hpp"
#include    "../../inc/node/FENode.hpp"

using   namespace   FE;

namespace
{
    const   double  kPi =   3.14159265358979323846;

    int     g_pass  =   0;
    int     g_fail  =   0;

    void    check(bool ok,const char* label)
    {
        if (ok)     {   ++  g_pass;     printf("[PASS] %s\n",label);    }
        else        {   ++  g_fail;     printf("[FAIL] %s\n",label);    }
        fflush(stdout);
    }

    bool    nearly(double a,double b,double eps = 1e-4)
    {
        return  std::fabs(a - b) <= eps * std::max(1.0,std::max(std::fabs(a),std::fabs(b)));
    }

    /// <summary>
    /// 仅位置属性的三角网格(刻意不提供法线,验证识别只依赖几何)
    /// </summary>
    Mesh    build(FEContext& ctx,const floats& poss,const uints& indices)
    {
        const   Attrs   attrs   =   {
            FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT)
        };
        return  FEMeshBuilder::makeMesh(ctx,attrs,poss,floats(),Rgba8s(),floats(),indices);
    }

    /// <summary>
    /// 校验索引位宽与取值:存储层必须按取值范围选最小位宽,且取值不得被截断
    /// </summary>
    /// <param name="ctx">上下文对象</param>
    /// <param name="indices">源索引数据</param>
    /// <param name="expect">期望的绘制方式(索引位宽)</param>
    /// <param name="label">用例名称</param>
    void    checkIndexWidth(FEContext& ctx,const uints& indices,EDrawType expect,const char* label)
    {
        floats  poss;
        for (size_t i = 0; i < indices.size(); ++i)
        {
            poss.push_back(float(i));
            poss.push_back(0.0f);
            poss.push_back(0.0f);
        }
        Mesh    mesh    =   build(ctx,poss,indices);
        bool    ok      =   mesh != nullptr && mesh->primitives().size() == 1;
        if (ok)
        {
            auto    pri =   mesh->primitives().front();
            ok  =   pri != nullptr && pri->type() == expect;
            uint32s values;
            if (ok)
            {
                switch (pri->type())
                {
                case DRAW_ELEMENT_UINT8:
                    {
                        auto*   draw    =   pri->as<FEDrawElementUint8>();
                        ok  =   draw != nullptr && draw->count() == uint(indices.size());
                        for (uint i = 0; ok && i < draw->count(); ++i)
                            values.push_back(draw->index()[i]);
                    }
                    break;
                case DRAW_ELEMENT_UINT16:
                    {
                        auto*   draw    =   pri->as<FEDrawElementUint16>();
                        ok  =   draw != nullptr && draw->count() == uint(indices.size());
                        for (uint i = 0; ok && i < draw->count(); ++i)
                            values.push_back(draw->index()[i]);
                    }
                    break;
                case DRAW_ELEMENT_UINT32:
                    {
                        auto*   draw    =   pri->as<FEDrawElementUint32>();
                        ok  =   draw != nullptr && draw->count() == uint(indices.size());
                        for (uint i = 0; ok && i < draw->count(); ++i)
                            values.push_back(draw->index()[i]);
                    }
                    break;
                default:
                    ok  =   false;
                    break;
                }
            }
            ok  =   ok && values.size() == indices.size();
            for (size_t i = 0; ok && i < indices.size(); ++i)
                ok  =   values[i] == indices[i];
        }
        check(ok,label);
    }

    /// <summary>
    /// 24 个顶点的长方体(每个面 4 个顶点,验证焊接),可施加旋转/平移
    /// </summary>
    Mesh    makeBox(FEContext& ctx,double ex,double ey,double ez,
                    const double R[9] = nullptr,const double t[3] = nullptr)
    {
        const   double  face[6][4][3]   =   {
            {   {  ex,-ey,-ez },{  ex, ey,-ez },{  ex, ey, ez },{  ex,-ey, ez } },
            {   { -ex,-ey,-ez },{ -ex,-ey, ez },{ -ex, ey, ez },{ -ex, ey,-ez } },
            {   { -ex, ey,-ez },{  ex, ey,-ez },{  ex, ey, ez },{ -ex, ey, ez } },
            {   { -ex,-ey,-ez },{ -ex,-ey, ez },{  ex,-ey, ez },{  ex,-ey,-ez } },
            {   { -ex,-ey, ez },{  ex,-ey, ez },{  ex, ey, ez },{ -ex, ey, ez } },
            {   { -ex,-ey,-ez },{ -ex, ey,-ez },{  ex, ey,-ez },{  ex,-ey,-ez } }
        };

        floats  poss;
        uints   indices;
        for (int f = 0; f < 6; ++f)
        {
            const   uint  base    =   uint(poss.size() / 3);
            for (int k = 0; k < 4; ++k)
            {
                double  p[3]    =   { face[f][k][0],face[f][k][1],face[f][k][2] };
                if (R != nullptr)
                {
                    const   double  q[3]    =   {   R[0]*p[0] + R[1]*p[1] + R[2]*p[2],
                                                    R[3]*p[0] + R[4]*p[1] + R[5]*p[2],
                                                    R[6]*p[0] + R[7]*p[1] + R[8]*p[2] };
                    p[0] = q[0];    p[1] = q[1];    p[2] = q[2];
                }
                if (t != nullptr)
                {
                    p[0] += t[0];   p[1] += t[1];   p[2] += t[2];
                }
                poss.push_back(float(p[0]));
                poss.push_back(float(p[1]));
                poss.push_back(float(p[2]));
            }
            indices.push_back(base + 0);
            indices.push_back(base + 1);
            indices.push_back(base + 2);
            indices.push_back(base + 0);
            indices.push_back(base + 2);
            indices.push_back(base + 3);
        }
        return  build(ctx,poss,indices);
    }

    /// <summary>
    /// 旋转体:底半径 r0,顶半径 r1(<=0 表示圆锥),高 h,seg 段
    /// 轴为 +Z,几何中心在原点
    /// </summary>
    Mesh    makeRevolution(FEContext& ctx,double r0,double r1,double h,int seg)
    {
        floats  poss;
        uints   indices;
        const   double  z0  =   -h * 0.5;
        const   double  z1  =   h * 0.5;
        const   bool    isCone  =   (r1 <= 0.0);

        for (int i = 0; i < seg; ++i)
        {
            const   double  a   =   2.0 * kPi * double(i) / double(seg);
            poss.push_back(float(r0 * std::cos(a)));
            poss.push_back(float(r0 * std::sin(a)));
            poss.push_back(float(z0));
        }

        uint    topBase =   0;
        if (!isCone)
        {
            topBase =   uint(poss.size() / 3);
            for (int i = 0; i < seg; ++i)
            {
                const   double  a   =   2.0 * kPi * double(i) / double(seg);
                poss.push_back(float(r1 * std::cos(a)));
                poss.push_back(float(r1 * std::sin(a)));
                poss.push_back(float(z1));
            }
        }

        /// 顶点索引:圆锥顶端单独一个点
        uint    apex    =   0;
        if (isCone)
        {
            apex    =   uint(poss.size() / 3);
            poss.push_back(0.0f);
            poss.push_back(0.0f);
            poss.push_back(float(z1));
        }

        /// 侧面
        for (int i = 0; i < seg; ++i)
        {
            const   uint    b0  =   uint(i);
            const   uint    b1  =   uint((i + 1) % seg);
            const   uint    t0  =   isCone ? apex : topBase + uint(i);
            const   uint    t1  =   isCone ? apex : topBase + uint((i + 1) % seg);
            indices.push_back(b0);
            indices.push_back(b1);
            indices.push_back(t1);
            if (!isCone)
            {
                indices.push_back(b0);
                indices.push_back(t1);
                indices.push_back(t0);
            }
        }

        /// 底盖
        const   uint    bottomCenter    =   uint(poss.size() / 3);
        poss.push_back(0.0f);
        poss.push_back(0.0f);
        poss.push_back(float(z0));
        for (int i = 0; i < seg; ++i)
        {
            indices.push_back(bottomCenter);
            indices.push_back(uint((i + 1) % seg));
            indices.push_back(uint(i));
        }

        /// 顶盖(圆台/圆柱)
        if (!isCone)
        {
            const   uint    topCenter   =   uint(poss.size() / 3);
            poss.push_back(0.0f);
            poss.push_back(0.0f);
            poss.push_back(float(z1));
            for (int i = 0; i < seg; ++i)
            {
                indices.push_back(topCenter);
                indices.push_back(topBase + uint(i));
                indices.push_back(topBase + uint((i + 1) % seg));
            }
        }
        return  build(ctx,poss,indices);
    }

    /// <summary>
    /// UV 球
    /// </summary>
    Mesh    makeSphere(FEContext& ctx,double radius,int slices,int stacks)
    {
        floats  poss;
        uints   indices;
        for (int j = 0; j <= stacks; ++j)
        {
            const   double  phi =   kPi * double(j) / double(stacks);
            const   double  z   =   radius * std::cos(phi);
            const   double  rr  =   radius * std::sin(phi);
            for (int i = 0; i < slices; ++i)
            {
                const   double  th  =   2.0 * kPi * double(i) / double(slices);
                poss.push_back(float(rr * std::cos(th)));
                poss.push_back(float(rr * std::sin(th)));
                poss.push_back(float(z));
            }
        }
        for (int j = 0; j < stacks; ++j)
        {
            for (int i = 0; i < slices; ++i)
            {
                const   uint    a   =   uint(j * slices + i);
                const   uint    b   =   uint(j * slices + (i + 1) % slices);
                const   uint    c   =   uint((j + 1) * slices + i);
                const   uint    d   =   uint((j + 1) * slices + (i + 1) % slices);
                indices.push_back(a);
                indices.push_back(b);
                indices.push_back(d);
                indices.push_back(a);
                indices.push_back(d);
                indices.push_back(c);
            }
        }
        return  build(ctx,poss,indices);
    }

    /// <summary>
    /// 圆环(反例:不能识别成任何基本体)
    /// </summary>
    Mesh    makeTorus(FEContext& ctx,double major,double minor,int maj,int min)
    {
        floats  poss;
        uints   indices;
        for (int j = 0; j < maj; ++j)
        {
            const   double  u   =   2.0 * kPi * double(j) / double(maj);
            for (int i = 0; i < min; ++i)
            {
                const   double  v   =   2.0 * kPi * double(i) / double(min);
                const   double  r   =   major + minor * std::cos(v);
                poss.push_back(float(r * std::cos(u)));
                poss.push_back(float(r * std::sin(u)));
                poss.push_back(float(minor * std::sin(v)));
            }
        }
        for (int j = 0; j < maj; ++j)
        {
            for (int i = 0; i < min; ++i)
            {
                const   uint    a   =   uint(j * min + i);
                const   uint    b   =   uint(((j + 1) % maj) * min + i);
                const   uint    c   =   uint(((j + 1) % maj) * min + (i + 1) % min);
                const   uint    d   =   uint(j * min + (i + 1) % min);
                indices.push_back(a);
                indices.push_back(b);
                indices.push_back(c);
                indices.push_back(a);
                indices.push_back(c);
                indices.push_back(d);
            }
        }
        return  build(ctx,poss,indices);
    }

    /// <summary>
    /// 两个分离的长方体合成一个网格(反例:不是单一基本体)
    /// </summary>
    Mesh    makeTwoBoxes(FEContext& ctx)
    {
        floats  poss;
        uints   indices;
        for (int k = 0; k < 2; ++k)
        {
            const   double  offset  =   (k == 0) ? -6.0 : 6.0;
            const   uint    base    =   uint(poss.size() / 3);
            for (int v = 0; v < 8; ++v)
            {
                poss.push_back(float(offset + ((v & 1) ? 0.5 : -0.5)));
                poss.push_back(float((v & 2) ? 0.5 : -0.5));
                poss.push_back(float((v & 4) ? 1.0 : -1.0));
            }
            static  const   uint    cube[36]    =   {
                0,1,3, 0,3,2,  4,6,7, 4,7,5,
                0,4,5, 0,5,1,  2,3,7, 2,7,6,
                0,2,6, 0,6,4,  1,5,7, 1,7,3
            };
            for (uint v : cube)
                indices.push_back(base + v);
        }
        return  build(ctx,poss,indices);
    }

    /// <summary>
    /// 半球(反例:开放网格,不是完整球体)
    /// </summary>
    Mesh    makeHemisphere(FEContext& ctx,double radius,int slices,int stacks)
    {
        floats  poss;
        uints   indices;
        for (int j = 0; j <= stacks / 2; ++j)
        {
            const   double  phi =   kPi * double(j) / double(stacks);
            const   double  z   =   radius * std::cos(phi);
            const   double  rr  =   radius * std::sin(phi);
            for (int i = 0; i < slices; ++i)
            {
                const   double  th  =   2.0 * kPi * double(i) / double(slices);
                poss.push_back(float(rr * std::cos(th)));
                poss.push_back(float(rr * std::sin(th)));
                poss.push_back(float(z));
            }
        }
        for (int j = 0; j < stacks / 2; ++j)
        {
            for (int i = 0; i < slices; ++i)
            {
                const   uint    a   =   uint(j * slices + i);
                const   uint    b   =   uint(j * slices + (i + 1) % slices);
                const   uint    c   =   uint((j + 1) * slices + i);
                const   uint    d   =   uint((j + 1) * slices + (i + 1) % slices);
                indices.push_back(a);
                indices.push_back(b);
                indices.push_back(d);
                indices.push_back(a);
                indices.push_back(d);
                indices.push_back(c);
            }
        }
        return  build(ctx,poss,indices);
    }

    /// <summary>
    /// 矩形棱台:上下矩形可不同尺寸/偏移,6 个四边形面
    /// </summary>
    Mesh    makeRectFrustum(FEContext& ctx,double bx,double by,double tx,double ty,double h,
                            double ox = 0.0,double oy = 0.0)
    {
        const   double  z0  =   -h * 0.5;
        const   double  z1  =   h * 0.5;
        const   double  p[8][3] =   {
            { -bx,-by,z0 },{  bx,-by,z0 },{  bx, by,z0 },{ -bx, by,z0 },
            { -tx+ox,-ty+oy,z1 },{  tx+ox,-ty+oy,z1 },{  tx+ox, ty+oy,z1 },{ -tx+ox, ty+oy,z1 }
        };
        static  const   uint    faces[6][4] =   {
            { 0,1,2,3 },{ 4,5,6,7 },
            { 0,1,5,4 },{ 1,2,6,5 },{ 2,3,7,6 },{ 3,0,4,7 }
        };

        floats  poss;
        uints   indices;
        for (int i = 0; i < 8; ++i)
        {
            poss.push_back(float(p[i][0]));
            poss.push_back(float(p[i][1]));
            poss.push_back(float(p[i][2]));
        }
        for (int f = 0; f < 6; ++f)
        {
            const   uint    a   =   faces[f][0];
            const   uint    b   =   faces[f][1];
            const   uint    c   =   faces[f][2];
            const   uint    d   =   faces[f][3];
            indices.push_back(a);
            indices.push_back(b);
            indices.push_back(c);
            indices.push_back(a);
            indices.push_back(c);
            indices.push_back(d);
        }
        return  build(ctx,poss,indices);
    }

    /// <summary>
    /// 矩形棱锥:矩形底面 + 4 个三角侧面
    /// </summary>
    Mesh    makePyramid(FEContext& ctx,double bx,double by,double h,double ox = 0.0,double oy = 0.0)
    {
        const   double  z0  =   -h * 0.5;
        const   double  p[5][3] =   {
            { -bx,-by,z0 },{  bx,-by,z0 },{  bx, by,z0 },{ -bx, by,z0 },
            {  ox, oy, h * 0.5 }
        };

        floats  poss;
        uints   indices;
        for (int i = 0; i < 5; ++i)
        {
            poss.push_back(float(p[i][0]));
            poss.push_back(float(p[i][1]));
            poss.push_back(float(p[i][2]));
        }
        const   uint    tris[6][3]  =   {
            { 0,1,2 },{ 0,2,3 },
            { 0,1,4 },{ 1,2,4 },{ 2,3,4 },{ 3,0,4 }
        };
        for (int t = 0; t < 6; ++t)
        {
            for (int k = 0; k < 3; ++k)
                indices.push_back(tris[t][k]);
        }
        return  build(ctx,poss,indices);
    }

    /// <summary>
    /// 正棱柱:上下正多边形 + 四边形侧面
    /// </summary>
    Mesh    makePrism(FEContext& ctx,int sides,double radius,double height)
    {
        floats  poss;
        uints   indices;
        const   double  z0  =   -height * 0.5;
        const   double  z1  =   height * 0.5;

        for (int layer = 0; layer < 2; ++layer)
        {
            const   double  z   =   (layer == 0) ? z0 : z1;
            for (int i = 0; i < sides; ++i)
            {
                const   double  a   =   2.0 * kPi * double(i) / double(sides);
                poss.push_back(float(radius * std::cos(a)));
                poss.push_back(float(radius * std::sin(a)));
                poss.push_back(float(z));
            }
        }

        for (int i = 0; i < sides; ++i)
        {
            const   uint    b0  =   uint(i);
            const   uint    b1  =   uint((i + 1) % sides);
            const   uint    t0  =   uint(sides + i);
            const   uint    t1  =   uint(sides + (i + 1) % sides);
            indices.push_back(b0);
            indices.push_back(b1);
            indices.push_back(t1);
            indices.push_back(b0);
            indices.push_back(t1);
            indices.push_back(t0);
        }

        for (int i = 1; i + 1 < sides; ++i)
        {
            indices.push_back(0);
            indices.push_back(uint(i + 1));
            indices.push_back(uint(i));
            indices.push_back(uint(sides));
            indices.push_back(uint(sides + i));
            indices.push_back(uint(sides + i + 1));
        }
        return  build(ctx,poss,indices);
    }

    /// <summary>
    /// 圆管:内外两层圆柱 + 环形端面
    /// </summary>
    Mesh    makeTube(FEContext& ctx,double rIn,double rOut,double height,int seg)
    {
        floats  poss;
        uints   indices;
        const   double  z0  =   -height * 0.5;
        const   double  z1  =   height * 0.5;

        for (int layer = 0; layer < 4; ++layer)
        {
            const   bool    inner   =   (layer % 2) == 0;
            const   double  r       =   inner ? rIn : rOut;
            const   double  z       =   (layer < 2) ? z0 : z1;
            for (int i = 0; i < seg; ++i)
            {
                const   double  a   =   2.0 * kPi * double(i) / double(seg);
                poss.push_back(float(r * std::cos(a)));
                poss.push_back(float(r * std::sin(a)));
                poss.push_back(float(z));
            }
        }

        for (int i = 0; i < seg; ++i)
        {
            const   uint    j   =   uint((i + 1) % seg);
            const   uint    bi  =   uint(i),           bo  =   uint(seg + i);
            const   uint    ti  =   uint(2 * seg + i), to  =   uint(3 * seg + i);
            const   uint    bj  =   uint(j),           boj =   uint(seg + j);
            const   uint    tj  =   uint(2 * seg + j), toj =   uint(3 * seg + j);

            // 外壁
            indices.push_back(bo);  indices.push_back(boj); indices.push_back(toj);
            indices.push_back(bo);  indices.push_back(toj); indices.push_back(to);
            // 内壁(反向)
            indices.push_back(bi);  indices.push_back(ti);  indices.push_back(tj);
            indices.push_back(bi);  indices.push_back(tj);  indices.push_back(bj);
            // 底环
            indices.push_back(bi);  indices.push_back(bo);  indices.push_back(boj);
            indices.push_back(bi);  indices.push_back(boj); indices.push_back(bj);
            // 顶环
            indices.push_back(ti);  indices.push_back(tj);  indices.push_back(toj);
            indices.push_back(ti);  indices.push_back(toj); indices.push_back(to);
        }
        return  build(ctx,poss,indices);
    }

    /// <summary>
    /// 球冠:球面 + 平面圆底
    /// </summary>
    Mesh    makeSphericalCap(FEContext& ctx,double radius,double height,int slices,int stacks)
    {
        const   double  zc      =   height - radius;
        const   double  phiMax  =   std::acos(std::max(-1.0,std::min(1.0,(radius - height) / radius)));

        floats  poss;
        uints   indices;
        for (int j = 0; j <= stacks; ++j)
        {
            const   double  phi =   phiMax * double(j) / double(stacks);
            const   double  z   =   zc + radius * std::cos(phi);
            const   double  rr  =   radius * std::sin(phi);
            for (int i = 0; i < slices; ++i)
            {
                const   double  th  =   2.0 * kPi * double(i) / double(slices);
                poss.push_back(float(rr * std::cos(th)));
                poss.push_back(float(rr * std::sin(th)));
                poss.push_back(float(z));
            }
        }

        for (int j = 0; j < stacks; ++j)
        {
            for (int i = 0; i < slices; ++i)
            {
                const   uint    a   =   uint(j * slices + i);
                const   uint    b   =   uint(j * slices + (i + 1) % slices);
                const   uint    c   =   uint((j + 1) * slices + i);
                const   uint    d   =   uint((j + 1) * slices + (i + 1) % slices);
                indices.push_back(a);
                indices.push_back(b);
                indices.push_back(d);
                indices.push_back(a);
                indices.push_back(d);
                indices.push_back(c);
            }
        }

        // 平面圆底
        const   uint    center  =   uint(poss.size() / 3);
        poss.push_back(0.0f);
        poss.push_back(0.0f);
        poss.push_back(0.0f);
        const   uint    rim     =   uint(stacks * slices);
        for (int i = 0; i < slices; ++i)
        {
            indices.push_back(center);
            indices.push_back(rim + uint((i + 1) % slices));
            indices.push_back(rim + uint(i));
        }
        return  build(ctx,poss,indices);
    }

    /// <summary>
    /// 把 shape 的 extents 排序后返回,便于忽略轴顺序
    /// </summary>
    void    sortedExtents(const FEPrimitiveShape& shape,double out[3])
    {
        out[0]  =   double(shape._extents.x);
        out[1]  =   double(shape._extents.y);
        out[2]  =   double(shape._extents.z);
        std::sort(out,out + 3);
    }
}

int     main(int,char**)
{
    FEContext&  ctx =   FEContext::instance();

    FEPrimitiveOption   opt;
    FEPrimitiveShape    shape;
    std::string         reason;

    /// 1. 平面
    {
        const   floats  poss    =   {   0,0,0,  2,0,0,  2,3,0,  0,3,0 };
        const   uints   indices =   {   0,1,2,  0,2,3 };
        Mesh    mesh    =   build(ctx,poss,indices);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(ok && shape._type == PT_PLANE,"plane: type");
        double  ext[3];
        sortedExtents(shape,ext);
        /// 平面第三个分量为 0,取排序后的后两个分量
        check(ok && nearly(ext[1],1.0) && nearly(ext[2],1.5),"plane: extents");
    }

    /// 2. 长方体(逐面拆分顶点,焊接后应为 8 个角点)
    {
        Mesh    mesh    =   makeBox(ctx,1.0,2.0,3.0);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(ok && shape._type == PT_BOX,"box: type");
        double  ext[3];
        sortedExtents(shape,ext);
        check(ok && nearly(ext[0],1.0) && nearly(ext[1],2.0) && nearly(ext[2],3.0),"box: extents");
        check(ok && shape._vertices == 8,"box: welded to 8 vertices");
    }

    /// 3. 旋转 + 平移后的长方体,参数应不变
    {
        const   double  c   =   std::cos(kPi / 4.0);
        const   double  s   =   std::sin(kPi / 4.0);
        const   double  R[9]    =   {   c,0,s,  0,1,0,  -s,0,c };
        const   double  t[3]    =   { 5.0,-2.0,3.0 };
        Mesh    mesh    =   makeBox(ctx,1.0,2.0,3.0,R,t);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(ok && shape._type == PT_BOX,"box rotated: type");
        double  ext[3];
        sortedExtents(shape,ext);
        check(ok && nearly(ext[0],1.0) && nearly(ext[1],2.0) && nearly(ext[2],3.0),"box rotated: extents");
    }

    /// 4. 球体
    {
        Mesh    mesh    =   makeSphere(ctx,2.0,16,12);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(ok && shape._type == PT_SPHERE,"sphere: type");
        check(ok && nearly(shape._radius,2.0,1e-3),"sphere: radius");
        check(ok && nearly(shape._center.x,0.0,1e-3) && nearly(shape._center.z,0.0,1e-3),"sphere: center");
    }

    /// 5. 圆柱
    {
        Mesh    mesh    =   makeRevolution(ctx,1.5,1.5,4.0,24);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(ok && shape._type == PT_CYLINDER,"cylinder: type");
        check(ok && nearly(shape._radius,1.5,1e-3) && nearly(shape._height,4.0,1e-3),"cylinder: params");
    }

    /// 6. 圆锥
    {
        Mesh    mesh    =   makeRevolution(ctx,2.0,0.0,5.0,24);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(ok && shape._type == PT_CONE,"cone: type");
        check(ok && nearly(shape._radius,2.0,1e-3) && nearly(shape._height,5.0,1e-3),"cone: params");
    }

    /// 7. 圆台
    {
        Mesh    mesh    =   makeRevolution(ctx,2.0,0.8,3.0,24);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(ok && shape._type == PT_FRUSTUM,"frustum: type");
        check(ok && nearly(shape._radius,2.0,1e-3) && nearly(shape._topRadius,0.8,1e-3)
              &&  nearly(shape._height,3.0,1e-3),"frustum: params");
    }

    /// 7.1 矩形棱台
    {
        Mesh    mesh    =   makeRectFrustum(ctx,2.0,3.0,1.0,1.5,4.0,0.5,-0.3);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(ok && shape._type == PT_RECT_FRUSTUM,"rect frustum: type");
        check(ok && nearly(shape._extents.x,2.0,1e-3) && nearly(shape._extents.y,3.0,1e-3),
              "rect frustum: bottom extents");
        check(ok && nearly(shape._topExtents.x,1.0,1e-3) && nearly(shape._topExtents.y,1.5,1e-3),
              "rect frustum: top extents");
        check(ok && nearly(shape._height,4.0,1e-3),"rect frustum: height");
    }

    /// 7.2 矩形棱锥
    {
        Mesh    mesh    =   makePyramid(ctx,2.0,3.0,5.0,0.5,0.0);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(ok && shape._type == PT_PYRAMID,"pyramid: type");
        check(ok && nearly(shape._extents.x,2.0,1e-3) && nearly(shape._extents.y,3.0,1e-3),
              "pyramid: base extents");
        check(ok && nearly(shape._height,5.0,1e-3),"pyramid: height");
    }

    /// 7.3 六棱柱
    {
        Mesh    mesh    =   makePrism(ctx,6,1.5,4.0);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(ok && shape._type == PT_PRISM,"prism: type");
        check(ok && shape._sides == 6,"prism: sides");
        check(ok && nearly(shape._radius,1.5,1e-3) && nearly(shape._height,4.0,1e-3),"prism: params");
    }

    /// 7.4 圆管
    {
        Mesh    mesh    =   makeTube(ctx,1.0,2.0,5.0,16);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(ok && shape._type == PT_TUBE,"tube: type");
        check(ok && nearly(shape._radius,2.0,1e-3) && nearly(shape._innerRadius,1.0,1e-3)
              &&  nearly(shape._height,5.0,1e-3),"tube: params");
    }

    /// 7.5 球冠
    {
        Mesh    mesh    =   makeSphericalCap(ctx,2.0,1.0,16,6);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(ok && shape._type == PT_SPHERICAL_CAP,"spherical cap: type");
        check(ok && nearly(shape._radius,2.0,1e-3),"spherical cap: sphere radius");
        check(ok && nearly(shape._baseRadius,std::sqrt(3.0),1e-3),"spherical cap: base radius");
        check(ok && nearly(shape._height,1.0,1e-3),"spherical cap: height");
    }

    /// 8. 退化:近等半径圆台应判为圆柱
    {
        Mesh    mesh    =   makeRevolution(ctx,2.0,1.999,3.0,24);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(ok && shape._type == PT_CYLINDER,"near-cylinder frustum: type");
    }

    /// 9. 正方形棱柱应判为长方体
    {
        Mesh    mesh    =   makeRevolution(ctx,1.0,1.0,4.0,4);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(ok && shape._type == PT_BOX,"square prism: type");
    }

    /// 10. 八棱柱按约定优先判为圆柱
    {
        Mesh    mesh    =   makeRevolution(ctx,1.0,1.0,2.0,8);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(ok && shape._type == PT_CYLINDER,"octagonal prism: type");
        check(ok && nearly(shape._radius,1.0,1e-3) && nearly(shape._height,2.0,1e-3),"octagonal prism: params");
    }

    /// 11. 反例:圆环
    {
        Mesh    mesh    =   makeTorus(ctx,3.0,0.8,16,8);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(!ok && shape._type == PT_NONE,"torus: not recognized");
    }

    /// 12. 反例:两个分离的长方体
    {
        Mesh    mesh    =   makeTwoBoxes(ctx);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(!ok && shape._type == PT_NONE,"two boxes: not recognized");
    }

    /// 13. 反例:半球
    {
        Mesh    mesh    =   makeHemisphere(ctx,2.0,16,12);
        const   bool    ok  =   FEPrimitiveRecognizer::recognize(*mesh,opt,shape,&reason);
        check(!ok && shape._type == PT_NONE,"hemisphere: not recognized");
    }

    /// 14. 场景统计报告
    {
        Node    root    =   new FENode(ctx);
        Node    nodeBox =   new FENode(ctx);
        nodeBox->setMesh(makeBox(ctx,1.0,1.5,2.0).get());
        root->addChild(nodeBox);

        Node    nodeSphere  =   new FENode(ctx);
        nodeSphere->setMesh(makeSphere(ctx,1.5,16,12).get());
        root->addChild(nodeSphere);

        Node    nodeTorus   =   new FENode(ctx);
        nodeTorus->setMesh(makeTorus(ctx,3.0,0.8,16,8).get());
        root->addChild(nodeTorus);

        Node    nodeTube    =   new FENode(ctx);
        nodeTube->setMesh(makeTube(ctx,1.0,2.0,5.0,16).get());
        root->addChild(nodeTube);

        Nodes   roots;
        roots.push_back(root);
        const   FEPrimitiveReportStats  stats   =   FEPrimitiveRecognizer::report(roots,opt,false);
        check(stats._meshes == 4,"report: mesh count");
        check(stats._box == 1 && stats._sphere == 1 && stats._tube == 1 && stats._unknown == 1,
              "report: per-type counts");
    }

    /// 15. 索引位宽:存储层按取值范围选最小位宽(8 位索引只占 1 字节/索引)
    {
        uints   bytes8;
        for (uint i = 0; i <= 255; ++i)
            bytes8.push_back(i);
        checkIndexWidth(ctx,bytes8,DRAW_ELEMENT_UINT8,"index width: 0-255 -> uint8");

        uints   bytes16  =   bytes8;
        bytes16.push_back(256);
        checkIndexWidth(ctx,bytes16,DRAW_ELEMENT_UINT16,"index width: 256 -> uint16");

        uints   max16;
        for (uint i = 0; i <= 65535; ++i)
            max16.push_back(i);
        checkIndexWidth(ctx,max16,DRAW_ELEMENT_UINT16,"index width: 65535 -> uint16");

        uints   bytes32  =   max16;
        bytes32.push_back(65536);
        checkIndexWidth(ctx,bytes32,DRAW_ELEMENT_UINT32,"index width: 65536 -> uint32");
    }

    printf("=== %d passed, %d failed ===\n",g_pass,g_fail);
    return  g_fail == 0 ? 0 : 1;
}
