/// test.boolean
/// FEMesh 布尔运算测试(纯 CPU,不需要显卡):
///   1. 两个相交立方体的并/差/交集体积正确
///   2. 结果网格带单位法线与索引三角面
///   3. 非封闭网格作为输入时返回 nullptr
///   4. 不相交立方体并集体积为两者之和

#include    <cstdio>
#include    <cmath>
#include    <vector>

#include    "../../inc/FEContext.hpp"
#include    "../../inc/FEFormatHelper.hpp"
#include    "../../inc/mesh/FEMesh.hpp"
#include    "../../inc/mesh/FEMeshBuilder.hpp"
#include    "../../inc/mesh/FEMeshBoolean.hpp"
#include    "../../inc/mesh/FEDrawArray.hpp"
#include    "../../inc/mesh/FEDrawElementUint8.hpp"
#include    "../../inc/mesh/FEDrawElementUint16.hpp"
#include    "../../inc/mesh/FEDrawElementUint32.hpp"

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

    /// <summary>
    /// 构建立方体网格(8 顶点 / 12 三角面),位置为中心 + 尺寸
    /// </summary>
    Mesh    makeBox(FEContext& ctx,const float center[3],const float size[3])
    {
        floats  poss(24);
        const   float   hx  =   size[0] * 0.5f;
        const   float   hy  =   size[1] * 0.5f;
        const   float   hz  =   size[2] * 0.5f;
        for (int i = 0; i < 8; ++i)
        {
            const   float   sx  =   (i & 1) ?   hx  :   -hx;
            const   float   sy  =   (i & 2) ?   hy  :   -hy;
            const   float   sz  =   (i & 4) ?   hz  :   -hz;
            poss[size_t(i) * 3 + 0] =   center[0] + sx;
            poss[size_t(i) * 3 + 1] =   center[1] + sy;
            poss[size_t(i) * 3 + 2] =   center[2] + sz;
        }
        const   uints   indices =
        {
            0,2,3, 0,3,1,   4,5,7, 4,7,6,
            0,1,5, 0,5,4,   2,6,7, 2,7,3,
            0,4,6, 0,6,2,   1,3,7, 1,7,5
        };
        const   Attrs   attrs   =   {   FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT)   };
        return  FEMeshBuilder::makeMesh(ctx,attrs,poss,floats{},Rgba8s{},floats{},indices);
    }

    /// <summary>
    /// 构建单个三角面(非封闭,用于失败路径测试)
    /// </summary>
    Mesh    makeTriangle(FEContext& ctx)
    {
        const   floats  poss    =   {   0.0f,0.0f,0.0f, 1.0f,0.0f,0.0f, 0.0f,1.0f,0.0f };
        const   uints   indices =   {   0,1,2 };
        const   Attrs   attrs   =   {   FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT)   };
        return  FEMeshBuilder::makeMesh(ctx,attrs,poss,floats{},Rgba8s{},floats{},indices);
    }

    /// <summary>
    /// 读取网格位置与三角索引
    /// </summary>
    bool    readMesh(const FEMesh& mesh,std::vector<float>& positions,std::vector<uint32>& indices)
    {
        positions.clear();
        indices.clear();

        const   FEAttribyteBuffer*  pos =   nullptr;
        for (const auto& var : mesh.buffers())
        {
            if (var.attr().slot() == IS_VERTEX_POS)
            {
                pos =   &var;
                break;
            }
        }
        if (pos == nullptr || pos->data() == nullptr)
            return  false;
        floats  decoded;
        if (!FEVertexFormat::unpack(pos->data(),pos->count(),pos->attr().format(),decoded))
            return  false;
        const   size_t  components  =   decoded.size() / pos->count();
        if (components < 3)
            return  false;
        positions.resize(size_t(pos->count()) * 3);
        for (uint32 i = 0; i < pos->count(); ++i)
        {
            positions[size_t(i) * 3 + 0]    =   decoded[size_t(i) * components + 0];
            positions[size_t(i) * 3 + 1]    =   decoded[size_t(i) * components + 1];
            positions[size_t(i) * 3 + 2]    =   decoded[size_t(i) * components + 2];
        }

        for (const auto& var : mesh.primitives())
        {
            if (!var || var->primitive() != PRI_TRIANGLES)
                continue;
            switch (var->type())
            {
            case DRAW_ARRAY:
                {
                    const   auto*   pri =   var->as<FEDrawArray>();
                    for (uint32 i = 0; i < pri->count(); ++i)
                        indices.push_back(pri->start() + i);
                }
                break;
            case DRAW_ELEMENT_UINT8:
                {
                    const   auto*   pri =   var->as<FEDrawElementUint8>();
                    for (auto v : pri->index())
                        indices.push_back(v);
                }
                break;
            case DRAW_ELEMENT_UINT16:
                {
                    const   auto*   pri =   var->as<FEDrawElementUint16>();
                    for (auto v : pri->index())
                        indices.push_back(v);
                }
                break;
            case DRAW_ELEMENT_UINT32:
                {
                    const   auto*   pri =   var->as<FEDrawElementUint32>();
                    for (auto v : pri->index())
                        indices.push_back(v);
                }
                break;
            default:
                break;
            }
        }
        return  !positions.empty() && !indices.empty() && (indices.size() % 3) == 0;
    }

    /// <summary>
    /// 计算封闭网格体积(有向体积绝对值)
    /// </summary>
    double  meshVolume(const FEMesh& mesh)
    {
        std::vector<float>  positions;
        std::vector<uint32> indices;
        if (!readMesh(mesh,positions,indices))
            return  -1.0;
        double  volume  =   0.0;
        for (size_t t = 0; t < indices.size() / 3; ++t)
        {
            const   uint32  i0  =   indices[t * 3 + 0];
            const   uint32  i1  =   indices[t * 3 + 1];
            const   uint32  i2  =   indices[t * 3 + 2];
            const   float*  p0  =   &positions[size_t(i0) * 3];
            const   float*  p1  =   &positions[size_t(i1) * 3];
            const   float*  p2  =   &positions[size_t(i2) * 3];
            const   double  cx  =   double(p1[1]) * double(p2[2]) - double(p1[2]) * double(p2[1]);
            const   double  cy  =   double(p1[2]) * double(p2[0]) - double(p1[0]) * double(p2[2]);
            const   double  cz  =   double(p1[0]) * double(p2[1]) - double(p1[1]) * double(p2[0]);
            volume  +=  (double(p0[0]) * cx + double(p0[1]) * cy + double(p0[2]) * cz) / 6.0;
        }
        return  std::fabs(volume);
    }

    /// <summary>
    /// 检查网格法线属性是否为接近单位长度
    /// </summary>
    bool    hasUnitNormals(const FEMesh& mesh)
    {
        for (const auto& var : mesh.buffers())
        {
            if (var.attr().slot() != IS_VERTEX_NOR)
                continue;
            if (var.data() == nullptr || var.attr().format() != FMT_R32G32B32_FLOAT)
                return  false;
            const   float*  data    =   (const float*)var.data();
            const   uint    count   =   var.count();
            if (count == 0)
                return  false;
            for (uint i = 0; i < count; ++i)
            {
                const   float   x   =   data[size_t(i) * 3 + 0];
                const   float   y   =   data[size_t(i) * 3 + 1];
                const   float   z   =   data[size_t(i) * 3 + 2];
                const   float   len =   std::sqrt(x * x + y * y + z * z);
                if (std::fabs(len - 1.0f) > 1e-3f)
                    return  false;
            }
            return  true;
        }
        return  false;
    }

    bool    near(double a,double b,double eps = 1e-3)
    {
        return  std::fabs(a - b) <= eps;
    }
}

int     main(int,char**)
{
    FEContext&  ctx =   FEContext::instance();

    /// 两个单位立方体,沿 X 轴偏移 0.5(重叠体积 0.5)
    const   float   sizeA[3]    =   { 1.0f,1.0f,1.0f };
    const   float   cA[3]       =   { 0.0f,0.0f,0.0f };
    const   float   cB[3]       =   { 0.5f,0.0f,0.0f };
    Mesh    boxA    =   makeBox(ctx,cA,sizeA);
    Mesh    boxB    =   makeBox(ctx,cB,sizeA);
    check(boxA != nullptr && boxB != nullptr,"input boxes built");
    check(FEMeshBoolean::isBooleanReady(*boxA),"input box is boolean ready");

    Mesh    uni     =   FEMeshBoolean::unite(ctx,*boxA,*boxB);
    Mesh    dif     =   FEMeshBoolean::difference(ctx,*boxA,*boxB);
    Mesh    inter   =   FEMeshBoolean::intersect(ctx,*boxA,*boxB);

    check(uni != nullptr,  "union result not null");
    check(dif != nullptr,  "difference result not null");
    check(inter != nullptr,"intersection result not null");

    if (uni)
        check(near(meshVolume(*uni),1.5),"union volume = 1.5");
    if (dif)
        check(near(meshVolume(*dif),0.5),"difference volume = 0.5");
    if (inter)
        check(near(meshVolume(*inter),0.5),"intersection volume = 0.5");

    if (uni)
        check(hasUnitNormals(*uni),"union normals are unit length");
    if (inter)
        check(hasUnitNormals(*inter),"intersection normals are unit length");

    /// 不相交立方体:并集体积 2.0
    const   float   cFar[3] =   { 10.0f,0.0f,0.0f };
    Mesh    boxFar  =   makeBox(ctx,cFar,sizeA);
    Mesh    uniFar  =   FEMeshBoolean::unite(ctx,*boxA,*boxFar);
    check(uniFar != nullptr,"disjoint union not null");
    if (uniFar)
        check(near(meshVolume(*uniFar),2.0),"disjoint union volume = 2.0");

    /// 非封闭网格:布尔转换应失败
    Mesh    tri     =   makeTriangle(ctx);
    check(tri != nullptr,"open triangle built");
    check(!FEMeshBoolean::isBooleanReady(*tri) || FEMeshBoolean::intersect(ctx,*tri,*boxA) == nullptr,
          "open mesh is rejected");

    printf("=== %d passed, %d failed ===\n",g_pass,g_fail);
    return  g_fail == 0 ? 0 : 1;
}
