/// test.geometry.solids
/// 新增几何体无窗口单元测试:
///   FEExtrudeImpl(拉伸体) / FELatheImpl(旋转体) / FESweepImpl(扫掠体)
///   FELoftImpl(放样体) / FENurbsSurface(曲面求值) / FENurbsSurfaceImpl(曲面网格)
/// 返回 0 全部通过, 非 0 存在失败项

#include    <cstdio>
#include    <cmath>
#include    <string>

#include    "../../inc/FEMath.hpp"
#include    "../../inc/geometry/detail/FEExtrudeImpl.hpp"
#include    "../../inc/geometry/detail/FELatheImpl.hpp"
#include    "../../inc/geometry/detail/FESweepImpl.hpp"
#include    "../../inc/geometry/detail/FELoftImpl.hpp"
#include    "../../inc/geometry/detail/FENurbsSurfaceImpl.hpp"

using   namespace   FE;

static  uint    g_pass  =   0;
static  uint    g_fail  =   0;

static  void    check(bool cond,const std::string& name)
{
    if (cond)
    {
        ++g_pass;
        printf("[PASS] %s\n",name.c_str());
    }
    else
    {
        ++g_fail;
        printf("[FAIL] %s\n",name.c_str());
    }
}

static  bool    nearEq(float a,float b,float eps =   1e-4f)
{
    return  std::fabs(a - b) <= eps;
}

static  bool    nearEq(const float3& a,const float3& b,float eps =   1e-4f)
{
    return  nearEq(a.x,b.x,eps) && nearEq(a.y,b.y,eps) && nearEq(a.z,b.z,eps);
}

static  bool    isUnit(const float3& v,float eps =   2e-3f)
{
    return  nearEq(FE::length(v),1.0f,eps);
}

/// 读取第 i 个顶点位置
static  float3  vertexAt(const floats& vs,size_t i)
{
    return  float3(vs[i * 3 + 0],vs[i * 3 + 1],vs[i * 3 + 2]);
}

/// 读取第 i 个顶点法线
static  float3  normalAt(const floats& ns,size_t i)
{
    return  float3(ns[i * 3 + 0],ns[i * 3 + 1],ns[i * 3 + 2]);
}

/// 所有法线是否单位化
static  bool    allUnitNormals(const floats& ns)
{
    for (size_t i = 0; i + 2 < ns.size(); i += 3)
    {
        if (!isUnit(normalAt(ns,i / 3)))
            return  false;
    }
    return  true;
}

/// 索引是否全部在顶点范围内
static  bool    allIndexInRange(const uints& ids,size_t vertexCount)
{
    for (uint32 id : ids)
    {
        if (id >= vertexCount)
            return  false;
    }
    return  true;
}

/// 生成行列均匀分布的平面控制点网格(z=0)
static  void    makePlaneGrid(FEParamNurbsSurface& p,uint rows,uint cols)
{
    p.rows  =   rows;
    p.cols  =   cols;
    p.controlPoints.clear();
    p.controlPoints.reserve((size_t)rows * cols);
    for (uint r = 0; r < rows; ++r)
    {
        for (uint c = 0; c < cols; ++c)
        {
            p.controlPoints.emplace_back(float3( (float)(c) / (float)(cols - 1)
                                                ,(float)(r) / (float)(rows - 1)
                                                ,0.0f ));
        }
    }
}

// ==================== 拉伸体 ====================

static  void    testExtrude()
{
    float2s square  =   { float2(0,0),float2(1,0),float2(1,1),float2(0,1) };

    FEParamExtrude  p;
    p.points    =   square;
    p.depth     =   2.0f;
    p.steps     =   1;
    p.closed    =   true;
    p.capped    =   true;

    FEExtrudeImpl   d;
    FEExtrudeImpl::build<true,true>(p,d);

    check(d.vertices.size() / 3 == 28,   "Extrude 顶点数 = 侧壁16 + 端盖12");
    check(d.indices.size()  == 36,       "Extrude 索引数 = 侧壁24 + 端盖12");
    check(d.normals.size()  == d.vertices.size(), "Extrude 法线数与顶点一致");
    check(d.uvs.size()      == d.vertices.size() / 3 * 2, "Extrude UV 数 = 顶点数*2");
    check(allUnitNormals(d.normals),     "Extrude 法线全部单位化");
    check(allIndexInRange(d.indices,d.vertices.size() / 3),"Extrude 索引全部在顶点范围内");

    /// 侧壁法线朝外: 与顶点相对轮廓中心的径向同向
    bool    wallOutward =   true;
    for (size_t i = 0; i < 16; ++i)
    {
        const float3    v   =   vertexAt(d.vertices,i);
        const float3    n   =   normalAt(d.normals,i);
        const float3    radial(v.x - 0.5f,v.y - 0.5f,0.0f);
        if (FE::dot(n,radial) <= 0.0f)
            wallOutward =   false;
    }
    check(wallOutward, "Extrude 侧壁法线朝外");

    /// 端盖法线方向: 每个端盖 2 个三角形共 6 个顶点
    uint    plusZ   =   0;
    uint    minusZ  =   0;
    for (size_t i = 0; i < d.normals.size() / 3; ++i)
    {
        const float3    n   =   normalAt(d.normals,i);
        if (n.z >  0.99f)   ++plusZ;
        if (n.z < -0.99f)   ++minusZ;
    }
    check(plusZ == 6 && minusZ == 6, "Extrude 端盖法线数量正确(+Z/-Z 各 6)");

    /// 顺时针轮廓应被自动纠正, 侧壁仍朝外
    FEParamExtrude  cw  =   p;
    cw.points   =   { float2(0,0),float2(0,1),float2(1,1),float2(1,0) };
    FEExtrudeImpl   dcw;
    FEExtrudeImpl::build<true,true>(cw,dcw);
    bool    cwOutward   =   true;
    for (size_t i = 0; i < 16; ++i)
    {
        const float3    v   =   vertexAt(dcw.vertices,i);
        const float3    n   =   normalAt(dcw.normals,i);
        const float3    radial(v.x - 0.5f,v.y - 0.5f,0.0f);
        if (FE::dot(n,radial) <= 0.0f)
            cwOutward   =   false;
    }
    check(cwOutward, "Extrude 顺时针轮廓自动纠正为朝外");

    /// 多分段
    FEParamExtrude  multi   =   p;
    multi.steps =   3;
    FEExtrudeImpl   dm;
    FEExtrudeImpl::build<true,true>(multi,dm);
    check(dm.vertices.size() / 3 == 60,  "Extrude steps=3 顶点数 = 4*3*4 + 12");
    check(dm.indices.size()  == 84,      "Extrude steps=3 索引数 = 4*3*6 + 12");

    /// 开放轮廓: 只生成带状侧壁, 不封盖
    FEParamExtrude  open    =   p;
    open.points =   { float2(0,0),float2(1,0),float2(1,1) };
    open.closed =   false;
    FEExtrudeImpl   dopen;
    FEExtrudeImpl::build<true,true>(open,dopen);
    check(dopen.vertices.size() / 3 == 8,"Extrude 开放轮廓顶点数 = 2*4");
    check(dopen.indices.size()  == 12,   "Extrude 开放轮廓索引数 = 2*6");

    /// 不生成法线/UV 的分支
    FEExtrudeImpl   dmin;
    FEExtrudeImpl::build<false,false>(p,dmin);
    check(dmin.vertices.size() == d.vertices.size() && dmin.normals.empty() && dmin.uvs.empty(),
          "Extrude 无属性分支仅输出位置");

    /// 退化参数
    FEParamExtrude  bad;
    bad.points  =   { float2(0,0) };
    FEExtrudeImpl   dempty;
    FEExtrudeImpl::build<true,true>(bad,dempty);
    check(dempty.vertices.empty() && dempty.indices.empty(),
          "Extrude 点数不足时安全返回空数据");
}

// ==================== 旋转体 ====================

static  void    testLathe()
{
    FEParamLathe    p;
    p.points    =   { float2(0.2f,-0.5f),float2(0.5f,0.0f),float2(0.2f,0.5f) };
    p.segments  =   8;
    p.phiStart  =   0.0f;
    p.phiLength =   float(TWO_PI);

    FELatheImpl d;
    FELatheImpl::build<true,true>(p,d);

    const uint  meridians   =   (uint)p.points.size();
    check(d.vertices.size() / 3 == (p.segments + 1) * meridians,"Lathe 顶点数 = (segments+1)*轮廓点数");
    check(d.indices.size()  == p.segments * (meridians - 1) * 6, "Lathe 索引数 = segments*(m-1)*6");
    check(d.normals.size()  == d.vertices.size(), "Lathe 法线数与顶点一致");
    check(d.uvs.size()      == d.vertices.size() / 3 * 2, "Lathe UV 数 = 顶点数*2");
    check(allUnitNormals(d.normals), "Lathe 法线全部单位化");
    check(allIndexInRange(d.indices,d.vertices.size() / 3),"Lathe 索引全部在顶点范围内");

    /// 每个顶点到 Y 轴距离等于对应轮廓半径, 高度等于轮廓高度
    bool    radiusOk    =   true;
    bool    heightOk    =   true;
    for (uint i = 0; i <= p.segments; ++i)
    {
        for (uint j = 0; j < meridians; ++j)
        {
            const float3    v   =   vertexAt(d.vertices,i * meridians + j);
            const float     r   =   std::sqrt(v.x * v.x + v.z * v.z);
            if (!nearEq(r,p.points[j].x,1e-4f))
                radiusOk    =   false;
            if (!nearEq(v.y,p.points[j].y,1e-4f))
                heightOk    =   false;
        }
    }
    check(radiusOk, "Lathe 顶点半径与轮廓一致");
    check(heightOk, "Lathe 顶点高度与轮廓一致");

    /// 整圈时首尾两圈法线一致(接缝已平均)
    bool    seamOk  =   true;
    for (uint j = 0; j < meridians; ++j)
    {
        if (!nearEq(normalAt(d.normals,j),normalAt(d.normals,p.segments * meridians + j),1e-5f))
            seamOk  =   false;
    }
    check(seamOk, "Lathe 整圈首尾圈法线一致");

    /// 部分旋转角度
    FEParamLathe    partial =   p;
    partial.phiLength   =   float(PI) * 0.5f;
    FELatheImpl     dp;
    FELatheImpl::build<true,true>(partial,dp);
    check(dp.vertices.size() == d.vertices.size() && dp.indices.size() == d.indices.size(),
          "Lathe 部分角度顶点/索引数量不变");

    /// 退化参数
    FEParamLathe    bad;
    bad.points  =   { float2(0.5f,0.0f) };
    FELatheImpl     dempty;
    FELatheImpl::build<true,true>(bad,dempty);
    check(dempty.vertices.empty() && dempty.indices.empty(),
          "Lathe 轮廓点不足时安全返回空数据");
}

// ==================== 扫掠体 ====================

static  void    testSweep()
{
    FEParamSweep    p;
    p.type              =   FECurveType::Line;
    p.points            =   { float3(0,0,0),float3(0,0,4) };
    p.profile           =   { float2(-0.5f,-0.5f),float2(0.5f,-0.5f),float2(0.5f,0.5f),float2(-0.5f,0.5f) };
    p.tubularSegments   =   4;
    p.closed            =   false;
    p.closedProfile     =   true;

    FESweepImpl d;
    FESweepImpl::build<true,true>(p,d);

    const uint  ringCount   =   (uint)p.profile.size() + 1;
    check(d.vertices.size() / 3 == (p.tubularSegments + 1) * ringCount,"Sweep 顶点数 = (tubular+1)*(profile+1)");
    check(d.indices.size()  == p.tubularSegments * (ringCount - 1) * 6,"Sweep 索引数 = tubular*(ring-1)*6");
    check(d.normals.size()  == d.vertices.size(),"Sweep 法线数与顶点一致");
    check(d.uvs.size()      == d.vertices.size() / 3 * 2,"Sweep UV 数 = 顶点数*2");
    check(allUnitNormals(d.normals),"Sweep 法线全部单位化");
    check(allIndexInRange(d.indices,d.vertices.size() / 3),"Sweep 索引全部在顶点范围内");

    /// 每个截面顶点到路径点的距离等于轮廓点模长
    auto    path    =   FESweepImpl::createCurve(p);
    bool    radiusOk    =   path != nullptr;
    if (path)
    {
        for (uint i = 0; i <= p.tubularSegments && radiusOk; ++i)
        {
            const float3    center  =   path->getPointAt((float)(i) / (float)(p.tubularSegments));
            for (uint j = 0; j < ringCount; ++j)
            {
                const float3    v   =   vertexAt(d.vertices,i * ringCount + j);
                const float     len =   std::sqrt(p.profile[j % p.profile.size()].x * p.profile[j % p.profile.size()].x
                                                + p.profile[j % p.profile.size()].y * p.profile[j % p.profile.size()].y);
                if (!nearEq(FE::distance(v,center),len,2e-3f))
                    radiusOk    =   false;
            }
        }
    }
    check(radiusOk, "Sweep 截面顶点到路径距离等于轮廓半径");

    /// 绕序朝外: 三角形几何法线应与截面径向一致, 否则正面被裁剪、只能看到背面
    bool    windingOk   =   path != nullptr;
    if (path)
    {
        const FEFrenetFrames    frames  =   path->computeFrenetFrames(p.tubularSegments,p.closed);
        for (size_t t = 0; t + 2 < d.indices.size() && windingOk; t += 3)
        {
            const uint  i0  =   d.indices[t + 0];
            const uint  i1  =   d.indices[t + 1];
            const uint  i2  =   d.indices[t + 2];
            const float3    n   =   cross(vertexAt(d.vertices,i1) - vertexAt(d.vertices,i0)
                                        ,vertexAt(d.vertices,i2) - vertexAt(d.vertices,i0));

            /// 该三角形首个顶点所属的截面环与轮廓点
            const uint      ring    =   i0 / ringCount;
            const float2&   pt      =   p.profile[(i0 % ringCount) % p.profile.size()];
            const float3    radial  =   pt.x * frames.normals[ring] + pt.y * frames.binormals[ring];
            if (dot(n,radial) <= 0.0f)
                windingOk   =   false;
        }
    }
    check(windingOk, "Sweep 三角形绕序朝外");

    /// 闭合截面接缝法线一致
    bool    seamOk  =   true;
    for (uint i = 0; i <= p.tubularSegments; ++i)
    {
        if (!nearEq(normalAt(d.normals,i * ringCount + 0),normalAt(d.normals,i * ringCount + ringCount - 1),1e-5f))
            seamOk  =   false;
    }
    check(seamOk, "Sweep 闭合截面接缝法线一致");

    /// 闭合路径: 末圈与首圈顶点重合
    FEParamSweep    closedPath  =   p;
    closedPath.type             =   FECurveType::CatmullRom;
    closedPath.points           =   { float3(1,0,0),float3(0,1,0),float3(-1,0,0),float3(0,-1,0) };
    closedPath.profile          =   { float2(0,-0.2f),float2(0.2f,0.1f),float2(-0.2f,0.1f) };
    closedPath.tubularSegments  =   8;
    closedPath.closed           =   true;
    closedPath.closedProfile    =   true;

    FESweepImpl dc;
    FESweepImpl::build<true,true>(closedPath,dc);
    const uint  rc  =   (uint)closedPath.profile.size() + 1;
    bool    joinOk  =   dc.vertices.size() / 3 == (closedPath.tubularSegments + 1) * rc;
    for (uint j = 0; j < rc && joinOk; ++j)
    {
        if (!nearEq(vertexAt(dc.vertices,j),vertexAt(dc.vertices,closedPath.tubularSegments * rc + j),1e-5f))
            joinOk  =   false;
    }
    check(joinOk, "Sweep 闭合路径末圈与首圈重合");

    /// 退化参数
    FEParamSweep    bad;
    FESweepImpl     dempty;
    FESweepImpl::build<true,true>(bad,dempty);
    check(dempty.vertices.empty() && dempty.indices.empty(),
          "Sweep 路径/截面不足时安全返回空数据");
}

// ==================== 放样体 ====================

static  void    testLoft()
{
    FEParamLoft p;
    p.sections  =   {
        { float3(-0.5f,-0.5f,0),float3(0.5f,-0.5f,0),float3(0.5f,0.5f,0),float3(-0.5f,0.5f,0) },
        { float3(-0.3f,-0.3f,1),float3(0.3f,-0.3f,1),float3(0.3f,0.3f,1),float3(-0.3f,0.3f,1) }
    };
    p.closedProfile =   true;
    p.closed        =   false;

    FELoftImpl  d;
    FELoftImpl::build<true,true>(p,d);

    const uint  ringCount   =   (uint)p.sections[0].size() + 1;
    check(d.vertices.size() / 3 == (uint)p.sections.size() * ringCount,"Loft 顶点数 = 截面数*环点数");
    check(d.indices.size()  == ((uint)p.sections.size() - 1) * (ringCount - 1) * 6,"Loft 索引数 = (截面数-1)*(环-1)*6");
    check(d.normals.size()  == d.vertices.size(),"Loft 法线数与顶点一致");
    check(d.uvs.size()      == d.vertices.size() / 3 * 2,"Loft UV 数 = 顶点数*2");
    check(allUnitNormals(d.normals),"Loft 法线全部单位化");
    check(allIndexInRange(d.indices,d.vertices.size() / 3),"Loft 索引全部在顶点范围内");

    /// 首圈/次圈顶点应等于对应截面点
    bool    sectionOk   =   true;
    for (uint j = 0; j < p.sections[0].size(); ++j)
    {
        if (!nearEq(vertexAt(d.vertices,j),p.sections[0][j],1e-5f))
            sectionOk   =   false;
        if (!nearEq(vertexAt(d.vertices,ringCount + j),p.sections[1][j],1e-5f))
            sectionOk   =   false;
    }
    check(sectionOk, "Loft 顶点与输入截面一致");

    /// 闭合截面接缝法线一致
    bool    seamOk  =   true;
    for (uint s = 0; s < (uint)p.sections.size(); ++s)
    {
        if (!nearEq(normalAt(d.normals,s * ringCount + 0),normalAt(d.normals,s * ringCount + ringCount - 1),1e-5f))
            seamOk  =   false;
    }
    check(seamOk, "Loft 闭合截面接缝法线一致");

    /// 闭合放样: 末截面与首截面重合
    FEParamLoft closedLoft  =   p;
    closedLoft.sections.emplace_back(p.sections[0]);
    closedLoft.closed   =   true;
    FELoftImpl  dcl;
    FELoftImpl::build<true,true>(closedLoft,dcl);
    const uint  closedRingTotal =   (uint)closedLoft.sections.size() + 1;
    bool    joinOk  =   dcl.vertices.size() / 3 == closedRingTotal * ringCount;
    for (uint j = 0; j < ringCount && joinOk; ++j)
    {
        if (!nearEq(vertexAt(dcl.vertices,j),vertexAt(dcl.vertices,(closedRingTotal - 1) * ringCount + j),1e-5f))
            joinOk  =   false;
    }
    check(joinOk, "Loft 闭合放样末截面与首截面重合");

    /// 截面点数不一致时按最小值对齐
    FEParamLoft mismatch   =   p;
    mismatch.sections   =   {
        { float3(0,0,0),float3(1,0,0),float3(1,1,0),float3(0,1,0),float3(-1,0.5f,0) },
        { float3(0,0,1),float3(1,0,1),float3(0,1,1) }
    };
    FELoftImpl  dm;
    FELoftImpl::build<true,true>(mismatch,dm);
    check(dm.vertices.size() / 3 == 8,"Loft 截面对齐后顶点数 = 2*(min+1)");
    check(dm.indices.size()  == 18,     "Loft 截面对齐后索引数 = 1*3*6");

    /// 退化参数
    FEParamLoft bad;
    FELoftImpl  dempty;
    FELoftImpl::build<true,true>(bad,dempty);
    check(dempty.vertices.empty() && dempty.indices.empty(),
          "Loft 截面不足时安全返回空数据");
}

// ==================== NURBS 曲面 ====================

static  void    testNurbs()
{
    FEParamNurbsSurface p;
    makePlaneGrid(p,4,4);
    p.degreeU   =   3;
    p.degreeV   =   3;
    p.segmentsU =   8;
    p.segmentsV =   6;

    FENurbsSurface  surface(p);
    check(surface.valid(), "Nurbs 参数有效");

    /// 线性曲面: 参数与几何坐标一致
    check(nearEq(surface.point(0.0f,0.0f),float3(0,0,0),1e-4f), "Nurbs point(0,0) == 原点");
    check(nearEq(surface.point(1.0f,1.0f),float3(1,1,0),1e-4f), "Nurbs point(1,1) == (1,1,0)");
    check(nearEq(surface.point(0.5f,0.5f),float3(0.5f,0.5f,0),1e-4f), "Nurbs point(0.5,0.5) == 中心");

    const float3    n   =   surface.normal(0.5f,0.5f);
    check(nearEq(std::fabs(n.z),1.0f,1e-3f) && isUnit(n), "Nurbs 平面法线为 ±Z 且单位化");

    /// 网格生成
    FENurbsSurfaceImpl  d;
    FENurbsSurfaceImpl::build<true,true>(p,d);
    check(d.vertices.size() / 3 == (p.segmentsU + 1) * (p.segmentsV + 1),"Nurbs 顶点数 = (segU+1)*(segV+1)");
    check(d.indices.size()  == p.segmentsU * p.segmentsV * 6, "Nurbs 索引数 = segU*segV*6");
    check(d.normals.size()  == d.vertices.size(),"Nurbs 法线数与顶点一致");
    check(d.uvs.size()      == d.vertices.size() / 3 * 2,"Nurbs UV 数 = 顶点数*2");
    check(allUnitNormals(d.normals),"Nurbs 法线全部单位化");
    check(allIndexInRange(d.indices,d.vertices.size() / 3),"Nurbs 索引全部在顶点范围内");

    /// 权重: 增大中心点权重应把曲面拉向该控制点
    FEParamNurbsSurface w;
    makePlaneGrid(w,3,3);
    w.degreeU   =   2;
    w.degreeV   =   2;
    w.controlPoints[4].z    =   1.0f;
    FENurbsSurface  sw0(w);
    const float z0  =   sw0.point(0.5f,0.5f).z;

    w.weights.assign(w.controlPoints.size(),1.0f);
    w.weights[4]    =   10.0f;
    FENurbsSurface  sw1(w);
    const float z1  =   sw1.point(0.5f,0.5f).z;
    check(z0 > 0.1f && z1 > z0, "Nurbs 权重增大后曲面更靠近控制点");

    /// 自定义节点向量
    FEParamNurbsSurface k;
    makePlaneGrid(k,3,3);
    k.degreeU   =   2;
    k.degreeV   =   2;
    k.knotsU    =   { 0,0,0,1,1,1 };
    k.knotsV    =   { 0,0,0,1,1,1 };
    FENurbsSurface  sk(k);
    check(sk.valid() && nearEq(sk.point(0.5f,0.5f),float3(0.5f,0.5f,0),1e-4f),
          "Nurbs 自定义节点向量求值正确");

    /// 节点长度不符时自动重建, 求值结果仍有效
    FEParamNurbsSurface wrongKnots  =   k;
    wrongKnots.knotsU   =   { 0.0f,1.0f };
    FENurbsSurface  sw(wrongKnots);
    const float3    pw  =   sw.point(0.5f,0.5f);
    check(sw.valid() && std::isfinite(pw.x) && std::isfinite(pw.y) && std::isfinite(pw.z),
          "Nurbs 节点长度不符时自动生成默认节点");

    /// 无属性分支
    FENurbsSurfaceImpl  dmin;
    FENurbsSurfaceImpl::build<false,false>(p,dmin);
    check(dmin.vertices.size() == d.vertices.size() && dmin.normals.empty() && dmin.uvs.empty(),
          "Nurbs 无属性分支仅输出位置");

    /// 退化参数
    FEParamNurbsSurface bad;
    FENurbsSurface  sbad(bad);
    FENurbsSurfaceImpl  dempty;
    FENurbsSurfaceImpl::build<true,true>(bad,dempty);
    check(!sbad.valid() && dempty.vertices.empty() && dempty.indices.empty(),
          "Nurbs 控制点缺失时安全返回空数据");
}

int     main(int,char**)
{
    printf("==== geometry solids unit tests ====\n");
    testExtrude();
    testLathe();
    testSweep();
    testLoft();
    testNurbs();

    printf("==== summary: %u passed, %u failed ====\n",g_pass,g_fail);
    return  g_fail == 0 ? 0 : 1;
}
