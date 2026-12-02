// Copyright 2023 The Manifold Authors.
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

#include <functional>
#include <memory>
#include <vector>

#include "manifold/common.h"
#include "manifold/vec_view.h"

namespace manifold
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
    class CrossSection
    {
    public:
        // ===== 基础操作 =====
        // 复制 / 移动 / 赋值
        CrossSection();
        ~CrossSection();

        CrossSection(const CrossSection& other);
        CrossSection& operator=(const CrossSection& other);
        CrossSection(CrossSection&&) noexcept;
        CrossSection& operator=(CrossSection&&) noexcept;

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
        /// 指定对 CrossSection 进行偏移时路径/轮廓接缝（拐角）的处理方式。图示参见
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
        CrossSection(const SimplePolygon& contour,
                     FillRule             fillrule = FillRule::Positive);
        CrossSection(const Polygons& contours,
                     FillRule        fillrule = FillRule::Positive);
        CrossSection(const Rect& rect);
        Polygons ToPolygons() const;

        // ===== 构造函数 =====
        // 拓扑操作与基本图元
        std::vector<CrossSection> Decompose() const;
        static CrossSection       Compose(const std::vector<CrossSection>&);
        static CrossSection       Square(const vec2 dims, bool center = false);
        static CrossSection       Circle(double radius, int circularSegments = 0);

        // ===== 信息查询 =====
        // 截面的详细信息
        bool   IsEmpty() const;
        size_t NumVert() const;
        size_t NumContour() const;
        Rect   Bounds() const;
        double Area() const;

        // ===== 变换 =====
        CrossSection Translate(const vec2 v) const;
        CrossSection Rotate(double degrees) const;
        CrossSection Scale(const vec2 s) const;
        CrossSection Mirror(const vec2 ax) const;
        CrossSection Transform(const mat2x3& m) const;
        CrossSection Warp(std::function<void(vec2&)> warpFunc) const;
        CrossSection WarpBatch(std::function<void(TArrayView<vec2>)> warpFunc) const;
        CrossSection Simplify(double epsilon = 1e-6) const;
        CrossSection Offset(double delta, JoinType jt, double miter_limit = 2.0,
                            int circularSegments = 0) const;

        // ===== 布尔运算 =====
        // 合并两个流形
        CrossSection        Boolean(const CrossSection& second, OpType op) const;
        static CrossSection BatchBoolean(
            const std::vector<CrossSection>& crossSections, OpType op);
        CrossSection  operator+(const CrossSection&) const;
        CrossSection& operator+=(const CrossSection&);
        CrossSection  operator-(const CrossSection&) const;
        CrossSection& operator-=(const CrossSection&);
        CrossSection  operator^(const CrossSection&) const;
        CrossSection& operator^=(const CrossSection&);

        // ===== 凸包 =====
        CrossSection        Hull() const;
        static CrossSection Hull(const std::vector<CrossSection>& crossSections);
        static CrossSection Hull(const SimplePolygon pts);
        static CrossSection Hull(const Polygons polys);

    private:
        mutable std::shared_ptr<const PathImpl> paths_;
        mutable mat2x3                          transform_ = mat2x3(1.0);
        CrossSection(std::shared_ptr<const PathImpl> paths);
        std::shared_ptr<const PathImpl> GetPaths() const;
    };
} // namespace manifold
