#include "manifold/common.h"

#include <cmath>
#include <cstddef>
#include <limits>
#include <type_traits>

#include "unit_test.hpp"

#if defined(__has_include)
#if __has_include("E:/work/wizplayercmake/wizBoolean/manifold/include/manifold/linalg.h")
#include "E:/work/wizplayercmake/wizBoolean/manifold/include/manifold/linalg.h"
#define UNIT_HAS_LINALG_REF 1
#endif
#endif

namespace
{
    /// <summary>
    /// 校验双击胶水层 isfinite 的标量分支。
    /// </summary>
    void TestIsFiniteScalar()
    {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();

        CHECK(manifold::isfinite(0.0), "isfinite(double): 0 有限");
        CHECK(manifold::isfinite(-1.5e300), "isfinite(double): 大负数有限");
        CHECK(!manifold::isfinite(nan), "isfinite(double): NaN 非有限");
        CHECK(!manifold::isfinite(inf), "isfinite(double): +Inf 非有限");
        CHECK(!manifold::isfinite(-inf), "isfinite(double): -Inf 非有限");
    }

    /// <summary>
    /// 校验 isfinite 的向量分支(返回布尔向量)。
    /// </summary>
    void TestIsFiniteVector()
    {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();

        const manifold::vec3 good(1.0, -2.0, 3.0);
        CHECK(glm::all(manifold::isfinite(good)), "isfinite(vec3): 全部分量有限");

        manifold::vec3 withNan = good;
        withNan.y             = nan;
        const glm::bvec3 maskNaN = manifold::isfinite(withNan);
        CHECK(maskNaN.x && !maskNaN.y && maskNaN.z, "isfinite(vec3): 单分量 NaN 定位正确");
        CHECK(!glm::all(maskNaN), "isfinite(vec3): 含 NaN 时 glm::all 为 false");

        const manifold::vec2 withInf(1.0, inf);
        const glm::bvec2 maskInf = manifold::isfinite(withInf);
        CHECK(maskInf.x && !maskInf.y, "isfinite(vec2): 单分量 Inf 定位正确");
    }

    /// <summary>
    /// 校验 isfinite 的矩阵分支(所有分量均需有限)。
    /// </summary>
    void TestIsFiniteMatrix()
    {
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();

        manifold::mat3 good(1.0);
        good[0][1] = 2.5;
        CHECK(manifold::isfinite(good), "isfinite(mat3): 正常矩阵有限");

        manifold::mat3 withNan(1.0);
        withNan[1][1] = nan;
        CHECK(!manifold::isfinite(withNan), "isfinite(mat3): 含 NaN 时非有限");

        manifold::mat4 withInf(1.0);
        withInf[3][0] = inf;
        CHECK(!manifold::isfinite(withInf), "isfinite(mat4): 含 Inf 时非有限");

        manifold::mat3x4 affine(manifold::vec3(1.0, 0.0, 0.0), manifold::vec3(0.0, 1.0, 0.0),
                                manifold::vec3(0.0, 0.0, 1.0), manifold::vec3(1.0, 2.0, 3.0));
        CHECK(manifold::isfinite(affine), "isfinite(mat3x4): 仿射矩阵有限");
    }

    /// <summary>
    /// 校验 sind/cosd 与 std 三角函数一致,且 90 度整数倍精确。
    /// </summary>
    void TestSinCosDegrees()
    {
        const double angles[] = {-270.0, -180.0, -90.0, -45.0, -30.0, 0.0, 17.5, 30.0, 45.0,
                                 60.0,   90.0,   120.0, 135.0, 180.0, 270.0, 360.0, 450.0};
        for (const double deg : angles)
        {
            CHECK_NEAR(manifold::sind(deg), std::sin(manifold::radians(deg)), 1e-14,
                       "sind 与 std::sin 一致");
            CHECK_NEAR(manifold::cosd(deg), std::cos(manifold::radians(deg)), 1e-14,
                       "cosd 与 std::cos 一致");
        }

        CHECK(manifold::sind(0.0) == 0.0, "sind(0) 精确为 0");
        CHECK(manifold::sind(90.0) == 1.0, "sind(90) 精确为 1");
        CHECK(manifold::sind(180.0) == 0.0, "sind(180) 精确为 0");
        CHECK(manifold::sind(270.0) == -1.0, "sind(270) 精确为 -1");
        CHECK(manifold::sind(360.0) == 0.0, "sind(360) 精确为 0");
        CHECK(manifold::sind(450.0) == 1.0, "sind(450) 精确为 1");
        CHECK(manifold::sind(-90.0) == -1.0, "sind(-90) 精确为 -1");
        CHECK(manifold::sind(-180.0) == 0.0, "sind(-180) 精确为 0");

        CHECK(manifold::cosd(0.0) == 1.0, "cosd(0) 精确为 1");
        CHECK(manifold::cosd(90.0) == 0.0, "cosd(90) 精确为 0");
        CHECK(manifold::cosd(180.0) == -1.0, "cosd(180) 精确为 -1");
        CHECK(manifold::cosd(270.0) == 0.0, "cosd(270) 精确为 0");
        CHECK(manifold::cosd(360.0) == 1.0, "cosd(360) 精确为 1");
        CHECK(manifold::cosd(-90.0) == 0.0, "cosd(-90) 精确为 0");

        CHECK_NEAR(manifold::sind(45.0), std::sqrt(0.5), 1e-15, "sind(45) = sqrt(0.5)");
        CHECK_NEAR(manifold::cosd(60.0), 0.5, 1e-15, "cosd(60) = 0.5");
    }

    /// <summary>
    /// 校验 smoothstep 的边界、中点与钳制行为。
    /// </summary>
    void TestSmoothstep()
    {
        CHECK(manifold::smoothstep(0.0, 1.0, 0.0) == 0.0, "smoothstep 下边界为 0");
        CHECK(manifold::smoothstep(0.0, 1.0, 1.0) == 1.0, "smoothstep 上边界为 1");
        CHECK_NEAR(manifold::smoothstep(0.0, 1.0, 0.5), 0.5, 1e-15, "smoothstep 中点为 0.5");
        CHECK(manifold::smoothstep(0.0, 1.0, -0.25) == 0.0, "smoothstep 低于下边界钳制为 0");
        CHECK(manifold::smoothstep(0.0, 1.0, 1.25) == 1.0, "smoothstep 高于上边界钳制为 1");
        CHECK_NEAR(manifold::smoothstep(2.0, 4.0, 3.0), 0.5, 1e-15, "smoothstep 区间平移后中点");
        CHECK_NEAR(manifold::smoothstep(1.0, -1.0, 0.0), 0.5, 1e-15, "smoothstep 反向区间中点");
    }

    /// <summary>
    /// 校验弧度/角度互转与基本常量精度。
    /// </summary>
    void TestAnglesAndConstants()
    {
        CHECK_NEAR(manifold::radians(180.0), manifold::kPi, 1e-15, "radians(180) = kPi");
        CHECK_NEAR(manifold::radians(90.0), manifold::kHalfPi, 1e-15, "radians(90) = kHalfPi");
        CHECK_NEAR(manifold::radians(360.0), manifold::kTwoPi, 1e-15, "radians(360) = kTwoPi");

        const double samples[] = {-720.0, -180.0, -1.0, 0.0, 0.5, 45.0, 90.0, 270.0, 1234.5};
        for (const double deg : samples)
            CHECK_NEAR(manifold::degrees(manifold::radians(deg)), deg, 1e-14,
                       "degrees/radians 互逆");

        CHECK_NEAR(manifold::kPi, std::acos(-1.0), 1e-15, "kPi 与 acos(-1) 一致");
        CHECK(manifold::kTwoPi == 2.0 * manifold::kPi, "kTwoPi = 2*kPi");
        CHECK(manifold::kHalfPi == 0.5 * manifold::kPi, "kHalfPi = kPi/2");
        CHECK_NEAR(manifold::kPi, 3.14159265358979323846, 1e-16, "kPi 字面值精度");
    }

    /// <summary>
    /// 校验 next3/prev3 的循环置换关系。
    /// </summary>
    void TestNextPrev3()
    {
        CHECK(manifold::next3(0) == 1 && manifold::next3(1) == 2 && manifold::next3(2) == 0,
              "next3 循环置换");
        CHECK(manifold::prev3(0) == 2 && manifold::prev3(1) == 0 && manifold::prev3(2) == 1,
              "prev3 循环置换");
        for (int i = 0; i < 3; ++i)
        {
            CHECK(manifold::next3(manifold::prev3(i)) == i, "next3(prev3(i)) = i");
            CHECK(manifold::prev3(manifold::next3(i)) == i, "prev3(next3(i)) = i");
        }
    }

    /// <summary>
    /// 校验 operator""_uz 的取值与类型。
    /// </summary>
    void TestSizeLiteral()
    {
        using manifold::operator""_uz;
        static_assert(std::is_same<std::size_t, decltype(5_uz)>::value, "operator\"\"_uz 应返回 size_t");

        CHECK(0_uz == std::size_t(0), "0_uz 为 0");
        CHECK(5_uz == std::size_t(5), "5_uz 为 5");
        CHECK(1000_uz + 1_uz == std::size_t(1001), "operator\"\"_uz 支持算术");
    }

    /// <summary>
    /// 校验 glm 别名的尺寸与分量类型。
    /// </summary>
    void TestAliasLayout()
    {
        static_assert(sizeof(manifold::vec2) == 2 * sizeof(double), "vec2 尺寸");
        static_assert(sizeof(manifold::vec3) == 3 * sizeof(double), "vec3 尺寸");
        static_assert(sizeof(manifold::vec4) == 4 * sizeof(double), "vec4 尺寸");
        static_assert(sizeof(manifold::mat2) == 4 * sizeof(double), "mat2 尺寸");
        static_assert(sizeof(manifold::mat3) == 9 * sizeof(double), "mat3 尺寸");
        static_assert(sizeof(manifold::mat4) == 16 * sizeof(double), "mat4 尺寸");
        static_assert(sizeof(manifold::mat3x4) == 12 * sizeof(double), "mat3x4 尺寸");
        static_assert(sizeof(manifold::mat2x3) == 6 * sizeof(double), "mat2x3 尺寸");
        static_assert(sizeof(manifold::ivec2) == 2 * sizeof(int), "ivec2 尺寸");
        static_assert(sizeof(manifold::ivec3) == 3 * sizeof(int), "ivec3 尺寸");
        static_assert(sizeof(manifold::ivec4) == 4 * sizeof(int), "ivec4 尺寸");

        static_assert(std::is_same<manifold::vec3::value_type, double>::value, "vec3 分量为 double");
        static_assert(std::is_same<manifold::mat4::value_type, double>::value, "mat4 分量为 double");
        static_assert(std::is_same<manifold::ivec3::value_type, int>::value, "ivec3 分量为 int");

        CHECK(true, "glm 别名的 sizeof 与分量类型");
    }

    /// <summary>
    /// 校验 common.h 的 "行 x 列" 别名语义与 glm "列 x 行" 类型的对应关系。
    /// </summary>
    void TestMatrixAliasSemantics()
    {
        static_assert(std::is_same<manifold::mat3x4, glm::dmat4x3>::value, "manifold::mat3x4 应为 glm::dmat4x3");
        static_assert(std::is_same<glm::dmat4x3::col_type, glm::dvec3>::value, "dmat4x3 每列 3 分量");
        static_assert(std::is_same<glm::dmat4x3::row_type, glm::dvec4>::value, "dmat4x3 每行 4 分量");
        static_assert(std::is_same<manifold::mat4x3, glm::dmat3x4>::value, "manifold::mat4x3 应为 glm::dmat3x4");
        static_assert(std::is_same<glm::dmat3x4::col_type, glm::dvec4>::value, "dmat3x4 每列 4 分量");
        static_assert(std::is_same<manifold::mat2x3, glm::dmat3x2>::value, "manifold::mat2x3 应为 glm::dmat3x2");
        static_assert(std::is_same<glm::dmat3x2::col_type, glm::dvec2>::value, "dmat3x2 每列 2 分量");
        static_assert(std::is_same<manifold::mat2, glm::dmat2>::value, "mat2 别名");
        static_assert(std::is_same<manifold::mat3, glm::dmat3>::value, "mat3 别名");
        static_assert(std::is_same<manifold::mat4, glm::dmat4>::value, "mat4 别名");

        CHECK(glm::dmat4x3::length() == 4, "mat3x4 对应 glm 的 4 列(行x列命名)");
        CHECK(glm::dmat3x4::length() == 3, "mat4x3 对应 glm 的 3 列(行x列命名)");
        CHECK(glm::dmat3x2::length() == 3, "mat2x3 对应 glm 的 3 列(行x列命名)");

        // glm 官方构造函数按列传入;manifold 的 mat3x4 第 4 列即平移分量。
        const glm::dmat4x3 glmAffine(glm::dvec3(1.0, 0.0, 0.0), glm::dvec3(0.0, 1.0, 0.0),
                                     glm::dvec3(0.0, 0.0, 1.0), glm::dvec3(5.0, 6.0, 7.0));
        const manifold::mat3x4 affine = glmAffine;
        CHECK(affine[0][0] == 1.0 && affine[1][1] == 1.0 && affine[2][2] == 1.0,
              "mat3x4: 列主序线性部分位置正确");
        CHECK(affine[0][2] == 0.0 && affine[2][0] == 0.0, "mat3x4: 非对角分量位置正确");
        CHECK(affine[3][0] == 5.0 && affine[3][1] == 6.0 && affine[3][2] == 7.0,
              "mat3x4: 第四列平移分量位置正确");

        const glm::dvec3 translated = affine * glm::dvec4(1.0, 2.0, 3.0, 1.0);
        CHECK(translated.x == 6.0 && translated.y == 8.0 && translated.z == 10.0,
              "mat3x4: 仿射变换等价于点加平移");

        const glm::dmat3x2 glmRect(glm::dvec2(1.0, 2.0), glm::dvec2(3.0, 4.0), glm::dvec2(5.0, 6.0));
        const manifold::mat2x3  rect = glmRect;
        CHECK(rect[0][0] == 1.0 && rect[0][1] == 2.0, "mat2x3: 第一列分量正确");
        CHECK(rect[1][0] == 3.0 && rect[1][1] == 4.0, "mat2x3: 第二列分量正确");
        CHECK(rect[2][0] == 5.0 && rect[2][1] == 6.0, "mat2x3: 第三列分量正确");

        const glm::dvec2 projected = rect * glm::dvec3(1.0, 0.0, 0.0);
        CHECK(projected.x == 1.0 && projected.y == 2.0, "mat2x3: 矩阵乘向量取列组合");

        const manifold::mat3 identity3(1.0);
        CHECK(identity3[0][0] == 1.0 && identity3[1][1] == 1.0 && identity3[2][2] == 1.0 &&
                  identity3[0][1] == 0.0,
              "mat3 单位阵构造");

        const manifold::mat4 identity4(1.0);
        const glm::dvec4 p4 = identity4 * glm::dvec4(1.0, 2.0, 3.0, 1.0);
        CHECK(p4.x == 1.0 && p4.y == 2.0 && p4.z == 3.0 && p4.w == 1.0, "mat4 单位阵不改变向量");
    }

#ifdef UNIT_HAS_LINALG_REF
    /// <summary>
    /// 基准 la(linalg)与 glm 的 A/B 数值比较,容差 1e-12。
    /// </summary>
    void TestLinalgReferenceComparison()
    {
        using LVec3 = linalg::vec<double, 3>;
        using LMat3 = linalg::mat<double, 3, 3>;

        const LVec3 laA(1.0, -2.0, 3.0);
        const LVec3 laB(4.0, 5.0, -6.0);
        const glm::dvec3 glA(1.0, -2.0, 3.0);
        const glm::dvec3 glB(4.0, 5.0, -6.0);

        CHECK_NEAR(linalg::dot(laA, laB), glm::dot(glA, glB), 1e-12, "A/B: dot");
        CHECK_NEAR(linalg::length(laA), glm::length(glA), 1e-12, "A/B: length");
        CHECK_NEAR(linalg::length2(laA), glm::dot(glA, glA), 1e-12, "A/B: length2");

        const LVec3 laN = linalg::normalize(laA);
        const glm::dvec3 glN = glm::normalize(glA);
        CHECK_NEAR(laN.x, glN.x, 1e-12, "A/B: normalize.x");
        CHECK_NEAR(laN.y, glN.y, 1e-12, "A/B: normalize.y");
        CHECK_NEAR(laN.z, glN.z, 1e-12, "A/B: normalize.z");

        const LVec3 laC = linalg::cross(laA, laB);
        const glm::dvec3 glC = glm::cross(glA, glB);
        CHECK_NEAR(laC.x, glC.x, 1e-12, "A/B: cross.x");
        CHECK_NEAR(laC.y, glC.y, 1e-12, "A/B: cross.y");
        CHECK_NEAR(laC.z, glC.z, 1e-12, "A/B: cross.z");

        const LMat3 laM(LVec3(1.0, 2.0, 3.0), LVec3(4.0, 5.0, 6.0), LVec3(7.0, 8.0, 10.0));
        const LMat3 laK(LVec3(2.0, 0.0, 1.0), LVec3(1.0, 3.0, 0.0), LVec3(0.0, 1.0, 4.0));
        const glm::dmat3 glM(glm::dvec3(1.0, 2.0, 3.0), glm::dvec3(4.0, 5.0, 6.0),
                             glm::dvec3(7.0, 8.0, 10.0));
        const glm::dmat3 glK(glm::dvec3(2.0, 0.0, 1.0), glm::dvec3(1.0, 3.0, 0.0),
                             glm::dvec3(0.0, 1.0, 4.0));

        const LMat3 laMK = laM * laK;
        const glm::dmat3 glMK = glM * glK;
        for (int c = 0; c < 3; ++c)
        {
            for (int r = 0; r < 3; ++r)
                CHECK_NEAR(laMK[c][r], glMK[c][r], 1e-12, "A/B: matrix multiply");
        }

        const LMat3 laT = linalg::transpose(laM);
        const glm::dmat3 glT = glm::transpose(glM);
        for (int c = 0; c < 3; ++c)
        {
            for (int r = 0; r < 3; ++r)
                CHECK_NEAR(laT[c][r], glT[c][r], 1e-12, "A/B: transpose");
        }

        CHECK_NEAR(linalg::determinant(laM), glm::determinant(glM), 1e-12, "A/B: determinant");

        const linalg::mat<double, 3, 4> laAffine(LVec3(1.0, 0.0, 0.0), LVec3(0.0, 1.0, 0.0),
                                                 LVec3(0.0, 0.0, 1.0), LVec3(5.0, -2.0, 3.0));
        const glm::dmat4x3 glAffine(glm::dvec3(1.0, 0.0, 0.0), glm::dvec3(0.0, 1.0, 0.0),
                                    glm::dvec3(0.0, 0.0, 1.0), glm::dvec3(5.0, -2.0, 3.0));
        const LVec3 laP = laAffine * linalg::vec<double, 4>(1.0, 2.0, 3.0, 1.0);
        const glm::dvec3 glP = glAffine * glm::dvec4(1.0, 2.0, 3.0, 1.0);
        CHECK_NEAR(laP.x, glP.x, 1e-12, "A/B: affine transform.x");
        CHECK_NEAR(laP.y, glP.y, 1e-12, "A/B: affine transform.y");
        CHECK_NEAR(laP.z, glP.z, 1e-12, "A/B: affine transform.z");
    }
#endif
} // namespace

/// <summary>
/// 执行数学胶水层全部单元测试。
/// </summary>
void run_math_tests()
{
    TestIsFiniteScalar();
    TestIsFiniteVector();
    TestIsFiniteMatrix();
    TestSinCosDegrees();
    TestSmoothstep();
    TestAnglesAndConstants();
    TestNextPrev3();
    TestSizeLiteral();
    TestAliasLayout();
    TestMatrixAliasSemantics();

#ifdef UNIT_HAS_LINALG_REF
    TestLinalgReferenceComparison();
#else
    unit::Skip("A/B: la(linalg) vs glm", "基准头 linalg.h 不可用");
#endif
}
