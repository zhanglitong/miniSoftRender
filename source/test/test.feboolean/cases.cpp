// 差分测试用例:同一份源码分别编译链接
//   - FEBoolean  (移植版, 数学层 glm::dvecN)
//   - wizBoolean (基准版, 替换 glm 前, 数学层 la::vec)
// 只允许 include 公开头(移植版 FEManifold.h / 基准版 manifold.h)与标准库,
// 不得 include glm/linalg/core 头。
// 输出格式(RESULT/EXTRA)由 compare.ps1 解析, 见各 Emit* 函数。
#if defined(FEBOOLEAN_REF)
#include "manifold.h"
#else
#include "FEManifold.h"
#endif

#include <cstdio>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>
#include <algorithm>

// 同一份用例分别链接移植版(FE)与基准版(manifold),两者 API 一致但命名空间不同
#if defined(FEBOOLEAN_REF)
using namespace manifold;
/// 基准版沿用上游类型名,这里映射到移植版的 FE 前缀名,让同一份用例两种实现都能编译
using FEManifold = manifold::Manifold;
template<typename T>
using FETArrayView = manifold::TArrayView<T>;
#else
using namespace FE;
#endif

namespace
{
    // ---------------------------------------------------------------- 输出工具
    void Emit(const char* name, const FEManifold& m)
    {
        const Box    b    = m.BoundingBox();
        const double vol  = m.Volume();
        const double area = m.SurfaceArea();
        std::printf(
            "RESULT|%s|vol=%.17g|area=%.17g|nv=%zu|ne=%zu|nt=%zu|genus=%d|status=%d|"
            "empty=%d|x0=%.17g|y0=%.17g|z0=%.17g|x1=%.17g|y1=%.17g|z1=%.17g|tol=%.17g\n",
            name, vol, area, m.NumVert(), m.NumEdge(), m.NumTri(), m.Genus(),
            (int)m.Status(), m.IsEmpty() ? 1 : 0, b.min.x, b.min.y, b.min.z, b.max.x,
            b.max.y, b.max.z, m.GetTolerance());
        std::fflush(stdout);
    }

    void ExtraD(const char* name, const char* key, double v)
    {
        std::printf("EXTRA|%s|%s=%.17g\n", name, key, v);
        std::fflush(stdout);
    }

    void ExtraI(const char* name, const char* key, long long v)
    {
        std::printf("EXTRA|%s|%s=%lld\n", name, key, v);
        std::fflush(stdout);
    }

    // 多边形统计:数量/顶点总数/总周长/总面积(鞋带公式)
    void EmitPolys(const char* name, const Polygons& polys)
    {
        long long nPoly = (long long)polys.size();
        long long nVert = 0;
        double    perim = 0.0;
        double    area  = 0.0;
        for (size_t pi = 0; pi < polys.size(); ++pi)
        {
            const SimplePolygon& p = polys[pi];
            nVert += (long long)p.size();
            if (p.size() < 2)
                continue;
            double a = 0.0;
            double m = 0.0;
            for (size_t i = 0; i < p.size(); ++i)
            {
                const vec2& c = p[i];
                const vec2& n = p[(i + 1) % p.size()];
                a += c.x * n.y - n.x * c.y;
                const double dx = n.x - c.x;
                const double dy = n.y - c.y;
                m += std::sqrt(dx * dx + dy * dy);
            }
            area += 0.5 * a;
            perim += m;
        }
        std::printf("EXTRA|%s|polys=%lld|verts=%lld|perim=%.17g|area=%.17g\n", name, nPoly,
                    nVert, perim, std::fabs(area));
        std::fflush(stdout);
    }

    // ---------------------------------------------------------------- 几何辅助
    SimplePolygon SquarePolygon(double s)
    {
        SimplePolygon p;
        p.push_back(vec2(0.0, 0.0));
        p.push_back(vec2(s, 0.0));
        p.push_back(vec2(s, s));
        p.push_back(vec2(0.0, s));
        return p;
    }

    // L 形凹多边形 (CCW)
    SimplePolygon ConcavePolygon()
    {
        SimplePolygon p;
        p.push_back(vec2(0.0, 0.0));
        p.push_back(vec2(2.0, 0.0));
        p.push_back(vec2(2.0, 1.0));
        p.push_back(vec2(1.0, 1.0));
        p.push_back(vec2(1.0, 2.0));
        p.push_back(vec2(0.0, 2.0));
        return p;
    }

    // 绕 Y 轴旋转用的矩形截面 (x>0)
    SimplePolygon RingPolygon()
    {
        SimplePolygon p;
        p.push_back(vec2(0.5, 0.0));
        p.push_back(vec2(1.0, 0.0));
        p.push_back(vec2(1.0, 1.0));
        p.push_back(vec2(0.5, 1.0));
        return p;
    }

} // namespace

int main()
{
    // ============================================================ 1) 构造
    Emit("tet", FEManifold::Tetrahedron());
    Emit("cube_unit", FEManifold::Cube());
    Emit("cube_center", FEManifold::Cube(vec3(1.0), true));
    Emit("cube_nonuniform", FEManifold::Cube(vec3(2.0, 1.0, 0.5)));
    Emit("cube_neg", FEManifold::Cube(vec3(-1.0, 1.0, 1.0)));
    Emit("cube_zero", FEManifold::Cube(vec3(0.0)));

    Emit("cyl", FEManifold::Cylinder(2.0, 1.0));
    Emit("cyl_cone", FEManifold::Cylinder(2.0, 1.0, 0.0));
    Emit("cyl_center", FEManifold::Cylinder(2.0, 1.0, -1.0, 0, true));
    Emit("cyl_segs", FEManifold::Cylinder(1.0, 0.5, 1.0, 12));

    Emit("sphere_seg0", FEManifold::Sphere(1.0, 0));
    Emit("sphere_seg4", FEManifold::Sphere(1.0, 4));
    Emit("sphere_seg16", FEManifold::Sphere(1.0, 16));

    {
        // 球 SDF:正值表示内部
        std::function<double(vec3)> sdf = [](vec3 p)
        { return 0.5 - std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z); };
        const Box bounds(vec3(-1.0), vec3(1.0));
        Emit("levelset_0", FEManifold::LevelSet(sdf, bounds, 0.25, 0.0));
        Emit("levelset_01", FEManifold::LevelSet(sdf, bounds, 0.25, 0.1));
    }

    {
        Polygons sq;
        sq.push_back(SquarePolygon(1.0));
        Emit("extrude_sq", FEManifold::Extrude(sq, 1.0));

        Polygons concave;
        concave.push_back(ConcavePolygon());
        Emit("extrude_concave", FEManifold::Extrude(concave, 0.5));

        Emit("extrude_twist", FEManifold::Extrude(sq, 2.0, 8, 45.0));
        Emit("extrude_taper", FEManifold::Extrude(sq, 1.0, 0, 0.0, vec2(0.25, 0.5)));
        Emit("extrude_cone", FEManifold::Extrude(sq, 1.0, 0, 0.0, vec2(0.0)));

        Polygons ring;
        ring.push_back(RingPolygon());
        Emit("revolve_360", FEManifold::Revolve(ring, 16, 360.0));
        Emit("revolve_180", FEManifold::Revolve(ring, 16, 180.0));
    }

    // ============================================================ 2) 布尔
    const FEManifold cubeA = FEManifold::Cube(vec3(1.0)); // [0,1]^3
    const FEManifold cubeB = FEManifold::Cube(vec3(1.0)).Translate(vec3(0.5, 0.5, 0.5));
    Emit("bool_union_overlap", cubeA + cubeB);
    Emit("bool_diff_overlap", cubeA - cubeB);
    Emit("bool_int_overlap", cubeA ^ cubeB);

    {
        const FEManifold outer = FEManifold::Cube(vec3(2.0));
        const FEManifold inner = FEManifold::Cube(vec3(0.5)).Translate(vec3(0.5, 0.5, 0.5));
        Emit("bool_union_nested", outer + inner);
        Emit("bool_diff_nested", outer - inner);
        Emit("bool_int_nested", outer ^ inner);
    }

    {
        const FEManifold farCube = FEManifold::Cube(vec3(1.0)).Translate(vec3(5.0, 0.0, 0.0));
        Emit("bool_union_disjoint", cubeA + farCube);
        Emit("bool_diff_disjoint", cubeA - farCube);
        Emit("bool_int_disjoint", cubeA ^ farCube);
    }

    Emit("bool_union_identical", cubeA + cubeA);
    Emit("bool_diff_identical", cubeA - cubeA);
    Emit("bool_int_identical", cubeA ^ cubeA);

    Emit("bool_sphere_union", FEManifold::Sphere(1.0, 8) + cubeA);
    Emit("bool_sphere_diff", FEManifold::Sphere(1.0, 8) - cubeA);
    Emit("bool_cyl_union", FEManifold::Cylinder(2.0, 0.5) + cubeA);
    Emit("bool_cyl_int", FEManifold::Cylinder(2.0, 0.5) ^ cubeA);

    {
        // 连续三次运算链
        FEManifold chain = cubeA + cubeB;
        chain          = chain - FEManifold::Cylinder(2.0, 0.4).Translate(vec3(0.5, 0.5, 0.0));
        chain          = chain + FEManifold::Sphere(0.4, 4).Translate(vec3(1.0, 1.0, 1.0));
        Emit("bool_chain3", chain);
    }

    {
        std::vector<FEManifold> batch;
        batch.push_back(FEManifold::Cube(vec3(1.0)));
        batch.push_back(FEManifold::Cube(vec3(1.0)).Translate(vec3(0.5, 0.0, 0.0)));
        batch.push_back(FEManifold::Cube(vec3(1.0)).Translate(vec3(0.25, 0.25, 0.25)));
        Emit("bool_batch_add", FEManifold::BatchBoolean(batch, OpType::Add));
        Emit("bool_batch_sub", FEManifold::BatchBoolean(batch, OpType::Subtract));
        Emit("bool_batch_int", FEManifold::BatchBoolean(batch, OpType::Intersect));
    }

    {
        const FEManifold outer = FEManifold::Cube(vec3(2.0));
        const FEManifold cutter = FEManifold::Cube(vec3(2.0, 2.0, 1.0)).Translate(vec3(0.0, 0.0, 1.0));
        std::pair<FEManifold, FEManifold> sp = outer.Split(cutter);
        Emit("bool_split_first", sp.first);
        Emit("bool_split_second", sp.second);

        std::pair<FEManifold, FEManifold> spp = outer.SplitByPlane(vec3(0.0, 0.0, 1.0), 1.0);
        Emit("bool_splitplane_first", spp.first);
        Emit("bool_splitplane_second", spp.second);
        Emit("bool_trim_plane", outer.TrimByPlane(vec3(0.0, 0.0, 1.0), 1.0));
    }

    {
        const FEManifold empty;
        Emit("bool_empty_union", cubeA + empty);
        Emit("bool_empty_diff", cubeA - empty);
        Emit("bool_empty_int", cubeA ^ empty);
        Emit("bool_empty_minus_cube", empty - cubeA);
    }

    // ============================================================ 3) 变换
    const FEManifold baseCube = FEManifold::Cube(vec3(1.0));
    Emit("tr_translate", baseCube.Translate(vec3(1.0, -2.0, 0.5)));
    Emit("tr_scale", baseCube.Scale(vec3(2.0, 0.5, 1.5)));
    Emit("tr_rot_x", baseCube.Rotate(30.0));
    Emit("tr_rot_xyz", baseCube.Rotate(30.0, 45.0, 60.0));
    Emit("tr_rot_400", baseCube.Rotate(0.0, 0.0, 400.0));
    Emit("tr_rot_neg", baseCube.Rotate(-45.0, 0.0, 0.0));
    Emit("tr_mirror_x", baseCube.Mirror(vec3(1.0, 0.0, 0.0)));
    Emit("tr_mirror_y", baseCube.Mirror(vec3(0.0, 1.0, 0.0)));
    Emit("tr_mirror_z", baseCube.Mirror(vec3(0.0, 0.0, 1.0)));

    {
        // mat3x4:前三列为 3x3 线性部分,第四列为平移(两版均是列主序,按列构造)
        const double a  = 30.0 * 3.14159265358979323846 / 180.0;
        const double ca = std::cos(a);
        const double sa = std::sin(a);
        const mat3x4 m(vec3(ca, sa, 0.0), vec3(-sa, ca, 0.0), vec3(0.0, 0.0, 1.0),
                       vec3(0.5, -0.25, 0.75));
        Emit("tr_matrix", baseCube.Transform(m));

        const mat3x4 ms(vec3(2.0, 0.0, 0.0), vec3(0.0, 0.5, 0.0), vec3(0.0, 0.0, 1.5),
                        vec3(1.0, 2.0, 3.0));
        Emit("tr_matrix_scale", baseCube.Transform(ms));
    }

    Emit("tr_warp", baseCube.Warp([](vec3& v)
                                   { v.x += 0.2 * v.z; }));
    Emit("tr_warpbatch", baseCube.WarpBatch([](FETArrayView<vec3> vs)
                                             {
        for (vec3& v : vs)
            v.y *= 1.5; }));

    {
        const FEManifold u = cubeA + cubeB;
        Emit("tr_tolerance", u.SetTolerance(0.1));
        Emit("tr_tolerance_reduce", u.SetTolerance(1e-6));
    }

    // ============================================================ 4) 网格往返
    {
        const FEManifold cube = FEManifold::Cube(vec3(1.0));

        MeshGL g1 = cube.GetMeshGL();
        ExtraI("mesh_roundtrip", "glnv", (long long)g1.NumVert());
        ExtraI("mesh_roundtrip", "glnt", (long long)g1.NumTri());
        ExtraI("mesh_roundtrip", "glnp", (long long)g1.numProp);
        Emit("mesh_roundtrip", FEManifold(g1));

        MeshGL g2 = cube.GetMeshGL(0);
        ExtraI("mesh_roundtrip_normals", "glnv", (long long)g2.NumVert());
        ExtraI("mesh_roundtrip_normals", "glnp", (long long)g2.numProp);
        Emit("mesh_roundtrip_normals", FEManifold(g2));

        MeshGL64 g64 = cube.GetMeshGL64();
        ExtraI("mesh_roundtrip64", "glnv", (long long)g64.NumVert());
        ExtraI("mesh_roundtrip64", "glnt", (long long)g64.NumTri());
        Emit("mesh_roundtrip64", FEManifold(g64));

        MeshGL gp = (cubeA + cubeB).GetMeshGL();
        ExtraI("mesh_roundtrip_product", "glnt", (long long)gp.NumTri());
        Emit("mesh_roundtrip_product", FEManifold(gp));

        FEManifold withNormals = FEManifold::Sphere(1.0, 8).CalculateNormals(0);
        MeshGL   gprops      = withNormals.GetMeshGL();
        ExtraI("mesh_roundtrip_props", "glnv", (long long)gprops.NumVert());
        ExtraI("mesh_roundtrip_props", "glnp", (long long)gprops.numProp);
        Emit("mesh_roundtrip_props", FEManifold(gprops));
    }

    {
        // 顶点索引越界
        MeshGL oob;
        oob.vertProperties = {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f};
        oob.triVerts       = {0, 1, 3};
        Emit("mesh_err_oob", FEManifold(oob));

        // 开放边界:立方体少一个三角形(同时清掉 faceID/run 信息,避免先触发其它校验)
        MeshGL open = FEManifold::Cube(vec3(1.0)).GetMeshGL();
        open.triVerts.resize(open.triVerts.size() - 3);
        open.faceID.clear();
        open.runIndex.clear();
        open.runOriginalID.clear();
        Emit("mesh_err_open", FEManifold(open));

        // 非流形:单个三角形
        MeshGL single;
        single.vertProperties = {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f};
        single.triVerts       = {0, 1, 2};
        Emit("mesh_err_single_tri", FEManifold(single));

        // 缺少位置属性
        MeshGL missing;
        missing.numProp       = 2;
        missing.vertProperties = {0.f, 0.f, 1.f, 0.f, 0.f, 1.f};
        missing.triVerts       = {0, 1, 2};
        Emit("mesh_err_missing_prop", FEManifold(missing));

        // 非有限顶点:闭合四面体,把某个坐标改成 NaN / Inf
        MeshGL nanMesh = FEManifold::Tetrahedron().GetMeshGL();
        nanMesh.vertProperties[0] = static_cast<float>(std::nan(""));
        Emit("mesh_err_nan", FEManifold(nanMesh));

        MeshGL infMesh = FEManifold::Tetrahedron().GetMeshGL();
        infMesh.vertProperties[0] = static_cast<float>(HUGE_VAL);
        Emit("mesh_err_inf", FEManifold(infMesh));
    }

    // ============================================================ 5) 属性/拓扑
    {
        const FEManifold u = cubeA + cubeB;
        ExtraI("attrs_union", "numprop", (long long)u.NumProp());
        ExtraI("attrs_union", "numpropvert", (long long)u.NumPropVert());
        Emit("attrs_union", u);
    }
    {
        FEManifold withNormals = FEManifold::Sphere(1.0, 8).CalculateNormals(0);
        ExtraI("attrs_normals", "numprop", (long long)withNormals.NumProp());
        ExtraI("attrs_normals", "numpropvert", (long long)withNormals.NumPropVert());
        Emit("attrs_normals", withNormals);
    }
    {
        const FEManifold g1 = FEManifold::Cube(vec3(1.0));
        const FEManifold g2 = FEManifold::Cube(vec3(1.0)).Translate(vec3(2.0, 0.0, 0.0));
        Emit("mingap_far", g1);
        ExtraD("mingap_far", "gap", g1.MinGap(g2, 3.0));

        const FEManifold g3 = FEManifold::Cube(vec3(1.0)).Translate(vec3(0.5, 0.0, 0.0));
        Emit("mingap_overlap", g1);
        ExtraD("mingap_overlap", "gap", g1.MinGap(g3, 3.0));
    }

    // ============================================================ 6) 细化/平滑
    {
        const FEManifold s = FEManifold::Sphere(1.0, 8);
        Emit("refine1", s.Refine(1));
        Emit("refine2", s.Refine(2));
        Emit("refine_len", s.RefineToLength(0.5));

        const FEManifold sm = s.SmoothOut();
        Emit("smooth_out", sm);
        Emit("smooth_refine", sm.Refine(2));
        Emit("smooth_refine_tol", sm.RefineToTolerance(0.05));
    }
    {
        const FEManifold cn = FEManifold::Cube(vec3(1.0)).CalculateNormals(0);
        Emit("smooth_bynormals", cn.SmoothByNormals(0));
        Emit("smooth_bynormals_refine", cn.SmoothByNormals(0).Refine(1));
    }
    {
        // 注意:CalculateCurvature 在该版本两套库中均会崩溃(共用代码缺陷),
        // 因此改用 SetProperties 覆盖多属性槽的写入/输出路径。
        const FEManifold withProps = FEManifold::Cube(vec3(1.0)).SetProperties(
            3, [](double* p, vec3 v, const double* old)
            {
                (void)old;
                p[0] = v.x;
                p[1] = v.y;
                p[2] = v.z;
            });
        ExtraI("props_set", "numprop", (long long)withProps.NumProp());
        ExtraI("props_set", "numpropvert", (long long)withProps.NumPropVert());

        MeshGL64 mg     = withProps.GetMeshGL64();
        long long nv    = (long long)mg.NumVert();
        size_t    np    = (size_t)mg.numProp;
        double    sum0  = 0.0;
        double    sum1  = 0.0;
        double    sum2  = 0.0;
        for (long long i = 0; i < nv; ++i)
        {
            sum0 += mg.vertProperties[(size_t)i * np + 3 + 0];
            sum1 += mg.vertProperties[(size_t)i * np + 3 + 1];
            sum2 += mg.vertProperties[(size_t)i * np + 3 + 2];
        }
        ExtraD("props_set", "sum0", sum0);
        ExtraD("props_set", "sum1", sum1);
        ExtraD("props_set", "sum2", sum2);
        Emit("props_set", withProps);
    }

    // ============================================================ 7) 切片/投影
    {
        const FEManifold c = FEManifold::Cube(vec3(1.0));
        Emit("slice_mid", c);
        EmitPolys("slice_mid", c.Slice(0.5));
        Emit("slice_low", c);
        EmitPolys("slice_low", c.Slice(0.0));
        Emit("slice_top", c);
        EmitPolys("slice_top", c.Slice(1.0));

        Emit("project_cube", c);
        EmitPolys("project_cube", c.Project());

        const FEManifold cyl = FEManifold::Cylinder(1.0, 0.5, -1.0, 16);
        Emit("project_cyl", cyl);
        EmitPolys("project_cyl", cyl.Project());
    }

    // ============================================================ 8) Compose/Decompose
    {
        const FEManifold two = FEManifold::Cube(vec3(1.0)) +
                             FEManifold::Cube(vec3(1.0)).Translate(vec3(3.0, 0.0, 0.0));
        const std::vector<FEManifold> parts = two.Decompose();
        ExtraI("decompose_two", "count", (long long)parts.size());
        double    sumVol = 0.0;
        long long sumTri = 0;
        for (size_t i = 0; i < parts.size(); ++i)
        {
            sumVol += parts[i].Volume();
            sumTri += (long long)parts[i].NumTri();
        }
        ExtraD("decompose_two", "sumvol", sumVol);
        ExtraI("decompose_two", "sumtri", sumTri);
        Emit("decompose_two", two);

        Emit("compose_two", FEManifold::Compose(parts));

        const FEManifold          hollow    = FEManifold::Cube(vec3(2.0)) -
                                            FEManifold::Cube(vec3(0.5)).Translate(vec3(0.75, 0.75, 0.75));
        const std::vector<FEManifold> nested = hollow.Decompose();
        ExtraI("decompose_nested", "count", (long long)nested.size());
        Emit("decompose_nested", hollow);
    }
    {
        const FEManifold prod = FEManifold::Cube(vec3(1.0)) +
                              FEManifold::Cube(vec3(1.0)).Translate(vec3(0.5, 0.0, 0.0));
        Emit("original_id_product", prod);
        ExtraI("original_id_product", "isoriginal", prod.OriginalID() >= 0 ? 1 : 0);

        Emit("original_id_orig", cubeA);
        ExtraI("original_id_orig", "isoriginal", cubeA.OriginalID() >= 0 ? 1 : 0);

        const FEManifold aso = prod.AsOriginal();
        Emit("as_original", aso);
        ExtraI("as_original", "isoriginal", aso.OriginalID() >= 0 ? 1 : 0);

        const uint32_t r1 = FEManifold::ReserveIDs(3);
        const uint32_t r2 = FEManifold::ReserveIDs(3);
        ExtraI("as_original", "reserve_ok", (r2 - r1 == 3u) ? 1 : 0);
    }

    // ============================================================ 9) 错误路径(非法参数构造)
    Emit("err_cylinder_zero", FEManifold::Cylinder(0.0, 1.0));
    Emit("err_sphere_neg", FEManifold::Sphere(-1.0));
    Emit("err_extrude_empty", FEManifold::Extrude(Polygons{}, 1.0));

    return 0;
}
