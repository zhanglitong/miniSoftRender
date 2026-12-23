/// test.holes
/// 布尔开孔测试 - 步骤 2(差集):
///   1. 创建 100 x 100 x 10 的长方体(以原点为中心)
///   2. 创建半径 40、高 40 的圆柱(沿 Z 轴, 穿过长方体)
///   3. FEMeshBoolean::difference(长方体, 圆柱) 开出贯通孔并渲染结果
/// 用法: test.holes.exe [--vulkan|--webgpu]

#include    <chrono>
#include    <cmath>
#include    <cstdio>
#include    <iostream>

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/FEAppHelper.hpp"
#include    "../../../inc/FEFormatHelper.hpp"
#include    "../../../inc/graphic/FEScene.h"
#include    "../../../inc/material/FEMaterialPBR.hpp"
#include    "../../../inc/mesh/FEMesh.hpp"
#include    "../../../inc/mesh/FEMeshBuilder.hpp"
#include    "../../../inc/mesh/FEMeshBoolean.hpp"
#include    "../../../inc/mesh/FEDrawArray.hpp"
#include    "../../../inc/mesh/FEDrawElementUint8.hpp"
#include    "../../../inc/mesh/FEDrawElementUint16.hpp"
#include    "../../../inc/mesh/FEDrawElementUint32.hpp"
#include    "../../../inc/geometry/FEGeometryBox.hpp"
#include    "../../../inc/geometry/FEGeometryCylinder.hpp"

using   namespace   FE;

USING_PLUGIN(rs_vulkan);
USING_PLUGIN(rs_webgpu);

namespace
{
    constexpr float kPlateSize         =   100.0f;              ///< 长方体 XY 尺寸
    constexpr float kPlateThickness    =   10.0f;               ///< 长方体厚度(Z)
    constexpr float kCylinderRadius    =   40.0f;               ///< 圆柱半径
    constexpr float kCylinderHeight    =   40.0f;               ///< 圆柱高度(穿过 10 厚的板)
    constexpr uint  kCylinderSegments  =   64;                  ///< 圆柱圆周分段
    constexpr float kHoleRadius        =   0.4f;                ///< 通孔半径
    constexpr float kHolePitch         =   1.0f;                ///< 通孔间距
    constexpr int   kHoleGridCount     =   100;                 ///< 每方向孔数(100x100=10000)
    constexpr uint  kHoleSegments      =   12;                  ///< 通孔圆周分段

    /// 长方体(由 FEGeometryBox 生成, 每面独立顶点共 24 顶点), 以原点为中心
    Mesh    makeBox(FEContext& ctx,float sx,float sy,float sz)
    {
        FEGeometryBox   geo(ctx);
        geo.param()._size   =   float3(sx,sy,sz);
        geo.param()._segs   =   uint3(1,1,1);
        const   Attrs   attrs   =   {   FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT)   };
        return  geo.triangular(attrs);
    }

    /// 读取网格的位置与三角索引(定义见文件后面)
    bool    readMesh(Mesh mesh,floats& positions,uints& indices);

    /// 向三角面汤追加一个沿 Z 轴的封闭圆柱(cx,cy 为中心), 圆柱由 FEGeometryCylinder 生成
    void    appendCylinderZ(FEContext& ctx,floats& poss,uints& indices,float cx,float cy
                           ,float radius,float height,uint segments)
    {
        FEGeometryCylinder  geo(ctx);
        FEParamCylinder&    param   =   geo.param();
        param.radiusTop         =   radius;
        param.radiusBottom      =   radius;
        param.height            =   height;
        param.radialSegments    =   segments;
        param.heightSegments    =   1;
        param.openEnded         =   false;
        const   Attrs   attrs   =   {   FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT)   };
        Mesh    mesh    =   geo.triangular(attrs);
        if (mesh == nullptr)
            return;
        floats  localPos;
        uints   localIdx;
        if (!readMesh(mesh,localPos,localIdx))
            return;
        const   uint    base    =   uint(poss.size() / 3);
        /// FEGeometryCylinder 沿 Y 轴生成: 绕 X 轴 +90° 旋转到 Z 轴后平移到 (cx,cy)
        /// 接缝列由 sin(2π) 产生极小非零误差, 对齐到 1e-4 网格使精确去重能闭合
        auto    snap    =   [](float v) { return  std::round(v * 10000.0f) / 10000.0f; };
        for (size_t i = 0; i + 2 < localPos.size(); i += 3)
        {
            poss.push_back(snap(localPos[i + 0] + cx));
            poss.push_back(snap(-localPos[i + 2] + cy));
            poss.push_back(snap(localPos[i + 1]));
        }
        for (auto idx : localIdx)
            indices.push_back(base + idx);
    }

    /// 沿 Z 轴的封闭圆柱(由 FEGeometryCylinder 生成), 作为布尔差集输入
    Mesh    makeCylinderZ(FEContext& ctx,float radius,float height,uint segments)
    {
        floats  poss;
        uints   indices;
        appendCylinderZ(ctx,poss,indices,0.0f,0.0f,radius,height,segments);
        const   Attrs   attrs   =   {   FEAttribute(IS_VERTEX_POS,FMT_R32G32B32_FLOAT)   };
        return  FEMeshBuilder::makeMesh(ctx,attrs,poss,floats{},Rgba8s{},floats{},indices);
    }

    /// 简单 PBR 材质: 漫反射色 + 粗糙介电体
    FEMaterialPBR*  makeMaterial(FEContext& ctx,const float4& diffuse,float roughness)
    {
        FEMaterialPBR*  mat =   new FEMaterialPBR(ctx);
        mat->data()._value._diffuse    =   diffuse;
        mat->data()._value._metallic   =   0.0f;
        mat->data()._value._roughness  =   roughness;
        mat->data()._value._emissive   =   float4(0.0f,0.0f,0.0f,1.0f);
        mat->data().update();
        return  mat;
    }

    /// 读取网格位置与三角索引(用于按面校验法线/朝向)
    bool    readMesh(Mesh mesh,floats& positions,uints& indices)
    {
        positions.clear();
        indices.clear();
        const   FEAttribyteBuffer*  pos =   nullptr;
        for (const auto& var : mesh->buffers())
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
        for (const auto& var : mesh->primitives())
        {
            if (!var || var->primitive() != PRI_TRIANGLES)
                continue;
            switch (var->type())
            {
            case DRAW_ARRAY:
                {
                    const   auto*   pri =   var->as<FEDrawArray>();
                    for (uint32 i = 0; i < pri->count(); ++i)
                        indices.push_back(uint32(int(pri->start()) + int(i)));
                }
                break;
            case DRAW_ELEMENT_UINT8:
                {
                    const   auto*   pri =   var->as<FEDrawElementUint8>();
                    for (auto v : pri->index())
                        indices.push_back(uint32(v));
                }
                break;
            case DRAW_ELEMENT_UINT16:
                {
                    const   auto*   pri =   var->as<FEDrawElementUint16>();
                    for (auto v : pri->index())
                        indices.push_back(uint32(v));
                }
                break;
            case DRAW_ELEMENT_UINT32:
                {
                    const   auto*   pri =   var->as<FEDrawElementUint32>();
                    for (auto v : pri->index())
                        indices.push_back(uint32(v));
                }
                break;
            default:
                break;
            }
        }
        return  !positions.empty() && !indices.empty() && (indices.size() % 3) == 0;
    }

    /// 有符号体积(水密且朝外时为正)
    double  meshVolume(Mesh mesh)
    {
        floats  positions;
        uints   indices;
        if (!readMesh(mesh,positions,indices))
            return  0.0;
        double  volume  =   0.0;
        for (size_t t = 0; t < indices.size() / 3; ++t)
        {
            const   float*  a   =   &positions[size_t(indices[t * 3 + 0]) * 3];
            const   float*  b   =   &positions[size_t(indices[t * 3 + 1]) * 3];
            const   float*  c   =   &positions[size_t(indices[t * 3 + 2]) * 3];
            const   double  e1x =   double(b[0]) - a[0];
            const   double  e1y =   double(b[1]) - a[1];
            const   double  e1z =   double(b[2]) - a[2];
            const   double  e2x =   double(c[0]) - a[0];
            const   double  e2y =   double(c[1]) - a[1];
            const   double  e2z =   double(c[2]) - a[2];
            const   double  nx  =   e1y * e2z - e1z * e2y;
            const   double  ny  =   e1z * e2x - e1x * e2z;
            const   double  nz  =   e1x * e2y - e1y * e2x;
            volume  +=  (double(a[0]) * nx + double(a[1]) * ny + double(a[2]) * nz) / 6.0;
        }
        return  volume;
    }

    /// 打印网格统计信息
    void    printMesh(const char* name,Mesh mesh)
    {
        uint    posCount    =   0;
        uint    norCount    =   0;
        if (auto* p = mesh->get(FEAttribute(IS_VERTEX_POS)))
            posCount    =   p->count();
        if (auto* n = mesh->get(FEAttribute(IS_VERTEX_NOR)))
            norCount    =   n->count();
        const auto& aabb    =   mesh->updateAabb();
        std::cout << name << ": pos=" << posCount
                  << " nor=" << norCount
                  << " primitives=" << mesh->primitives().size()
                  << " aabb=[" << aabb._minimum.x << "," << aabb._minimum.y << "," << aabb._minimum.z
                  << "]-["    << aabb._maximum.x << "," << aabb._maximum.y << "," << aabb._maximum.z << "]"
                  << std::endl;
        std::cout.flush();
    }
}

int     main(int argc, char** argv)
{
    std::setvbuf(stdout,nullptr,_IONBF,0);
    FEUuid  rendererId  =   RS_VULKAN;
    for (int i = 1; i < argc; ++i)
    {
        const char* arg = argv[i];
        if (_stricmp(arg, "--webgpu") == 0 || _stricmp(arg, "-webgpu") == 0 ||
            _stricmp(arg, "/webgpu") == 0)
            rendererId = RS_WEBGPU;
        else if (_stricmp(arg, "--vulkan") == 0 || _stricmp(arg, "-vulkan") == 0 ||
                 _stricmp(arg, "/vulkan") == 0)
            rendererId = RS_VULKAN;
    }

    FEContext&  ctx =   FEContext::instance();
    FEScene*    pScene  =   nullptr;

    FEApp::CreateInfo  info   =   {};
    info._width     =   1280;
    info._height    =   720;
    info._notify    =   [&](const FEMessage& msg)
    {
        if (pScene)
            pScene->onMessage(msg);
    };
    App app =   FEAppHelper::create(ctx, info);
    if (app == nullptr)
    {
        std::cerr << "create app failed" << std::endl;
        return  1;
    }
    ctx.setWindow(app.get());
    ctx.setWorkPath(app->path());
    ctx.setResourcePath(app->path() + "/../");

    Scene   scene   =   new FEScene(ctx);
    pScene          =   scene.get();
    if (!scene->setup(app, rendererId))
    {
        std::cerr << "scene setup failed" << std::endl;
        scene   =   nullptr;
        app->destroy();
        return  1;
    }

    bool    passed  =   false;
    {
        /// 1. 长方体 100 x 100 x 10 (FEGeometryBox 生成, 每面独立 4 顶点共 24 顶点)
        Mesh    plate   =   makeBox(ctx,kPlateSize,kPlateSize,kPlateThickness);
        printMesh("plate",plate);

        /// 2. 圆柱: 半径 40, 高 40, 沿 Z 轴穿过板(逐面独立顶点, 未焊接输入)
        Mesh    cylinder    =   makeCylinderZ(ctx,kCylinderRadius,kCylinderHeight,kCylinderSegments);
        printMesh("cylinder",cylinder);

        /// 3. 布尔差集: 板 - 圆柱
        Mesh    result  =   nullptr;
        double  boolMs  =   0.0;
        if (plate != nullptr && cylinder != nullptr)
        {
            const   auto    t0  =   std::chrono::steady_clock::now();
            result  =   FEMeshBoolean::difference(ctx,*plate,*cylinder);
            const   auto    t1  =   std::chrono::steady_clock::now();
            boolMs  =   std::chrono::duration<double,std::milli>(t1 - t0).count();
        }
        if (result != nullptr)
        {
            printMesh("result",result);
            std::cout << "booleanMs=" << boolMs << std::endl;
            /// 法线/朝向诊断(按三角面): 顶面朝 +Z, 孔壁朝轴心(-径向), 体积应接近解析值
            {
                floats  positions;
                uints   indices;
                if (readMesh(result,positions,indices))
                {
                    const   float   zTop    =   kPlateThickness * 0.5f;
                    const   float   zBot    =   -zTop;
                    auto    onWall  =   [&](const float* p)
                    {
                        const   float   r   =   std::sqrt(p[0] * p[0] + p[1] * p[1]);
                        return  std::fabs(r - kCylinderRadius) < 2e-2f
                            &&  (std::fabs(p[2] - zTop) < 1e-3f || std::fabs(p[2] - zBot) < 1e-3f);
                    };
                    uint    topTris =   0;
                    uint    topBad  =   0;
                    uint    wallTris=   0;
                    uint    wallBad =   0;
                    double  volume  =   0.0;
                    for (size_t t = 0; t < indices.size() / 3; ++t)
                    {
                        const   float*  a   =   &positions[size_t(indices[t * 3 + 0]) * 3];
                        const   float*  b   =   &positions[size_t(indices[t * 3 + 1]) * 3];
                        const   float*  c   =   &positions[size_t(indices[t * 3 + 2]) * 3];
                        const   double  e1x =   b[0] - a[0];
                        const   double  e1y =   b[1] - a[1];
                        const   double  e1z =   b[2] - a[2];
                        const   double  e2x =   c[0] - a[0];
                        const   double  e2y =   c[1] - a[1];
                        const   double  e2z =   c[2] - a[2];
                        double  fnx =   e1y * e2z - e1z * e2y;
                        double  fny =   e1z * e2x - e1x * e2z;
                        double  fnz =   e1x * e2y - e1y * e2x;
                        volume  +=  (double(a[0]) * fnx + double(a[1]) * fny + double(a[2]) * fnz) / 6.0;
                        const   double  len =   std::sqrt(fnx * fnx + fny * fny + fnz * fnz);
                        if (len <= 1e-20)
                            continue;
                        fnx /= len;
                        fny /= len;
                        fnz /= len;

                        if (std::fabs(a[2] - zTop) < 1e-3f && std::fabs(b[2] - zTop) < 1e-3f
                            &&  std::fabs(c[2] - zTop) < 1e-3f)
                        {
                            ++topTris;
                            if (fnz < 0.9)
                                ++topBad;
                        }
                        if (onWall(a) && onWall(b) && onWall(c))
                        {
                            ++wallTris;
                            const   double  rad =   (a[0] * fnx + a[1] * fny) / kCylinderRadius;
                            if (rad > -0.9)
                                ++wallBad;
                        }
                    }
                    const   double  expected    =   100.0 * 100.0 * 10.0
                                                -   0.5 * 64.0 * 40.0 * 40.0 * std::sin(6.28318530718 / 64.0) * 10.0;
                    std::cout   << "face diag: topTris=" << topTris 
                                << " topBad="   << topBad
                                << " wallTris=" << wallTris 
                                << " wallBad="  << wallBad
                                << " volume="   << volume 
                                << " expected=" << expected 
                                << std::endl;
                }
            }
            std::cout.flush();
        }

        passed  =   result != nullptr;
        Mesh    gridResult  =   nullptr;
        if (passed)
        {
            /// 回归: 100x100 间距 1, 共 10000 个通孔, 用 1 个圆柱 + 10000 个实例变换描述切削体
            {
                mat4rs  transforms;
                transforms.reserve(size_t(kHoleGridCount) * size_t(kHoleGridCount));
                for (int gy = 0; gy < kHoleGridCount; ++gy)
                {
                    for (int gx = 0; gx < kHoleGridCount; ++gx)
                    {
                        const   float   cx  =   (float(gx) - (float(kHoleGridCount) - 1.0f) * 0.5f) * kHolePitch;
                        const   float   cy  =   (float(gy) - (float(kHoleGridCount) - 1.0f) * 0.5f) * kHolePitch;
                        mat4r   m(1.0);
                        m[3]    =   real4(cx,cy,0.0,1.0);
                        transforms.push_back(m);
                    }
                }
                Mesh    holeCyl =   makeCylinderZ(ctx,kHoleRadius,kPlateThickness + 0.4f,kHoleSegments);
                const   auto    t0  =   std::chrono::steady_clock::now();
                gridResult  =   FEMeshBoolean::difference(ctx,*plate,*holeCyl,transforms);
                const   auto    t1  =   std::chrono::steady_clock::now();
                const   double  ms  =   std::chrono::duration<double,std::milli>(t1 - t0).count();
                const   double  expectedGrid    =   100.0 * 100.0 * 10.0
                                                -   100.0 * 100.0 * 0.5 * double(kHoleSegments)
                                                *   double(kHoleRadius) * double(kHoleRadius)
                                                *   std::sin(6.28318530718 / double(kHoleSegments)) * 10.0;
                if (gridResult != nullptr)
                {
                    printMesh("result100x100",gridResult);
                    const   double  vol =   meshVolume(gridResult);
                    std::cout << "gridBooleanMs=" << ms
                              << " volume=" << vol << " expected=" << expectedGrid << std::endl;
                    /// 顶点按 1e-4 网格对齐, 体积偏差约 1e-5, 这里用 1e-3 相对容差
                    passed  =   passed && (std::fabs(vol - expectedGrid) < expectedGrid * 1e-3);
                }
                else
                {
                    std::cout << "result100x100: boolean failed" << std::endl;
                    passed  =   false;
                }
            }

            Node    node    =   new FENode(ctx);
            node->setName("plate_with_holes");
            node->setMesh(gridResult != nullptr ? gridResult : result);
            node->setMaterial(makeMaterial(ctx,float4(0.72f,0.74f,0.78f,1.0f),0.45f));
            node->makeDirty();
            node->update();
            scene->dispatchNodesToSystem({node});
            /// 登记到节点树:锚点点选走 nodeTree 的顶层节点做射线拾取,
            /// 只分发不登记时场景里没有可拾取对象,点选锚点不会生效
            scene->addNodesToTree({node});
        }
    }

    if (!passed)
    {
        std::cerr << "build geometry failed" << std::endl;
        scene   =   nullptr;
        app->destroy();
        return  1;
    }
    std::cout << "geometry ok, entering render loop..." << std::endl;

    /// dispatchNodesToSystem 会按节点包围盒自动取景, 因此相机设置放在其后
    {
        const   real3   eye     =   real3(0.0f,-150.0f,130.0f);
        const   real3   target  =   real3(0.0f,0.0f,0.0f);
        const   real3   up      =   real3(0.0f,0.0f,1.0f);
        if (auto  cam =   scene->camera())
        {
            cam->setEye(eye);
            cam->setTarget(target);
            cam->setUp(up);
            cam->update();
        }
        /// 渲染实际使用查看器自己的相机, 需同步一份
        if (Viewer  viewer =   scene->viewerMgr().activeViewer())
        {
            if (auto  vcam =   viewer->camera())
            {
                vcam->setEye(eye);
                vcam->setTarget(target);
                vcam->setUp(up);
                vcam->update();
            }
        }
    }

    app->run();

    scene   =   nullptr;
    app->destroy();

    return  0;
}
