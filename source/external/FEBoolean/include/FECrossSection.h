// Copyright 2023 The FEManifold Authors.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//      http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#pragma once

#include    <functional>
#include    <memory>
#include    <vector>

#include    "FECommon.h"
#include    "FETArrayView.h"

namespace   FE
{

    // ===== 可选功能 =====
    // 可通过构建标志启用、且可能需要额外依赖的可选功能。

    struct PathImpl;

    /// <summary>
    /// 保证没有自相交、也没有多边形之间重叠（自构造起即如此）的二维截面。
    /// 此类使用
    /// [Clipper2](http://www.angusj.com/clipper2/Docs/Overview.htm) 库进行
    /// 多边形裁剪（布尔运算）和偏移运算。
    /// </summary>
    class FECrossSection
    {
    public:
        // ===== 基础操作 =====
        // 复制 / 移动 / 赋值
        FECrossSection();
        ~FECrossSection();

        FECrossSection(const FECrossSection& other);
        FECrossSection& operator=(const FECrossSection& other);
        FECrossSection(FECrossSection&&) noexcept;
        FECrossSection& operator=(FECrossSection&&) noexcept;

        // 改编自 Clipper2 文档：
        // http://www.angusj.com/clipper2/Docs/Units/Clipper/Types/FillRule.htm
        // (Copyright © 2010-2023 Angus Johnson)
        /// <summary>
        /// 填充规则，用于确定哪些多边形子区域被视为位于给定多边形内部，哪些
        /// 不被视为内部（基于绕数）。详细说明与图示参见
        /// [Clipper2 docs](http://www.angusj.com/clipper2/Docs/Units/Clipper/Types/FillRule.htm)。
        /// </summary>
        enum class FillRule
        {
            /// <summary>
            /// 仅填充编号为奇数的子区域。
            /// </summary>
            EvenOdd,
            /// <summary>
            /// 仅填充非零的子区域。
            /// </summary>
            NonZero,
            /// <summary>
            /// 仅填充绕数 > 0 的子区域。
            /// </summary>
            Positive,
            /// <summary>
            /// 仅填充绕数 &lt; 0 的子区域。
            /// </summary>
            Negative
        };

        // 改编自 Clipper2 文档：
        // http://www.angusj.com/clipper2/Docs/Units/Clipper/Types/JoinType.htm
        // (Copyright © 2010-2023 Angus Johnson)
        /// <summary>
        /// 指定对 FECrossSection 进行偏移时路径/轮廓接缝（拐角）的处理方式。图示参见
        /// [Clipper2 doc](http://www.angusj.com/clipper2/Docs/Units/Clipper/Types/JoinType.htm)。
        /// </summary>
        enum class JoinType
        {
            /// <summary>
            /// 对所有内侧接缝角度小于 90 度的接缝统一采用方接。方接后的边
            /// 与接缝顶点恰好相距一个偏移距离。
            /// </summary>
            Square,
            /// <summary>
            /// 对所有外凸角的接缝采用圆接，并保持与接缝顶点
            /// 精确的偏移距离。
            /// </summary>
            Round,
            /// <summary>
            /// 斜接接缝有必要设置上限（以避免窄角接缝产生过长过窄的
            /// [spikes](http://www.angusj.com/clipper2/Docs/Units/Clipper.Offset/Classes/ClipperOffset/Properties/MiterLimit.htm)）。
            /// 因此当斜接接缝超过给定的最大斜接距离（相对于偏移距离）时，
            /// 这些接缝将改为“方接”。
            /// </summary>
            Miter
        };

        // ===== 输入与输出 =====
        FECrossSection(const SimplePolygon& contour,
                     FillRule             fillrule = FillRule::Positive);
        FECrossSection(const Polygons& contours,
                     FillRule        fillrule = FillRule::Positive);
        FECrossSection(const Rect& rect);
        Polygons ToPolygons() const;

        // ===== 构造函数 =====
        // 拓扑操作与基本图元
        std::vector<FECrossSection> Decompose() const;
        static FECrossSection       Compose(const std::vector<FECrossSection>&);
        static FECrossSection       Square(const vec2 dims, bool center = false);
        static FECrossSection       Circle(double radius, int circularSegments = 0);

        // ===== 信息查询 =====
        // 截面的详细信息
        bool   IsEmpty() const;
        size_t NumVert() const;
        size_t NumContour() const;
        Rect   Bounds() const;
        double Area() const;

        // ===== 变换 =====
        FECrossSection Translate(const vec2 v) const;
        FECrossSection Rotate(double degrees) const;
        FECrossSection Scale(const vec2 s) const;
        FECrossSection Mirror(const vec2 ax) const;
        FECrossSection Transform(const mat2x3& m) const;
        FECrossSection Warp(std::function<void(vec2&)> warpFunc) const;
        FECrossSection WarpBatch(std::function<void(FETArrayView<vec2>)> warpFunc) const;
        FECrossSection Simplify(double epsilon = 1e-6) const;
        FECrossSection Offset(double delta, JoinType jt, double miter_limit = 2.0,
                            int circularSegments = 0) const;

        // ===== 布尔运算 =====
        // 合并两个流形
        FECrossSection        Boolean(const FECrossSection& second, OpType op) const;
        static FECrossSection BatchBoolean(
            const std::vector<FECrossSection>& crossSections, OpType op);
        FECrossSection  operator+(const FECrossSection&) const;
        FECrossSection& operator+=(const FECrossSection&);
        FECrossSection  operator-(const FECrossSection&) const;
        FECrossSection& operator-=(const FECrossSection&);
        FECrossSection  operator^(const FECrossSection&) const;
        FECrossSection& operator^=(const FECrossSection&);

        // ===== 凸包 =====
        FECrossSection        Hull() const;
        static FECrossSection Hull(const std::vector<FECrossSection>& crossSections);
        static FECrossSection Hull(const SimplePolygon pts);
        static FECrossSection Hull(const Polygons polys);

    private:
        mutable std::shared_ptr<const PathImpl> paths_;
        mutable mat2x3                          transform_ = mat2x3(1.0);
        FECrossSection(std::shared_ptr<const PathImpl> paths);
        std::shared_ptr<const PathImpl> GetPaths() const;
    };
} // namespace FE
