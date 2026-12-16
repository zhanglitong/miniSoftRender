#include    "./FEImpl.h"
#include    "./FEParallel.h"

namespace   FE
{
    /// <summary>
    /// 返回与参考向量垂直的归一化向量,优先落在输入向量与参考向量所在的平面内
    /// </summary>
    /// <param name="in">首选方向向量</param>
    /// <param name="altIn">与参考向量共线时改用的备选方向向量</param>
    /// <param name="_ref">参考向量(应为单位向量)</param>
    /// <returns>与参考向量垂直的单位向量</returns>
    /// <remarks>当 in 与 _ref 共线时,退回到使用 altIn 与 _ref 所在的平面。</remarks>
    vec3 OrthogonalTo(vec3 in, vec3 altIn, vec3 _ref)
    {
        vec3 out = in - glm::dot(in, _ref) * _ref;
        if (glm::dot(out, out) < kPrecision * glm::dot(in, in))
        {
            out = altIn - glm::dot(altIn, _ref) * _ref;
        }
        return SafeNormalize(out);
    }

    /// <summary>
    /// 把弧度值折返到 -π 到 π 的区间
    /// </summary>
    /// <param name="radians">输入的弧度值</param>
    /// <returns>折返后的弧度值</returns>
    double Wrap(double radians)
    {
        return radians < -kPi  ? radians + kTwoPi
               : radians > kPi ? radians - kTwoPi
                               : radians;
    }

    /// <summary>
    /// 计算两个单位向量之间的夹角
    /// </summary>
    /// <param name="a">第一个单位向量</param>
    /// <param name="b">第二个单位向量</param>
    /// <returns>两向量的夹角(弧度),并对超出范围的点积做了钳制</returns>
    double AngleBetween(vec3 a, vec3 b)
    {
        const double dot = glm::dot(a, b);
        return dot >= 1 ? 0 : (dot <= -1 ? kPi : glm::acos(dot));
    }

    /// <summary>
    /// 以加权三次 Bezier 的形式计算切线向量
    /// </summary>
    /// <param name="tangent">期望的切线方向(长度无关)</param>
    /// <param name="edgeVec">指向相邻顶点的边向量</param>
    /// <returns>齐次形式的加权三次 Bezier 切线向量</returns>
    /// <remarks>当两端切线互为镜像的对称情形下,结果对应一段圆弧。</remarks>
    vec4 CircularTangent(const vec3& tangent, const vec3& edgeVec)
    {
        const vec3 dir = SafeNormalize(tangent);

        double weight = std::max(0.5, glm::dot(dir, SafeNormalize(edgeVec)));
        // 用于圆弧插值的二次加权 bezier
        const vec4 bz2 = vec4(dir * 0.5 * glm::length(edgeVec), weight);
        // 等价的三次加权 bezier
        const vec4 bz3 = glm::mix(vec4(0, 0, 0, 1), bz2, 2 / 3.0);
        // 从齐次形式转换为几何形式
        return vec4(vec3(bz3) / bz3.w, bz3.w);
    }

    /// <summary>
    /// 细化时的顶点插值器:依据半边切线构成的三次 Bezier 曲面计算新顶点位置
    /// </summary>
    struct InterpTri
    {
        FETArrayView<vec3>              vertPos;
        FETArrayView<const Barycentric> vertBary;
        const FEManifold::Impl*         _impl;

        /// <summary>
        /// 把齐次向量转换为几何坐标形式(前三个分量乘以权重 w)
        /// </summary>
        /// <param name="v">齐次向量</param>
        /// <returns>几何坐标形式的向量</returns>
        static vec4 Homogeneous(vec4 v)
        {
            v.x *= v.w;
            v.y *= v.w;
            v.z *= v.w;
            return v;
        }

        /// <summary>
        /// 由三维点构造权重为 1 的齐次向量
        /// </summary>
        /// <param name="v">三维点</param>
        /// <returns>齐次向量</returns>
        static vec4 Homogeneous(vec3 v)
        {
            return vec4(v, 1.0);
        }

        /// <summary>
        /// 把齐次向量归一化为几何坐标,权重为 0 时直接丢弃权重
        /// </summary>
        /// <param name="v">齐次向量</param>
        /// <returns>几何坐标向量</returns>
        static vec3 HNormalize(vec4 v)
        {
            return v.w == 0 ? vec3(v) : (vec3(v) / v.w);
        }

        /// <summary>
        /// 缩放切向量,保持齐次权重不变
        /// </summary>
        /// <param name="v">齐次切向量</param>
        /// <param name="scale">缩放系数</param>
        /// <returns>缩放后的齐次切向量</returns>
        static vec4 Scale(vec4 v, double scale)
        {
            return vec4(scale * vec3(v), v.w);
        }

        /// <summary>
        /// 由位置与切线构造齐次形式的 Bezier 控制点
        /// </summary>
        /// <param name="point">控制点位置</param>
        /// <param name="tangent">齐次切线向量</param>
        /// <returns>齐次控制点</returns>
        static vec4 Bezier(vec3 point, vec4 tangent)
        {
            return Homogeneous(vec4(point, 0) + tangent);
        }

        /// <summary>
        /// 把三次 Bezier 拆成两段线性 Bezier,并计算参数 x 处的两个控制点
        /// </summary>
        /// <param name="p0">起始控制点</param>
        /// <param name="p1">第二个控制点</param>
        /// <param name="p2">第三个控制点</param>
        /// <param name="p3">终止控制点</param>
        /// <param name="x">插值参数</param>
        /// <returns>两段线性 Bezier 的控制点矩阵</returns>
        static mat4x2 CubicBezier2Linear(vec4 p0, vec4 p1, vec4 p2, vec4 p3, double x)
        {
            mat4x2 out;
            vec4   p12 = glm::mix(p1, p2, x);
            out[0]     = glm::mix(glm::mix(p0, p1, x), p12, x);
            out[1]     = glm::mix(p12, glm::mix(p2, p3, x), x);
            return out;
        }

        /// <summary>
        /// 计算两段 Bezier 混合后在参数 x 处的点
        /// </summary>
        /// <param name="points">两段线性 Bezier 的控制点</param>
        /// <param name="x">插值参数</param>
        /// <returns>参数 x 处的几何坐标点</returns>
        static vec3 BezierPoint(mat4x2 points, double x)
        {
            return HNormalize(glm::mix(points[0], points[1], x));
        }

        /// <summary>
        /// 由两段 Bezier 的控制点计算切线方向
        /// </summary>
        /// <param name="points">两段线性 Bezier 的控制点</param>
        /// <returns>归一化的切线方向</returns>
        static vec3 BezierTangent(mat4x2 points)
        {
            return SafeNormalize(HNormalize(points[1]) - HNormalize(points[0]));
        }

        /// <summary>
        /// 用两个四元数之间的旋转把一个向量从起始姿态变换到终止姿态
        /// </summary>
        /// <param name="v">待旋转的向量</param>
        /// <param name="start">起始旋转</param>
        /// <param name="end">终止旋转</param>
        /// <returns>旋转后的向量</returns>
        static vec3 RotateFromTo(vec3 v, quat start, quat end)
        {
            return glm::rotate(end, glm::rotate(glm::conjugate(start), v));
        }

        /// <summary>
        /// 四元数球面线性插值,可选择绕球面长路径插值
        /// </summary>
        /// <param name="x">起始四元数</param>
        /// <param name="y">终止四元数</param>
        /// <param name="a">插值参数</param>
        /// <param name="longWay">是否强制走球面长路径</param>
        /// <returns>插值得到的四元数</returns>
        static quat Slerp(const quat& x, const quat& y, double a, bool longWay)
        {
            quat   z        = y;
            double cosTheta = glm::dot(x, y);

            // 仅在需要时沿球面长路径插值
            if ((cosTheta < 0) != longWay)
            {
                z        = -y;
                cosTheta = -cosTheta;
            }

            if (cosTheta > 1.0 - std::numeric_limits<double>::epsilon())
            {
                return glm::mix(x, z, a); // 为保证数值稳定性
            }
            else
            {
                double angle = std::acos(cosTheta);
                return (std::sin((1.0 - a) * angle) * x + std::sin(a * angle) * z) /
                       std::sin(angle);
            }
        }

        /// <summary>
        /// 在两个角点之间生成插值曲线,并按锚点校正副切线方向
        /// </summary>
        /// <param name="corners">两个相邻角点</param>
        /// <param name="tangentsX">x 方向的两个切向量</param>
        /// <param name="tangentsY">y 方向的两个切向量</param>
        /// <param name="x">插值参数</param>
        /// <param name="anchor">用于确定正交方向的锚点</param>
        /// <returns>两段 Bezier 的控制点</returns>
        static mat4x2 Bezier2Bezier(const mat3x2& corners, const mat4x2& tangentsX,
                                    const mat4x2& tangentsY, double x,
                                    const vec3& anchor)
        {
            const mat4x2 bez = CubicBezier2Linear(
                Homogeneous(corners[0]), Bezier(corners[0], tangentsX[0]),
                Bezier(corners[1], tangentsX[1]), Homogeneous(corners[1]), x);
            const vec3 end     = BezierPoint(bez, x);
            const vec3 tangent = BezierTangent(bez);

            const mat3x2 nTangentsX(SafeNormalize(vec3(tangentsX[0])),
                                    -SafeNormalize(vec3(tangentsX[1])));
            const mat3x2 biTangents = {
                OrthogonalTo(vec3(tangentsY[0]), (anchor - corners[0]), nTangentsX[0]),
                OrthogonalTo(vec3(tangentsY[1]), (anchor - corners[1]), nTangentsX[1])};

            const quat q0   = glm::quat_cast(mat3d(
                nTangentsX[0], biTangents[0], glm::cross(nTangentsX[0], biTangents[0])));
            const quat q1   = glm::quat_cast(mat3d(
                nTangentsX[1], biTangents[1], glm::cross(nTangentsX[1], biTangents[1])));
            const vec3 edge = corners[1] - corners[0];
            const bool longWay =
                glm::dot(nTangentsX[0], edge) + glm::dot(nTangentsX[1], edge) < 0;
            const quat qTmp = Slerp(q0, q1, x, longWay);
            const quat q    = glm::rotation(
                               glm::rotate(qTmp, glm::dvec3(1.0, 0.0, 0.0)), tangent) *
                           qTmp;

            const vec3   delta  = glm::mix(RotateFromTo(vec3(tangentsY[0]), q0, q),
                                           RotateFromTo(vec3(tangentsY[1]), q1, q), x);
            const double deltaW = glm::mix(tangentsY[0].w, tangentsY[1].w, x);

            return {Homogeneous(end), vec4(delta, deltaW)};
        }

        /// <summary>
        /// 由四个角点及各边切线构成的曲面计算参数 (x, y) 处的点
        /// </summary>
        /// <param name="corners">四个角点</param>
        /// <param name="tangentsX">x 方向的四个切向量</param>
        /// <param name="tangentsY">y 方向的四个切向量</param>
        /// <param name="x">x 方向参数</param>
        /// <param name="y">y 方向参数</param>
        /// <param name="centroid">四边形中心,用于确定正交方向</param>
        /// <returns>曲面上的插值点</returns>
        static vec3 Bezier2D(const mat3x4& corners, const mat4d& tangentsX,
                             const mat4d& tangentsY, double x, double y,
                             const vec3& centroid)
        {
            mat4x2 bez0 = Bezier2Bezier({corners[0], corners[1]}, {tangentsX[0], tangentsX[1]}, {tangentsY[0], tangentsY[1]}, x, centroid);
            mat4x2 bez1 = Bezier2Bezier({corners[2], corners[3]}, {tangentsX[2], tangentsX[3]}, {tangentsY[2], tangentsY[3]}, 1 - x, centroid);

            const mat4x2 bez = CubicBezier2Linear(bez0[0], Bezier(vec3(bez0[0]), bez0[1]), Bezier(vec3(bez1[0]), bez1[1]), bez1[0], y);
            return BezierPoint(bez, y);
        }

        /// <summary>
        /// 计算单个顶点的新位置:按三角形或四边形情形分别做 Bezier 曲面插值
        /// </summary>
        /// <param name="vert">待计算的顶点索引</param>
        void operator()(const int vert)
        {
            vec3&      pos  = vertPos[vert];
            const int  tri  = vertBary[vert].tri;
            const vec4 _uvw = vertBary[vert]._uvw;

            const ivec4  _halfedges = _impl->GetHalfedges(tri);
            const mat3x4 corners =
                {
                    _impl->_vertPos[_impl->_halfedge[_halfedges[0]]._startVert],
                    _impl->_vertPos[_impl->_halfedge[_halfedges[1]]._startVert],
                    _impl->_vertPos[_impl->_halfedge[_halfedges[2]]._startVert],
                    _halfedges[3] < 0
                        ? vec3(0.0)
                        : _impl->_vertPos[_impl->_halfedge[_halfedges[3]]._startVert]};

            for (const int i : {0, 1, 2, 3})
            {
                if (_uvw[i] == 1)
                {
                    pos = corners[i];
                    return;
                }
            }

            vec4 posH(0.0);

            if (_halfedges[3] < 0)
            { // 三角形
                const mat4x3 tangentR = {_impl->_halfedgeTangent[_halfedges[0]],
                                         _impl->_halfedgeTangent[_halfedges[1]],
                                         _impl->_halfedgeTangent[_halfedges[2]]};
                const mat4x3 tangentL = {
                    _impl->_halfedgeTangent[_impl->_halfedge[_halfedges[2]]._pairedHalfedge],
                    _impl->_halfedgeTangent[_impl->_halfedge[_halfedges[0]]._pairedHalfedge],
                    _impl->_halfedgeTangent[_impl->_halfedge[_halfedges[1]]._pairedHalfedge]};
                const vec3 centroid = mat3d(corners) * vec3(1.0 / 3);

                for (const int i : {0, 1, 2})
                {
                    const int    j = next3(i);
                    const int    k = prev3(i);
                    const double x = _uvw[k] / (1 - _uvw[i]);

                    const mat4x2 bez =
                        Bezier2Bezier({corners[j], corners[k]}, {tangentR[j], tangentL[k]},
                                      {tangentL[j], tangentR[k]}, x, centroid);

                    const mat4x2 bez1 = CubicBezier2Linear(
                        bez[0], Bezier(vec3(bez[0]), bez[1]),
                        Bezier(corners[i], glm::mix(tangentR[i], tangentL[i], x)),
                        Homogeneous(corners[i]), _uvw[i]);
                    const vec3 p = BezierPoint(bez1, _uvw[i]);
                    posH += Homogeneous(vec4(p, _uvw[j] * _uvw[k]));
                }
            }
            else
            { // 四边形
                const mat4d tangentsX = {
                    _impl->_halfedgeTangent[_halfedges[0]],
                    _impl->_halfedgeTangent[_impl->_halfedge[_halfedges[0]]._pairedHalfedge],
                    _impl->_halfedgeTangent[_halfedges[2]],
                    _impl->_halfedgeTangent[_impl->_halfedge[_halfedges[2]]._pairedHalfedge]};
                const mat4d tangentsY = {
                    _impl->_halfedgeTangent[_impl->_halfedge[_halfedges[3]]._pairedHalfedge],
                    _impl->_halfedgeTangent[_halfedges[1]],
                    _impl->_halfedgeTangent[_impl->_halfedge[_halfedges[1]]._pairedHalfedge],
                    _impl->_halfedgeTangent[_halfedges[3]]};
                const vec3   centroid = corners * vec4(0.25);
                const double x        = _uvw[1] + _uvw[2];
                const double y        = _uvw[2] + _uvw[3];
                const vec3   pX       = Bezier2D(corners, tangentsX, tangentsY, x, y, centroid);
                const vec3   pY =
                    Bezier2D({corners[1], corners[2], corners[3], corners[0]},
                             {tangentsY[1], tangentsY[2], tangentsY[3], tangentsY[0]},
                             {tangentsX[1], tangentsX[2], tangentsX[3], tangentsX[0]}, y,
                             1 - x, centroid);
                posH += Homogeneous(vec4(pX, x * (1 - x)));
                posH += Homogeneous(vec4(pY, y * (1 - y)));
            }
            pos = HNormalize(posH);
        }
    };

    /// <summary>
    /// 获取与这条半边的 _startVert 关联的属性法线,其中
    /// normalIdx 表示法线存放在属性中的起始位置。
    /// </summary>
    vec3 FEManifold::Impl::GetNormal(int halfedge, int normalIdx) const
    {
        const int tri  = halfedge / 3;
        const int j    = halfedge % 3;
        const int prop = _meshRelation.triProperties[tri][j];
        vec3      normal;
        for (const int i : {0, 1, 2})
        {
            normal[i] =
                _meshRelation.properties[prop * _meshRelation.numProp + normalIdx + i];
        }
        return normal;
    }

    /// <summary>
    /// 为指定的半边返回圆形切线,该切线与给定法线向量正交,
    /// 并避免产生折叠。
    /// </summary>
    vec4 FEManifold::Impl::TangentFromNormal(const vec3& normal, int halfedge) const
    {
        const Halfedge edge    = _halfedge[halfedge];
        const vec3     edgeVec = _vertPos[edge._endVert] - _vertPos[edge._startVert];
        const vec3     edgeNormal =
            _faceNormal[halfedge / 3] + _faceNormal[edge._pairedHalfedge / 3];
        vec3 dir = glm::cross(glm::cross(edgeNormal, edgeVec), normal);
        return CircularTangent(dir, edgeVec);
    }

    /// <summary>
    /// 若这条半边应被标记为四边形的内部,则返回 true,其判定依据是:
    /// 组成它的两个三角形引用同一个面,并且这两个三角形之外
    /// 不再有其他相邻面。
    /// </summary>
    bool FEManifold::Impl::IsInsideQuad(int halfedge) const
    {
        if (_halfedgeTangent.size() > 0)
        {
            return _halfedgeTangent[halfedge].w < 0;
        }
        const int    tri     = halfedge / 3;
        const TriRef _ref    = _meshRelation.triRef[tri];
        const int    pair    = _halfedge[halfedge]._pairedHalfedge;
        const int    pairTri = pair / 3;
        const TriRef pairRef = _meshRelation.triRef[pairTri];
        if (!_ref.SameFace(pairRef))
            return false;

        auto SameFace = [this](int halfedge, const TriRef& _ref)
        {
            return _ref.SameFace(
                _meshRelation.triRef[_halfedge[halfedge]._pairedHalfedge / 3]);
        };

        int neighbor = NextHalfedge(halfedge);
        if (SameFace(neighbor, _ref))
            return false;
        neighbor = NextHalfedge(neighbor);
        if (SameFace(neighbor, _ref))
            return false;
        neighbor = NextHalfedge(pair);
        if (SameFace(neighbor, pairRef))
            return false;
        neighbor = NextHalfedge(neighbor);
        if (SameFace(neighbor, pairRef))
            return false;
        return true;
    }

    /// <summary>
    /// 若这条半边是四边形的内部则返回 true,其判定依据是
    /// 该半边的切线权重为负。
    /// </summary>
    bool FEManifold::Impl::IsMarkedInsideQuad(int halfedge) const
    {
        return _halfedgeTangent.size() > 0 && _halfedgeTangent[halfedge].w < 0;
    }

    // sharpenedEdges 引用的是输入 Mesh,但在创建 FEManifold 的过程中
    // 三角形已被重新排序,因此这些索引需要通过 _meshRelation
    // 进行转换。
    std::vector<Smoothness> FEManifold::Impl::UpdateSharpenedEdges(
        const std::vector<Smoothness>& sharpenedEdges) const
    {
        std::unordered_map<int, int> oldHalfedge2New;
        for (size_t tri = 0; tri < NumTri(); ++tri)
        {
            int oldTri = _meshRelation.triRef[tri].tri;
            for (int i : {0, 1, 2})
                oldHalfedge2New[3 * oldTri + i] = int(3 * tri + i);
        }
        std::vector<Smoothness> newSharp = sharpenedEdges;
        for (Smoothness& edge : newSharp)
        {
            edge.halfedge = oldHalfedge2New[int(edge.halfedge)];
        }
        return newSharp;
    }

    // 找出包含至少 3 个三角形的 _faces:这些面不会有插值法线,
    // 它们所有顶点的法线都必须与该面的面法线一致。
    Bools FEManifold::Impl::FlatFaces() const
    {
        const int numTri = (int)NumTri();
        Bools     triIsFlatFace(numTri, false);
        for_each_n(autoPolicy(numTri, (size_t)1e5), countAt(0), numTri,
                   [this, &triIsFlatFace](const int tri)
                   {
                       const TriRef& _ref          = _meshRelation.triRef[tri];
                       int           faceNeighbors = 0;
                       ivec3         faceTris      = {-1, -1, -1};
                       for (const int j : {0, 1, 2})
                       {
                           const int     neighborTri = _halfedge[3 * tri + j]._pairedHalfedge / 3;
                           const TriRef& jRef        = _meshRelation.triRef[neighborTri];
                           if (jRef.SameFace(_ref))
                           {
                               ++faceNeighbors;
                               faceTris[j] = neighborTri;
                           }
                       }
                       if (faceNeighbors > 1)
                       {
                           triIsFlatFace[tri] = true;
                           for (const int j : {0, 1, 2})
                           {
                               if (faceTris[j] >= 0)
                               {
                                   triIsFlatFace[faceTris[j]] = true;
                               }
                           }
                       }
                   });
        return triIsFlatFace;
    }

    // 返回一个长度为 numVert 的向量:若某顶点只邻接
    // 一个平坦面,则记录该平坦面中与它相关的一个三角形;
    // 若没有平坦面则记为 -1,若有多个则记为 -2。
    Ints FEManifold::Impl::VertFlatFace(const Bools& flatFaces) const
    {
        Ints    vertFlatFace(NumVert(), -1);
        TriRefs vertRef(NumVert(), {-1, -1, -1});
        for (size_t tri = 0; tri < NumTri(); ++tri)
        {
            if (flatFaces[tri])
            {
                for (const int j : {0, 1, 2})
                {
                    const int vert = _halfedge[3 * tri + j]._startVert;
                    if (vertRef[vert].SameFace(_meshRelation.triRef[tri]))
                        continue;
                    vertRef[vert]      = _meshRelation.triRef[tri];
                    vertFlatFace[vert] = vertFlatFace[vert] == -1 ? int(tri) : -2;
                }
            }
        }
        return vertFlatFace;
    }

    Ints FEManifold::Impl::VertHalfedge() const
    {
        Ints   vertHalfedge(NumVert());
        Uint8s counters(NumVert(), 0);
        for_each_n(autoPolicy(_halfedge.size(), (size_t)1e5), countAt(0), _halfedge.size(),
                   [&vertHalfedge, &counters, this](const int idx)
                   {
                       auto old = std::atomic_exchange(
                           reinterpret_cast<std::atomic<uint8_t>*>(
                               &counters[_halfedge[idx]._startVert]),
                           static_cast<uint8_t>(1));
                       if (old == 1)
                           return;
                       // 任取一个,以最后一个为准。
                       vertHalfedge[_halfedge[idx]._startVert] = idx;
                   });
        return vertHalfedge;
    }

    std::vector<Smoothness> FEManifold::Impl::SharpenEdges(double minSharpAngle, double minSmoothness) const
    {
        std::vector<Smoothness> sharpenedEdges;
        const double            minRadians = radians(minSharpAngle);
        for (size_t e = 0; e < _halfedge.size(); ++e)
        {
            if (!_halfedge[e].isForward())
                continue;
            const size_t pair = _halfedge[e]._pairedHalfedge;
            const double dihedral =
                std::acos(glm::dot(_faceNormal[e / 3], _faceNormal[pair / 3]));
            if (dihedral > minRadians)
            {
                sharpenedEdges.push_back({e, minSmoothness});
                sharpenedEdges.push_back({pair, minSmoothness});
            }
        }
        return sharpenedEdges;
    }

    /// <summary>
    /// 锐化与某条边相交的切线,从而锐化该边。权重保持不变,
    /// 因为权重对曲率半径的影响是平方关系;例外是半径为零的情形,
    /// 此时将权重标记为 0。
    /// </summary>
    void FEManifold::Impl::SharpenTangent(int halfedge, double smoothness)
    {
        _halfedgeTangent[halfedge] =
            vec4(smoothness * vec3(_halfedgeTangent[halfedge]),
                 smoothness == 0 ? 0 : _halfedgeTangent[halfedge].w);
    }

    /// <summary>
    /// 与 CalculateNormals 计算内部共享法线的方式不同,
    /// 本方法填充顶点属性,并让那些弯曲角度超过 minSharpAngle
    /// 的边两侧不再共享这些属性。
    /// </summary>
    void FEManifold::Impl::SetNormals(int normalIdx, double minSharpAngle)
    {
        if (IsEmpty())
            return;
        if (normalIdx < 0)
            return;

        const int oldNumProp = (int)NumProp();
        const int numTri     = (int)NumTri();

        Bools triIsFlatFace = FlatFaces();
        Ints  vertFlatFace  = VertFlatFace(triIsFlatFace);
        Ints  vertNumSharp(NumVert(), 0);
        for (size_t e = 0; e < _halfedge.size(); ++e)
        {
            if (!_halfedge[e].isForward())
                continue;
            const int    pair     = _halfedge[e]._pairedHalfedge;
            const int    tri1     = int(e / 3);
            const int    tri2     = pair / 3;
            const double dihedral = degrees(std::acos(glm::dot(_faceNormal[tri1], _faceNormal[tri2])));
            if (dihedral > minSharpAngle)
            {
                ++vertNumSharp[_halfedge[e]._startVert];
                ++vertNumSharp[_halfedge[e]._endVert];
            }
            else
            {
                const bool faceSplit =
                    triIsFlatFace[tri1] != triIsFlatFace[tri2] ||
                    (triIsFlatFace[tri1] && triIsFlatFace[tri2] &&
                     !_meshRelation.triRef[tri1].SameFace(_meshRelation.triRef[tri2]));
                if (vertFlatFace[_halfedge[e]._startVert] == -2 && faceSplit)
                {
                    ++vertNumSharp[_halfedge[e]._startVert];
                }
                if (vertFlatFace[_halfedge[e]._endVert] == -2 && faceSplit)
                {
                    ++vertNumSharp[_halfedge[e]._endVert];
                }
            }
        }

        const int      numProp = std::max(oldNumProp, normalIdx + 3);
        FETArray<double> oldProperties(numProp * NumPropVert(), 0);
        _meshRelation.properties.swap(oldProperties);
        _meshRelation.numProp = numProp;
        if (_meshRelation.triProperties.size() == 0)
        {
            _meshRelation.triProperties.resize(numTri);
            for_each_n(autoPolicy(numTri, (size_t)1e5), countAt(0), numTri, [this](int tri)
                       {
                for (const int j : {0, 1, 2})
                    _meshRelation.triProperties[tri][j] = _halfedge[3 * tri + j]._startVert; });
        }
        FETArray<ivec3> oldTriProp(numTri, {-1, -1, -1});
        _meshRelation.triProperties.swap(oldTriProp);

        for (int tri = 0; tri < numTri; ++tri)
        {
            for (const int i : {0, 1, 2})
            {
                if (_meshRelation.triProperties[tri][i] >= 0)
                    continue;
                int       startEdge = 3 * tri + i;
                const int vert      = _halfedge[startEdge]._startVert;

                if (vertNumSharp[vert] < 2)
                { // 顶点只有一个法线
                    const vec3 normal   = vertFlatFace[vert] >= 0
                                              ? _faceNormal[vertFlatFace[vert]]
                                              : _vertNormal[vert];
                    int        lastProp = -1;
                    ForVert(startEdge, [&](int current)
                            {
                        const int thisTri = current / 3;
                        const int j = current - 3 * thisTri;
                        const int prop = oldTriProp[thisTri][j];
                        _meshRelation.triProperties[thisTri][j] = prop;
                        if (prop == lastProp) return;
                        lastProp = prop;
                        // 更新属性顶点
                        auto start = oldProperties.begin() + prop * oldNumProp;
                        std::copy(start, start + oldNumProp,
                            _meshRelation.properties.begin() + prop * numProp);
                        for (const int i : {0, 1, 2})
                            _meshRelation.properties[prop * numProp + normalIdx + i] =
                            normal[i]; });
                }
                else
                { // 顶点有多个法线
                    const vec3 centerPos = _vertPos[vert];
                    // 长度等于度数
                    std::vector<int> group;
                    // 长度等于法线数量
                    std::vector<vec3> normals;
                    int               current  = startEdge;
                    int               prevFace = current / 3;

                    do
                    { // 寻找一条锐边作为起点
                        int       next = NextHalfedge(_halfedge[current]._pairedHalfedge);
                        const int face = next / 3;

                        const double dihedral = degrees(
                            std::acos(glm::dot(_faceNormal[face], _faceNormal[prevFace])));
                        if (dihedral > minSharpAngle ||
                            triIsFlatFace[face] != triIsFlatFace[prevFace] ||
                            (triIsFlatFace[face] && triIsFlatFace[prevFace] &&
                             !_meshRelation.triRef[face].SameFace(
                                 _meshRelation.triRef[prevFace])))
                        {
                            break;
                        }
                        current  = next;
                        prevFace = face;
                    } while (current != startEdge);

                    const int endEdge = current;

                    struct FaceEdge
                    {
                        int  face;
                        vec3 edgeVec;
                    };

                    // 计算各锐边之间的伪法线
                    ForVert<FaceEdge>(
                        endEdge,
                        [this, centerPos, &vertNumSharp, &vertFlatFace](int current)
                        {
                            if (IsInsideQuad(current))
                            {
                                return FaceEdge({current / 3, vec3(NAN)});
                            }
                            const int  vert    = _halfedge[current]._endVert;
                            vec3       pos     = _vertPos[vert];
                            const vec3 edgeVec = centerPos - pos;
                            if (vertNumSharp[vert] < 2)
                            {
                                // 对侧顶点具有固定法线
                                const vec3 normal = vertFlatFace[vert] >= 0
                                                        ? _faceNormal[vertFlatFace[vert]]
                                                        : _vertNormal[vert];
                                // 把我们正在计算的这个法线向外展开,使该边具有
                                // 更均匀的曲率,以便与对侧法线衔接。实现方式
                                // 是让切线指向对侧的 bezier 控制点,
                                // 而不是指向顶点本身。
                                pos += vec3(TangentFromNormal(normal, _halfedge[current]._pairedHalfedge));
                            }
                            return FaceEdge({current / 3, SafeNormalize(pos - centerPos)});
                        },
                        [this, &triIsFlatFace, &normals, &group, minSharpAngle](int current, const FaceEdge& here, FaceEdge& next)
                        {
                            (void*)&current;
                            const double dihedral = degrees(std::acos(glm::dot(_faceNormal[here.face], _faceNormal[next.face])));
                            if (dihedral > minSharpAngle ||
                                triIsFlatFace[here.face] != triIsFlatFace[next.face] ||
                                (triIsFlatFace[here.face] && triIsFlatFace[next.face] &&
                                 !_meshRelation.triRef[here.face].SameFace(
                                     _meshRelation.triRef[next.face])))
                            {
                                normals.push_back(vec3(0.0));
                            }
                            group.push_back(int(normals.size() - 1));
                            if (std::isfinite(next.edgeVec.x))
                            {
                                normals.back() += SafeNormalize(glm::cross(next.edgeVec, here.edgeVec)) * AngleBetween(here.edgeVec, next.edgeVec);
                            }
                            else
                            {
                                next.edgeVec = here.edgeVec;
                            }
                        });

                    for (auto& normal : normals)
                    {
                        normal = SafeNormalize(normal);
                    }

                    int lastGroup = 0;
                    int lastProp  = -1;
                    int newProp   = -1;
                    int idx       = 0;
                    ForVert(endEdge, [&](int current1)
                            {
                        const int thisTri =   current1 / 3;
                        const int j       =   current1 - 3 * thisTri;
                        const int prop    =   oldTriProp[thisTri][j];
                        auto      start   =   oldProperties.begin() + prop * oldNumProp;

                        if (group[idx] != lastGroup && group[idx] != 0 && prop == lastProp)
                        {
                            // 拆分属性顶点:复制一份,但使用更新后的法线
                            lastGroup   = group[idx];
                            newProp     = (int)NumPropVert();
                            _meshRelation.properties.resize(_meshRelation.properties.size() +
                                numProp);
                            std::copy(start, start + oldNumProp,
                                _meshRelation.properties.begin() + newProp * numProp);
                            for (const int i : {0, 1, 2}) {
                                _meshRelation.properties[newProp * numProp + normalIdx + i] =
                                    normals[group[idx]][i];
                            }
                        }
                        else if (prop != lastProp)
                        {
                            // 更新属性顶点
                            lastProp = prop;
                            newProp = prop;
                            std::copy(start, start + oldNumProp,
                                _meshRelation.properties.begin() + prop * numProp);
                            for (const int i : {0, 1, 2})
                                _meshRelation.properties[prop * numProp + normalIdx + i] =
                                normals[group[idx]][i];
                        }

                        // 指向更新后的属性顶点
                        _meshRelation.triProperties[thisTri][j] = newProp;
                        ++idx; });
                }
            }
        }
    }

    /// <summary>
    /// 切线通过把权重设为零而变平,以此形成锐边。
    /// 这是平滑地降低权重以增强锐度的自然极限。
    /// 该极限能得到尚可的形状,但它会使参数化被拉伸,
    /// 并在边附近产生压缩;这对处理紧密曲率有利,
    /// 但对属性插值不利。本函数修正锐边在该极限处的
    /// 参数拉伸,因为此时已经没有曲率需要处理。
    /// 注意这也会改变整体形状 —— 使其曲率
    /// 更加均匀。
    /// </summary>
    void FEManifold::Impl::LinearizeFlatTangents()
    {
        const int n = (int)_halfedgeTangent.size();
        for_each_n(autoPolicy(n, (size_t)1e4), countAt(0), n, [this](const int halfedge)
                   {
            vec4& tangent = _halfedgeTangent[halfedge];
            vec4& otherTangent = _halfedgeTangent[_halfedge[halfedge]._pairedHalfedge];

            const bool flat[2] = {tangent.w == 0, otherTangent.w == 0};
            if (!_halfedge[halfedge].isForward() || (!flat[0] && !flat[1]))
            {
                return;
            }

            const vec3 edgeVec = _vertPos[_halfedge[halfedge]._endVert] -
                _vertPos[_halfedge[halfedge]._startVert];

            if (flat[0] && flat[1])
            {
                tangent = vec4(edgeVec / 3.0, 1);
                otherTangent = vec4(-edgeVec / 3.0, 1);
            } else if (flat[0])
            {
                tangent = vec4((edgeVec + vec3(otherTangent)) / 2.0, 1);
            } else {
                otherTangent = vec4((-edgeVec + vec3(tangent)) / 2.0, 1);
            } });
    }

    /// <summary>
    /// 重新分配每个顶点周围的切线,使它们之间的夹角比例
    /// 与对应边之间三角形的角度比例一致。这样可以避免输出
    /// 形状发生折叠,并得到更平滑的结果。一个顶点上至少要有
    /// 一条固定的半边,该顶点才会被处理。若只有一条固定的半边,
    /// 则这条半边不被视为固定,而是把整个圆周旋转到
    /// 平均方向。
    /// </summary>
    void FEManifold::Impl::DistributeTangents(const Bools& fixedHalfedges)
    {
        const int numHalfedge = (int)fixedHalfedges.size();
        for_each_n(
            autoPolicy(numHalfedge, (size_t)1e4), countAt(0), numHalfedge,
            [this, &fixedHalfedges](int halfedge)
            {
                if (!fixedHalfedges[halfedge])
                    return;

                if (IsMarkedInsideQuad(halfedge))
                {
                    halfedge = NextHalfedge(_halfedge[halfedge]._pairedHalfedge);
                }

                vec3           normal(0.0);
                FETArray<double> currentAngle;
                FETArray<double> desiredAngle;

                const vec3 approxNormal = _vertNormal[_halfedge[halfedge]._startVert];
                const vec3 center       = _vertPos[_halfedge[halfedge]._startVert];
                vec3       lastEdgeVec =
                    SafeNormalize(_vertPos[_halfedge[halfedge]._endVert] - center);
                const vec3 firstTangent =
                    SafeNormalize(vec3(_halfedgeTangent[halfedge]));
                vec3 lastTangent = firstTangent;
                int  current     = halfedge;
                do
                {
                    current = NextHalfedge(_halfedge[current]._pairedHalfedge);
                    if (IsMarkedInsideQuad(current))
                        continue;
                    const vec3 thisEdgeVec =
                        SafeNormalize(_vertPos[_halfedge[current]._endVert] - center);
                    const vec3 thisTangent =
                        SafeNormalize(vec3(_halfedgeTangent[current]));
                    normal += glm::cross(thisTangent, lastTangent);
                    // 累加求和
                    desiredAngle.push_back(
                        AngleBetween(thisEdgeVec, lastEdgeVec) +
                        (desiredAngle.size() > 0 ? desiredAngle.back() : 0));
                    if (current == halfedge)
                    {
                        currentAngle.push_back(kTwoPi);
                    }
                    else
                    {
                        currentAngle.push_back(AngleBetween(thisTangent, firstTangent));
                        if (glm::dot(approxNormal, glm::cross(thisTangent, firstTangent)) < 0)
                        {
                            currentAngle.back() = kTwoPi - currentAngle.back();
                        }
                    }
                    lastEdgeVec = thisEdgeVec;
                    lastTangent = thisTangent;
                } while (!fixedHalfedges[current]);

                if (currentAngle.size() == 1 || glm::dot(normal, normal) == 0)
                    return;

                const double scale  = currentAngle.back() / desiredAngle.back();
                double       offset = 0;
                if (current == halfedge)
                { // 只有一条固定半边时,求平均偏移
                    for (size_t i = 0; i < currentAngle.size(); ++i)
                    {
                        offset += Wrap(currentAngle[i] - scale * desiredAngle[i]);
                    }
                    offset /= currentAngle.size();
                }

                current  = halfedge;
                size_t i = 0;
                do
                {
                    current = NextHalfedge(_halfedge[current]._pairedHalfedge);
                    if (IsMarkedInsideQuad(current))
                        continue;
                    desiredAngle[i] *= scale;
                    const double lastAngle = i > 0 ? desiredAngle[i - 1] : 0;
                    // 收缩钝角
                    if (desiredAngle[i] - lastAngle > kPi)
                    {
                        desiredAngle[i] = lastAngle + kPi;
                    }
                    else if (i + 1 < desiredAngle.size() && scale * desiredAngle[i + 1] - desiredAngle[i] > kPi)
                    {
                        desiredAngle[i] = scale * desiredAngle[i + 1] - kPi;
                    }
                    const double angle = currentAngle[i] - desiredAngle[i] - offset;
                    vec3         tangent(_halfedgeTangent[current]);
                    const quat   q = glm::angleAxis(angle, glm::normalize(normal));
                    _halfedgeTangent[current] =
                        vec4(glm::rotate(q, tangent), _halfedgeTangent[current].w);
                    ++i;
                } while (!fixedHalfedges[current]);
            });
    }

    /// <summary>
    /// 计算 _halfedgeTangent,以便对流形进行细化和平滑。
    /// 这些切线沿每条边构成加权的三次 Bezier 曲线。
    /// 本函数尽可能生成圆弧(最小化最大曲率),
    /// 并受指定的属性法线约束。对于法线形成不连续的边,
    /// 切线向量长度为零,使形状能够以最小的振荡
    /// 形成尖锐的角。
    /// </summary>
    void FEManifold::Impl::CreateTangents(int normalIdx)
    {
        ZoneScoped;
        const int numVert     = (int)NumVert();
        const int numHalfedge = (int)_halfedge.size();
        _halfedgeTangent.resize(0);
        FETArray<vec4> tangent(numHalfedge);
        Bools        fixedHalfedge(numHalfedge, false);

        Ints vertHalfedge = VertHalfedge();
        for_each_n(
            autoPolicy(numVert, (size_t)1e4), vertHalfedge.begin(), numVert,
            [this, &tangent, &fixedHalfedge, normalIdx](int e)
            {
                struct FlatNormal
                {
                    bool isFlatFace;
                    vec3 normal;
                };

                ivec2 faceEdges(-1, -1);

                ForVert<FlatNormal>(
                    e,
                    [normalIdx, this](int halfedge)
                    {
                        const vec3 normal = GetNormal(halfedge, normalIdx);
                        const vec3 diff   = _faceNormal[halfedge / 3] - normal;
                        return FlatNormal(
                            {glm::dot(diff, diff) < kPrecision * kPrecision, normal});
                    },
                    [&faceEdges, &tangent, &fixedHalfedge, this](
                        int halfedge, const FlatNormal& here, const FlatNormal& next)
                    {
                        if (IsInsideQuad(halfedge))
                        {
                            tangent[halfedge] = {0, 0, 0, -1};
                            return;
                        }
                        // 标记特殊边
                        const vec3 diff = next.normal - here.normal;
                        const bool differentNormals =
                            glm::dot(diff, diff) > kPrecision * kPrecision;
                        if (differentNormals || here.isFlatFace != next.isFlatFace)
                        {
                            fixedHalfedge[halfedge] = true;
                            if (faceEdges[0] == -1)
                            {
                                faceEdges[0] = halfedge;
                            }
                            else if (faceEdges[1] == -1)
                            {
                                faceEdges[1] = halfedge;
                            }
                            else
                            {
                                faceEdges[0] = -2;
                            }
                        }
                        // 计算切线
                        if (differentNormals)
                        {
                            const vec3 edgeVec = _vertPos[_halfedge[halfedge]._endVert] -
                                                 _vertPos[_halfedge[halfedge]._startVert];
                            const vec3 dir    = glm::cross(here.normal, next.normal);
                            tangent[halfedge] = CircularTangent(
                                (glm::dot(dir, edgeVec) < 0 ? -1.0 : 1.0) * dir, edgeVec);
                        }
                        else
                        {
                            tangent[halfedge] = TangentFromNormal(here.normal, halfedge);
                        }
                    });

                if (faceEdges[0] >= 0 && faceEdges[1] >= 0)
                {
                    const vec3 edge0 = _vertPos[_halfedge[faceEdges[0]]._endVert] -
                                       _vertPos[_halfedge[faceEdges[0]]._startVert];
                    const vec3 edge1 = _vertPos[_halfedge[faceEdges[1]]._endVert] -
                                       _vertPos[_halfedge[faceEdges[1]]._startVert];
                    const vec3 newTangent = glm::normalize(edge0) - glm::normalize(edge1);
                    tangent[faceEdges[0]] = CircularTangent(newTangent, edge0);
                    tangent[faceEdges[1]] = CircularTangent(-newTangent, edge1);
                }
                else if (faceEdges[0] == -1 && faceEdges[0] == -1)
                {
                    fixedHalfedge[e] = true;
                }
            });

        _halfedgeTangent.swap(tangent);
        DistributeTangents(fixedHalfedge);
    }

    /// <summary>
    /// 计算 _halfedgeTangent,以便对流形进行细化和平滑。
    /// 这些切线沿每条边构成加权的三次 Bezier 曲线。
    /// 本函数尽可能生成圆弧(最小化最大曲率),
    /// 并受顶点法线约束。在指定了 sharpenedEdges 的地方,
    /// 与锐化边相交的切线会被缩短,从而把曲率集中到该处;
    /// 同时,锐边自身的切线会被对齐,
    /// 以保持连续性。
    /// </summary>
    void FEManifold::Impl::CreateTangents(std::vector<Smoothness> sharpenedEdges)
    {
        ZoneScoped;
        const int numHalfedge = (int)_halfedge.size();
        _halfedgeTangent.resize(0);
        FETArray<vec4> tangent(numHalfedge);
        Bools        fixedHalfedge(numHalfedge, false);

        Ints         vertHalfedge  = VertHalfedge();
        Bools        triIsFlatFace = FlatFaces();
        Ints         vertFlatFace  = VertFlatFace(triIsFlatFace);
        FETArray<vec3> vertNormal    = _vertNormal;
        for (size_t v = 0; v < NumVert(); ++v)
        {
            if (vertFlatFace[v] >= 0)
            {
                vertNormal[v] = _faceNormal[vertFlatFace[v]];
            }
        }

        for_each_n(autoPolicy(numHalfedge, (size_t)1e4), countAt(0), numHalfedge,
                   [&tangent, &vertNormal, this](const int edgeIdx)
                   {
                       tangent[edgeIdx] =
                           IsInsideQuad(edgeIdx)
                               ? vec4(0, 0, 0, -1)
                               : TangentFromNormal(
                                     vertNormal[_halfedge[edgeIdx]._startVert], edgeIdx);
                   });

        _halfedgeTangent.swap(tangent);

        // 在 _faces 周围添加锐化边,仅添加在面的一侧。
        for (size_t tri = 0; tri < NumTri(); ++tri)
        {
            if (!triIsFlatFace[tri])
                continue;
            for (const int j : {0, 1, 2})
            {
                const int tri2 = _halfedge[3 * tri + j]._pairedHalfedge / 3;
                if (!triIsFlatFace[tri2] || !_meshRelation.triRef[tri].SameFace(_meshRelation.triRef[tri2]))
                {
                    sharpenedEdges.push_back({3 * tri + j, 0});
                }
            }
        }

        using Pair = std::pair<Smoothness, Smoothness>;
        // 用默认平滑度 1 补齐缺失的成对项。
        std::map<int, Pair> edges;
        for (Smoothness edge : sharpenedEdges)
        {
            if (edge.smoothness >= 1)
                continue;
            const bool forward = _halfedge[edge.halfedge].isForward();
            const int  pair    = _halfedge[edge.halfedge]._pairedHalfedge;
            const int  idx     = forward ? (int)edge.halfedge : pair;
            if (edges.find(idx) == edges.end())
            {
                edges[idx] = {edge, {static_cast<size_t>(pair), 1}};
                if (!forward)
                    std::swap(edges[idx].first, edges[idx].second);
            }
            else
            {
                Smoothness& e = forward ? edges[idx].first : edges[idx].second;
                e.smoothness  = std::min(edge.smoothness, e.smoothness);
            }
        }

        std::map<int, std::vector<Pair>> vertTangents;
        for (const auto& value : edges)
        {
            const Pair edge = value.second;
            vertTangents[_halfedge[edge.first.halfedge]._startVert].push_back(edge);
            vertTangents[_halfedge[edge.second.halfedge]._startVert].push_back({edge.second, edge.first});
        }

        const int numVert = (int)NumVert();
        for_each_n(
            autoPolicy(numVert, (size_t)1e4), countAt(0), numVert,
            [this, &vertTangents, &fixedHalfedge, &vertHalfedge,
             &triIsFlatFace](int v)
            {
                auto it = vertTangents.find(v);
                if (it == vertTangents.end())
                {
                    fixedHalfedge[vertHalfedge[v]] = true;
                    return;
                }
                const std::vector<Pair>& vert = it->second;
                // 终止的锐边在其端点顶点处是平滑的。
                if (vert.size() == 1)
                    return;
                if (vert.size() == 2)
                { // 构造连续边
                    const int first       = (int)vert[0].first.halfedge;
                    const int second      = (int)vert[1].first.halfedge;
                    fixedHalfedge[first]  = true;
                    fixedHalfedge[second] = true;
                    const vec3 newTangent = glm::normalize(vec3(_halfedgeTangent[first]) -
                                                           vec3(_halfedgeTangent[second]));

                    const vec3 pos          = _vertPos[_halfedge[first]._startVert];
                    _halfedgeTangent[first] = CircularTangent(
                        newTangent, _vertPos[_halfedge[first]._endVert] - pos);
                    _halfedgeTangent[second] = CircularTangent(
                        -newTangent, _vertPos[_halfedge[second]._endVert] - pos);

                    double smoothness =
                        (vert[0].second.smoothness + vert[1].first.smoothness) / 2;
                    ForVert(first, [this, &smoothness, &vert, first,
                                    second](int current)
                            {
                    if (current == second) {
                        smoothness =
                            (vert[1].second.smoothness + vert[0].first.smoothness) / 2;
                    } else if (current != first && !IsMarkedInsideQuad(current)) {
                        SharpenTangent(current, smoothness);
                    } });
                }
                else
                { // 对顶点均匀锐化
                    double smoothness = 0;
                    double denom      = 0;
                    for (const Pair& pair : vert)
                    {
                        smoothness += pair.first.smoothness;
                        smoothness += pair.second.smoothness;
                        denom += pair.first.smoothness == 0 ? 0 : 1;
                        denom += pair.second.smoothness == 0 ? 0 : 1;
                    }
                    smoothness /= denom;

                    ForVert((int)vert[0].first.halfedge,
                            [this, &triIsFlatFace, smoothness](int current)
                            {
                                if (!IsMarkedInsideQuad(current))
                                {
                                    const int pair = _halfedge[current]._pairedHalfedge;
                                    SharpenTangent(current, triIsFlatFace[current / 3] || triIsFlatFace[pair / 3] ? 0 : smoothness);
                                }
                            });
                }
            });

        LinearizeFlatTangents();
        DistributeTangents(fixedHalfedge);
    }

    void FEManifold::Impl::Refine(std::function<int(vec3, vec4, vec4)> edgeDivisions, bool keepInterior)
    {
        if (IsEmpty())
            return;
        FEManifold::Impl      old      = *this;
        FETArray<Barycentric> vertBary = Subdivide(edgeDivisions, keepInterior);
        if (vertBary.size() == 0)
            return;

        if (old._halfedgeTangent.size() == old._halfedge.size())
        {
            for_each_n(autoPolicy(NumTri(), (size_t)1e4), countAt(0), NumVert(),
                       InterpTri({_vertPos, vertBary, &old}));
        }

        _halfedgeTangent.resize(0);
        Finish();
        CreateFaces();
        _meshRelation.originalID = -1;
    }

}