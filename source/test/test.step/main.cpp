#include    <cstdio>
#include    <filesystem>
#include    <fstream>
#include    <iterator>
#include    <string>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/FEFileFormatHelper.hpp"
#include    "../../inc/geometry/FEGeometryBox.hpp"
#include    "../../inc/geometry/FEGeometryCone.hpp"
#include    "../../inc/geometry/FEGeometryCylinder.hpp"
#include    "../../inc/geometry/FEGeometryEllipsoidEGM.hpp"
#include    "../../inc/geometry/FEGeometryExtrude.hpp"
#include    "../../inc/geometry/FEGeometryLathe.hpp"
#include    "../../inc/geometry/FEGeometryLoft.hpp"
#include    "../../inc/geometry/FEGeometryPlane.hpp"
#include    "../../inc/geometry/FEGeometryPRCN.hpp"
#include    "../../inc/geometry/FEGeometryPRCP.hpp"
#include    "../../inc/geometry/FEGeometryPRDH.hpp"
#include    "../../inc/geometry/FEGeometryPRPY.hpp"
#include    "../../inc/geometry/FEGeometryPRRT.hpp"
#include    "../../inc/geometry/FEGeometryPyramid.hpp"
#include    "../../inc/geometry/FEGeometrySphere.hpp"
#include    "../../inc/geometry/FEGeometrySweep.hpp"
#include    "../../inc/geometry/FEGeometryTorus.hpp"
#include    "../../inc/geometry/FEGeometryTube.hpp"
#include    "../../inc/mesh/FEMesh.hpp"
#include    "../../inc/mesh/FEDrawElementUint16.hpp"
#include    "../../inc/node/FENode.hpp"
#include    "../../inc/fileFormat/model/step/FEFormatSTEPWriter.hpp"

using   namespace   FE;

namespace
{
    int     g_pass  =   0;
    int     g_fail  =   0;

    void    check(bool ok,const char* label)
    {
        if (ok)     {   ++  g_pass;     printf("[PASS] %s\n",label);    }
        else        {   ++  g_fail;     printf("[FAIL] %s\n",label);    }
        fflush(stdout);
    }
    size_t  countOf(const String& text,const String& sub)
    {
        size_t  count   =   0;
        size_t  pos     =   0;
        while ((pos = text.find(sub,pos)) != String::npos)
        {
            ++  count;
            pos +=  sub.size();
        }
        return  count;
    }
    String  readText(const String& file)
    {
        std::ifstream   stream(file,std::ios::binary);
        if (!stream.is_open())
            return  {};
        return  String(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());
    }
    Attrs   attrSet()
    {
        return  {   {IS_VERTEX_POS,FMT_R32G32B32_FLOAT}, {IS_VERTEX_NOR,FMT_R32G32B32_FLOAT}  };
    }
};

/// 构建一个立方体网格(不绑定几何体,用于验证面片回退路径):8 顶点 / 12 三角形
static  Node    buildFacetedNode(FEContext& ctx)
{
    static  const   float   kPos[8 * 3] =
    {
        -0.5f,-0.5f,-0.5f,   0.5f,-0.5f,-0.5f,   0.5f,0.5f,-0.5f,  -0.5f,0.5f,-0.5f,
        -0.5f,-0.5f, 0.5f,   0.5f,-0.5f, 0.5f,   0.5f,0.5f, 0.5f,  -0.5f,0.5f, 0.5f
    };
    static  const   uint16  kIdx[12 * 3] =
    {
        0,1,2, 0,2,3,        /// -Z
        4,6,5, 4,7,6,        /// +Z
        0,4,5, 0,5,1,        /// -Y
        3,2,6, 3,6,7,        /// +Y
        0,3,7, 0,7,4,        /// -X
        1,5,6, 1,6,2         /// +X
    };

    Mesh    mesh    =   new FEMesh(ctx);
    mesh->setAttribute<float>({IS_VERTEX_POS,FMT_R32G32B32_FLOAT},
        std::vector<float>(std::begin(kPos),std::end(kPos)));

    auto    pri =   new FEDrawElementUint16(ctx);
    pri->index()    =   std::vector<uint16>(std::begin(kIdx),std::end(kIdx));
    Primitives  primitives;
    primitives.emplace_back(pri);
    mesh->setPrimitives(primitives);
    mesh->updateAabb();

    Node    node    =   new FENode(ctx);
    node->setName("cube");
    node->setMesh(mesh);
    return  node;
}

/// 参数化立方体(绑定 FEGeometryBox,应输出精确扫掠体)
static  Node    buildBoxNode(FEContext& ctx)
{
    FEGeometryBox*  geo =   new FEGeometryBox(ctx);
    geo->param()._size  =   float3(2,4,6);

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("box");
    node->setMesh(mesh);
    return  node;
}

/// 参数化拉伸体(绑定 FEGeometryExtrude,应输出精确扫掠体)
static  Node    buildExtrudeNode(FEContext& ctx)
{
    FEGeometryExtrude*  geo =   new FEGeometryExtrude(ctx);
    auto&               p   =   geo->param();
    p.points    =   float2s{ float2(0,0), float2(1,0), float2(1,1), float2(0,1) };
    p.depth     =   2.0f;
    p.closed    =   true;
    p.capped    =   true;

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("profile");
    node->setMesh(mesh);
    return  node;
}

/// 参数化圆柱(应输出折线轮廓旋转体)
static  Node    buildCylinderNode(FEContext& ctx)
{
    FEGeometryCylinder* geo =   new FEGeometryCylinder(ctx);
    geo->param().radiusTop      =   1.0f;
    geo->param().radiusBottom   =   1.0f;
    geo->param().height         =   4.0f;

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("cylinder");
    node->setMesh(mesh);
    return  node;
}

/// 参数化圆锥(radiusTop=0,应输出三角形轮廓旋转体)
static  Node    buildConeNode(FEContext& ctx)
{
    FEGeometryCone* geo =   new FEGeometryCone(ctx);
    geo->param().radiusBottom   =   1.5f;
    geo->param().height         =   3.0f;

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("cone");
    node->setMesh(mesh);
    return  node;
}

/// 参数化球体(应输出半圆弧 + 直径轮廓旋转体)
static  Node    buildSphereNode(FEContext& ctx)
{
    FEGeometrySphere*   geo =   new FEGeometrySphere(ctx);
    geo->param().radius     =   2.0f;

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("sphere");
    node->setMesh(mesh);
    return  node;
}

/// 参数化圆台(同轴无倾斜,应输出折线轮廓旋转体)
static  Node    buildPRCNNode(FEContext& ctx)
{
    FEGeometryPRCN* geo =   new FEGeometryPRCN(ctx);
    geo->param().bottomRadius   =   2.0f;
    geo->param().topRadius      =   1.0f;
    geo->param().height         =   4.0f;

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("prcn");
    node->setMesh(mesh);
    return  node;
}

/// 参数化旋转体(轮廓两端落在轴上,应输出折线轮廓旋转体)
static  Node    buildLatheNode(FEContext& ctx)
{
    FEGeometryLathe*    geo =   new FEGeometryLathe(ctx);
    geo->param().points =   float2s{ float2(0,-2), float2(1,-2), float2(1,2), float2(0,2) };

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("lathe");
    node->setMesh(mesh);
    return  node;
}

/// 参数化方环体(矩形截面,应输出折线轮廓旋转体)
static  Node    buildPRRTNode(FEContext& ctx)
{
    FEGeometryPRRT* geo =   new FEGeometryPRRT(ctx);
    geo->param().innerRadius    =   1.0f;
    geo->param().outerRadius    =   2.0f;
    geo->param().height         =   2.0f;

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("prrt");
    node->setMesh(mesh);
    return  node;
}

/// 参数化圆环体(整圆截面,应输出 CIRCLE 轮廓旋转体)
static  Node    buildTorusNode(FEContext& ctx)
{
    FEGeometryTorus*    geo =   new FEGeometryTorus(ctx);
    geo->param().radius     =   2.0f;
    geo->param().tube       =   0.5f;

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("torus");
    node->setMesh(mesh);
    return  node;
}

/// 参数化椭球(赤道半径 != 极轴半轴,应输出半椭圆弧旋转体)
static  Node    buildPRDHNode(FEContext& ctx)
{
    FEGeometryPRDH* geo =   new FEGeometryPRDH(ctx);
    geo->param().radius     =   2.0f;
    geo->param().height     =   3.0f;

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("prdh");
    node->setMesh(mesh);
    return  node;
}

/// 参数化球冠(圆弧 + 底面闭合,应输出旋转体)
static  Node    buildPRCPNode(FEContext& ctx)
{
    FEGeometryPRCP* geo =   new FEGeometryPRCP(ctx);
    geo->param().radius     =   2.0f;
    geo->param().height     =   1.0f;

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("prcp");
    node->setMesh(mesh);
    return  node;
}

/// 参数化椭球体(X/Z 半轴相等,应输出半椭圆弧旋转体)
static  Node    buildEllipsoidNode(FEContext& ctx)
{
    FEGeometryEllipsoidEGM* geo =   new FEGeometryEllipsoidEGM(ctx);
    geo->param()._size      =   float3(4,6,4);

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("ellipsoid");
    node->setMesh(mesh);
    return  node;
}

/// 参数化四棱锥(圆柱 4 分段特化,应输出平面多面体)
static  Node    buildPyramidNode(FEContext& ctx)
{
    FEGeometryPyramid*  geo =   new FEGeometryPyramid(ctx);
    geo->param().radiusBottom   =   2.0f;
    geo->param().height         =   2.0f;

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("pyramid");
    node->setMesh(mesh);
    return  node;
}

/// 参数化棱台(上下矩形,应输出平面多面体)
static  Node    buildPRPYNode(FEContext& ctx)
{
    FEGeometryPRPY* geo =   new FEGeometryPRPY(ctx);
    auto&           p   =   geo->param();
    p.bottomXlen    =   2.0f;
    p.bottomYlen    =   2.0f;
    p.topXlen       =   1.0f;
    p.topYlen       =   1.0f;
    p.height        =   2.0f;

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("prpy");
    node->setMesh(mesh);
    return  node;
}

/// 参数化平面(应输出开放曲面模型)
static  Node    buildPlaneNode(FEContext& ctx)
{
    FEGeometryPlane*    geo =   new FEGeometryPlane(ctx);
    geo->param()._width     =   4.0f;
    geo->param()._height    =   2.0f;

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("plane");
    node->setMesh(mesh);
    return  node;
}

/// 参数化扫掠(直线路径,应输出直纹曲面壳)
static  Node    buildSweepNode(FEContext& ctx)
{
    FEGeometrySweep*    geo =   new FEGeometrySweep(ctx);
    auto&               p   =   geo->param();
    p.type          =   FECurveType::Line;
    p.points        =   float3s{ float3(0,0,0), float3(0,4,0) };
    p.profile       =   float2s{ float2(-0.5f,-0.5f), float2(0.5f,-0.5f), float2(0.5f,0.5f), float2(-0.5f,0.5f) };
    p.closedProfile =   true;
    p.closed        =   false;
    p.tubularSegments = 4;

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("sweep");
    node->setMesh(mesh);
    return  node;
}

/// 参数化管道(直线路径,应输出直纹曲面壳)
static  Node    buildTubeNode(FEContext& ctx)
{
    FEGeometryTube* geo =   new FEGeometryTube(ctx);
    auto&           p   =   geo->param();
    p.type          =   FECurveType::Line;
    p.points        =   float3s{ float3(0,0,0), float3(0,4,0) };
    p.radius        =   0.5f;
    p.tubularSegments = 4;
    p.radialSegments  = 8;
    p.closed        =   false;

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("tube");
    node->setMesh(mesh);
    return  node;
}

/// 参数化放样(双截面,应输出直纹曲面壳)
static  Node    buildLoftNode(FEContext& ctx)
{
    FEGeometryLoft* geo =   new FEGeometryLoft(ctx);
    auto&           p   =   geo->param();
    p.sections      =   {
        float3s{ float3(-1,0,-1), float3(1,0,-1), float3(1,0,1), float3(-1,0,1) },
        float3s{ float3(-0.5f,3,-0.5f), float3(0.5f,3,-0.5f), float3(0.5f,3,0.5f), float3(-0.5f,3,0.5f) }
    };
    p.closedProfile =   true;
    p.closed        =   false;

    Mesh    mesh    =   geo->triangular(attrSet());
    mesh->setGeometry(geo);

    Node    node    =   new FENode(ctx);
    node->setName("loft");
    node->setMesh(mesh);
    return  node;
}

/// 场景:面片节点(带父级变换)+ 精确 Box / Extrude / Cylinder / Cone / Sphere 等
static  Node    buildScene(FEContext& ctx)
{
    Node    root    =   new FENode(ctx);
    root->setName("root");
    root->setLocalTranslation(real3(1,2,3));
    root->setLocalScaling(real3(2,2,2));

    /// 面片节点:世界中心 = (1,2,3) + 2*(4,5,6) = (9,12,15)
    Node    cube    =   buildFacetedNode(ctx);
    cube->setLocalTranslation(real3(4,5,6));
    root->addChild(cube);

    root->addChild(buildBoxNode(ctx));
    root->addChild(buildExtrudeNode(ctx));
    root->addChild(buildCylinderNode(ctx));
    root->addChild(buildConeNode(ctx));
    root->addChild(buildSphereNode(ctx));
    root->addChild(buildPRCNNode(ctx));
    root->addChild(buildLatheNode(ctx));
    root->addChild(buildPRRTNode(ctx));
    root->addChild(buildTorusNode(ctx));
    root->addChild(buildPRDHNode(ctx));
    root->addChild(buildPRCPNode(ctx));
    root->addChild(buildEllipsoidNode(ctx));
    root->addChild(buildPyramidNode(ctx));
    root->addChild(buildPRPYNode(ctx));
    root->addChild(buildPlaneNode(ctx));
    root->addChild(buildSweepNode(ctx));
    root->addChild(buildTubeNode(ctx));
    root->addChild(buildLoftNode(ctx));
    return  root;
}

/// 将单个节点写出为独立 STEP 文本
static  String  writeNode(FEContext& ctx,Node node,const char* file)
{
    const   auto    formats =   FEFormatSTEPWriter::formatList();
    auto            writer  =   FEFileFormatHelper::queryWriter(ctx,formats[0]);
    std::filesystem::remove(file);
    if (writer == nullptr || !writer->writeFile({node.get()},file))
        return  {};
    return  readText(file);
}

/// 四棱锥: 平面多面体结构(5 面 / 8 边 / 5 顶点)
static  void    testPyramidCase(FEContext& ctx)
{
    const   String  text    =   writeNode(ctx,buildPyramidNode(ctx),"test.step.case.pyramid.step");
    check(!text.empty(),"pyramid: write ok");
    check(text.find("MANIFOLD_SOLID_BREP('pyramid'") != String::npos,"pyramid: manifold solid");
    check(countOf(text,"=ADVANCED_FACE(") == 5,"pyramid: 5 faces");
    check(countOf(text,"=PLANE(") == 5,"pyramid: 5 planes");
    check(countOf(text,"=VERTEX_POINT(") == 5,"pyramid: 5 vertices");
    check(countOf(text,"=EDGE_CURVE(") == 8,"pyramid: 8 edges");
    check(countOf(text,"=FACETED_BREP(") == 0,"pyramid: no faceted fallback");
    /// 高度 2 → 顶点 (0,0,1)
    check(text.find("(0.000000000E+00,-0.000000000E+00,1.000000000E+00)") != String::npos,"pyramid: apex at z=1");
}

/// 棱台: 平面多面体结构(6 面 / 12 边 / 8 顶点)
static  void    testPRPYCase(FEContext& ctx)
{
    const   String  text    =   writeNode(ctx,buildPRPYNode(ctx),"test.step.case.prpy.step");
    check(!text.empty(),"prpy: write ok");
    check(text.find("MANIFOLD_SOLID_BREP('prpy'") != String::npos,"prpy: manifold solid");
    check(countOf(text,"=ADVANCED_FACE(") == 6,"prpy: 6 faces");
    check(countOf(text,"=PLANE(") == 6,"prpy: 6 planes");
    check(countOf(text,"=VERTEX_POINT(") == 8,"prpy: 8 vertices");
    check(countOf(text,"=EDGE_CURVE(") == 12,"prpy: 12 edges");
    check(countOf(text,"=FACETED_BREP(") == 0,"prpy: no faceted fallback");
    /// 顶面角点 (0.5, 1, 0.5) → STEP (0.5, -0.5, 1)
    check(text.find("(5.000000000E-01,5.000000000E-01,1.000000000E+00)") != String::npos,"prpy: top corner");
}

/// 平面: 开放曲面模型(单面)
static  void    testPlaneCase(FEContext& ctx)
{
    const   String  text    =   writeNode(ctx,buildPlaneNode(ctx),"test.step.case.plane.step");
    check(!text.empty(),"plane: write ok");
    check(text.find("SHELL_BASED_SURFACE_MODEL('plane'") != String::npos,"plane: surface model");
    check(countOf(text,"=OPEN_SHELL(") == 1,"plane: open shell");
    check(countOf(text,"=ADVANCED_FACE(") == 1,"plane: 1 face");
    check(countOf(text,"=PLANE(") == 1,"plane: 1 plane");
    check(countOf(text,"=EDGE_CURVE(") == 4,"plane: 4 edges");
    check(countOf(text,"=VERTEX_POINT(") == 4,"plane: 4 vertices");
    check(countOf(text,"=MANIFOLD_SOLID_BREP(") == 0,"plane: not a solid");
    /// 宽 4、高 2 → 角点 (-2,-1,0) → STEP (-2,0,-1)
    check(text.find("(-2.000000000E+00,-0.000000000E+00,-1.000000000E+00)") != String::npos,"plane: corner (-2,-1,0)");
}

/// 扫掠: 4 段路径 × 4 条轮廓边 = 16 个直纹曲面片
static  void    testSweepCase(FEContext& ctx)
{
    const   String  text    =   writeNode(ctx,buildSweepNode(ctx),"test.step.case.sweep.step");
    check(!text.empty(),"sweep: write ok");
    check(text.find("SHELL_BASED_SURFACE_MODEL('sweep'") != String::npos,"sweep: surface model");
    check(countOf(text,"=OPEN_SHELL(") == 1,"sweep: open shell");
    check(countOf(text,"=B_SPLINE_SURFACE_WITH_KNOTS(") == 16,"sweep: 16 patches");
    check(countOf(text,"=ADVANCED_FACE(") == 16,"sweep: 16 faces");
    check(countOf(text,"=VERTEX_POINT(") == 128,"sweep: 128 vertices");
    /// 路径终点 y=4 → STEP z=4
    check(text.find(",4.000000000E+00)") != String::npos,"sweep: path end z=4");
}

/// 管道: 4 段路径 × 8 段圆截面 = 32 个直纹曲面片
static  void    testTubeCase(FEContext& ctx)
{
    const   String  text    =   writeNode(ctx,buildTubeNode(ctx),"test.step.case.tube.step");
    check(!text.empty(),"tube: write ok");
    check(text.find("SHELL_BASED_SURFACE_MODEL('tube'") != String::npos,"tube: surface model");
    check(countOf(text,"=OPEN_SHELL(") == 1,"tube: open shell");
    check(countOf(text,"=B_SPLINE_SURFACE_WITH_KNOTS(") == 32,"tube: 32 patches");
    check(countOf(text,"=ADVANCED_FACE(") == 32,"tube: 32 faces");
    check(countOf(text,"=VERTEX_POINT(") == 256,"tube: 256 vertices");
    /// 半径 0.5
    check(text.find("5.000000000E-01") != String::npos,"tube: radius 0.5");
}

/// 放样: 双截面 × 4 条轮廓边 = 4 个直纹曲面片
static  void    testLoftCase(FEContext& ctx)
{
    const   String  text    =   writeNode(ctx,buildLoftNode(ctx),"test.step.case.loft.step");
    check(!text.empty(),"loft: write ok");
    check(text.find("SHELL_BASED_SURFACE_MODEL('loft'") != String::npos,"loft: surface model");
    check(countOf(text,"=OPEN_SHELL(") == 1,"loft: open shell");
    check(countOf(text,"=B_SPLINE_SURFACE_WITH_KNOTS(") == 4,"loft: 4 patches");
    check(countOf(text,"=ADVANCED_FACE(") == 4,"loft: 4 faces");
    check(countOf(text,"=VERTEX_POINT(") == 32,"loft: 32 vertices");
    /// 第二个截面 y=3 → STEP z=3
    check(text.find("3.000000000E+00") != String::npos,"loft: second section z=3");
}

/// 回退用例: 不满足精确条件的配置仍输出面片
static  void    testFallbackCase(FEContext& ctx)
{
    {
        FEGeometryPyramid*  geo =   new FEGeometryPyramid(ctx);
        geo->param().radialSegments =   3;
        geo->param().height         =   2.0f;

        Mesh    mesh    =   geo->triangular(attrSet());
        mesh->setGeometry(geo);
        Node    node    =   new FENode(ctx);
        node->setName("pyramid3");
        node->setMesh(mesh);

        const   String  text    =   writeNode(ctx,node,"test.step.case.pyramid3.step");
        check(text.find("FACETED_BREP('pyramid3'") != String::npos,"fallback: pyramid 3 segments faceted");
        check(countOf(text,"=MANIFOLD_SOLID_BREP(") == 0,"fallback: pyramid 3 segments not brep");
    }
    {
        FEGeometryPRPY* geo =   new FEGeometryPRPY(ctx);
        auto&           p   =   geo->param();
        p.bottomXlen    =   2.0f;
        p.bottomYlen    =   2.0f;
        p.topXlen       =   0.0f;
        p.topYlen       =   1.0f;
        p.height        =   2.0f;

        Mesh    mesh    =   geo->triangular(attrSet());
        mesh->setGeometry(geo);
        Node    node    =   new FENode(ctx);
        node->setName("prpy0");
        node->setMesh(mesh);

        const   String  text    =   writeNode(ctx,node,"test.step.case.prpy0.step");
        check(text.find("FACETED_BREP('prpy0'") != String::npos,"fallback: prpy zero top faceted");
    }
}

int     main(int argc,char** argv)
{
    UNUSED(argc,argv);
    setvbuf(stdout,nullptr,_IONBF,0);
    FEContext&  ctx =   FEContext::instance();

    printf("=== test.step: STEP faceted BREP writer ===\n");

    const   auto    formats =   FEFormatSTEPWriter::formatList();
    check(!formats.empty() && String(formats[0].ext()) == ".step","format list: .step");

    auto    writer  =   FEFileFormatHelper::queryWriter(ctx,formats[0]);
    check(writer != nullptr,"registry: query step writer");
    if (writer == nullptr)
        return  1;

    const   String  file    =   "test.step.sample.step";
    std::filesystem::remove(file);

    Node    root    =   buildScene(ctx);
    check(writer->writeFile({root.get()},file),"write: step file");

    const   String  text    =   readText(file);
    check(!text.empty(),"write: file not empty");
    check(text.rfind("ISO-10303-21;",0) == 0,"step: header");
    check(text.find("FILE_SCHEMA(('CONFIG_CONTROL_DESIGN'));") != String::npos,"step: ap203 schema");

    /// 面片回退路径(未绑定几何体)
    check(text.find("FACETED_BREP('cube'") != String::npos,"step: faceted brep fallback");
    check(countOf(text,"=FACE(") == 12,"step: 12 triangle faces");
    check(countOf(text,"=VERTEX_POINT(") >= 8,"step: welded vertices present");
    check(text.find("1.000000000E+01") != String::npos,"step: world x = 10");
    check(text.find("-1.600000000E+01") != String::npos,"step: world y = -16 (z-up)");
    check(text.find("1.300000000E+01") != String::npos,"step: world z = 13 (z-up)");

    /// 精确路径:Box / Extrude 输出扫掠体而非面片
    check(countOf(text,"=EXTRUDED_AREA_SOLID(") == 2,"step: 2 extruded solids");
    check(countOf(text,"=FACETED_BREP(") == 1,"step: only fallback is faceted");
    check(text.find("EXTRUDED_AREA_SOLID('box'") != String::npos,"step: box solid");
    check(text.find("EXTRUDED_AREA_SOLID('profile'") != String::npos,"step: extrude solid");
    check(text.find("-3.000000000E+00") != String::npos,"step: box half size 3");
    check(text.find("DIRECTION('',(0.000000000E+00,-1.000000000E+00,0.000000000E+00))") != String::npos,
        "step: extrude direction -Y (z-up)");

    /// 精确路径:圆柱/圆锥/球 + 第一批几何全部输出旋转体
    check(countOf(text,"=REVOLVED_AREA_SOLID(") == 10,"step: 10 revolved solids");
    check(countOf(text,"=AXIS1_PLACEMENT(") == 10,"step: 10 revolve axes");
    check(text.find("REVOLVED_AREA_SOLID('cylinder'") != String::npos,"step: cylinder solid");
    check(text.find("REVOLVED_AREA_SOLID('cone'") != String::npos,"step: cone solid");
    check(text.find("REVOLVED_AREA_SOLID('sphere'") != String::npos,"step: sphere solid");
    check(text.find("REVOLVED_AREA_SOLID('prcn'") != String::npos,"step: prcn solid");
    check(text.find("REVOLVED_AREA_SOLID('lathe'") != String::npos,"step: lathe solid");
    check(text.find("REVOLVED_AREA_SOLID('prrt'") != String::npos,"step: prrt solid");
    check(text.find("REVOLVED_AREA_SOLID('torus'") != String::npos,"step: torus solid");
    check(text.find("REVOLVED_AREA_SOLID('prdh'") != String::npos,"step: prdh solid");
    check(text.find("REVOLVED_AREA_SOLID('prcp'") != String::npos,"step: prcp solid");
    check(text.find("REVOLVED_AREA_SOLID('ellipsoid'") != String::npos,"step: ellipsoid solid");

    /// 轮廓曲线:球/球冠/圆环为 CIRCLE,椭球为 ELLIPSE
    check(countOf(text,"=CIRCLE(") == 3,"step: 3 circle profiles");
    check(countOf(text,"=ELLIPSE(") == 2,"step: 2 ellipse profiles");
    check(countOf(text,"=TRIMMED_CURVE(") == 4,"step: 4 trimmed arcs");
    check(countOf(text,"=COMPOSITE_CURVE(") == 4,"step: 4 closed arc profiles");
    /// PRDH: 赤道半径 2*2=4, 极轴半轴 3*2=6
    check(text.find(",4.000000000E+00,6.000000000E+00)") != String::npos,"step: prdh ellipse semi axes");
    /// 球半径 2 * 根节点缩放 2 = 4
    check(text.find(",4.000000000E+00);") != String::npos,"step: scaled sphere radius");

    /// 平面多面体: 四棱锥 + 棱台
    check(countOf(text,"=MANIFOLD_SOLID_BREP(") == 2,"step: 2 manifold breps");
    check(text.find("MANIFOLD_SOLID_BREP('pyramid'") != String::npos,"step: pyramid brep");
    check(text.find("MANIFOLD_SOLID_BREP('prpy'") != String::npos,"step: prpy brep");
    check(countOf(text,"=ADVANCED_FACE(") == 64,"step: 64 advanced faces");
    check(countOf(text,"=PLANE(") == 12,"step: 12 planar faces");

    /// 曲面模型: 平面 + 扫掠 + 管道 + 放样
    check(countOf(text,"=SHELL_BASED_SURFACE_MODEL(") == 4,"step: 4 surface models");
    check(countOf(text,"=OPEN_SHELL(") == 4,"step: 4 open shells");
    check(text.find("SHELL_BASED_SURFACE_MODEL('plane'") != String::npos,"step: plane surface model");
    check(text.find("SHELL_BASED_SURFACE_MODEL('sweep'") != String::npos,"step: sweep surface model");
    check(text.find("SHELL_BASED_SURFACE_MODEL('tube'") != String::npos,"step: tube surface model");
    check(text.find("SHELL_BASED_SURFACE_MODEL('loft'") != String::npos,"step: loft surface model");
    /// Sweep 16 + Tube 32 + Loft 4 个双线性曲面片
    check(countOf(text,"=B_SPLINE_SURFACE_WITH_KNOTS(") == 52,"step: 52 bilinear patches");

    /// 六类几何体独立用例
    testPyramidCase(ctx);
    testPRPYCase(ctx);
    testPlaneCase(ctx);
    testSweepCase(ctx);
    testTubeCase(ctx);
    testLoftCase(ctx);
    testFallbackCase(ctx);

    printf("--- sample: %s ---\n",std::filesystem::absolute(file).string().c_str());
    printf("=== %d passed, %d failed ===\n",g_pass,g_fail);

    return  g_fail == 0 ? 0 : 1;
}
