
#pragma     once
#include    <functional>
#include    <memory>

#ifdef MANIFOLD_EXPORT
#include    <iostream>
#endif

#include    "FECommon.h"
#include    "FETArrayView.h"

namespace   FE
{
    /// <summary>
    /// 允许修改在 MANIFOLD_DEBUG 模式下检查的断言。
    /// </summary>
    /// <returns>ExecutionParams&amp;</returns>
    ExecutionParams& ManifoldParams();

    class FECsgNode;
    class FECsgLeafNode;

    // ===== 核心 =====
    // 本库的核心类

    /// <summary>
    /// 适合直接送入图形库的网格输入/输出格式。
    /// </summary>
    /// <remarks>
    /// 由于顶点会在不匹配的属性边界处被复制，因此它可能不是流形。额外的合并向量
    /// 保存了这些缺失的信息，从而可以重建流形。MeshGL 是标准单精度版本的别名。
    /// 使用 MeshGL64 可输出 FEManifold 内部使用的完整双精度数据。
    /// </remarks>
    template<typename Precision, typename I = uint32_t>
    struct MeshGLP
    {
        using IType = I;
        /// <summary>
        /// 属性顶点数量
        /// </summary>
        I NumVert() const
        {
            return (I)(vertProperties.size()) / numProp;
        };
        /// <summary>
        /// 三角形数量
        /// </summary>
        I NumTri() const
        {
            return (I)(triVerts.size()) / 3;
        };
        /// <summary>
        /// 每个顶点的属性数量，始终 >= 3。
        /// </summary>
        I numProp = 3;
        /// <summary>
        /// 所有顶点属性的扁平、GL 风格交错列表：propVal =
        /// vertProperties[vert * numProp + propIdx]。前三个属性
        /// 始终是位置 x, y, z。
        /// </summary>
        std::vector<Precision> vertProperties;
        /// <summary>
        /// 每个三角形三个角点的顶点索引，按逆时针（从外侧看）
        /// 顺序排列。
        /// </summary>
        std::vector<I> triVerts;
        /// <summary>
        /// 可选：仅包含重建流形所需合并的顶点索引的列表。
        /// </summary>
        std::vector<I> mergeFromVert;
        /// <summary>
        /// 可选：长度与 mergeFromVert 相同，对应位置的值包含要合并到的顶点。
        /// 两者位置完全相同，但其他属性可能不同。
        /// </summary>
        std::vector<I> mergeToVert;
        /// <summary>
        /// 可选：指示与某个特定输入网格实例相对应的三角形 run。这些 run 覆盖
        /// 整个 triVerts，并按 runOriginalID 排序。第 i 个 run 从
        /// triVerts[runIndex[i]] 开始，到 triVerts[runIndex[i+1]] 结束。
        /// 所有 runIndex 值都能被 3 整除。返回的 runIndex 总是比
        /// runOriginalID 长 1，但输入时也允许长度相同：此时会自动追加
        /// triVerts.size()。
        /// </summary>
        std::vector<I> runIndex;
        /// <summary>
        /// 可选：该三角形 run 来源网格的 OriginalID。此 ID 非常适合
        /// 将材质重新应用到输出网格上。多个 run 可能具有相同的 ID，
        /// 例如表示同一输入网格的不同副本。如果你创建的输入 MeshGL 需要
        /// 被引用为一个或多个原始网格，请确保使用 ReserveIDs() 设置唯一值。
        /// </summary>
        std::vector<uint32_t> runOriginalID;
        /// <summary>
        /// 可选：为每个 run 存储一个 3x4 变换，表示相应原始网格
        /// 经过何种变换产生了该三角形 run。该矩阵按列主序存储，
        /// 整个向量的长度为 12 * runOriginalID.size()。
        /// </summary>
        std::vector<Precision> runTransform;
        /// <summary>
        /// 可选：长度为 NumTri，包含该三角形来源的面 ID。自动生成时，
        /// 此 ID 是原始网格中的三角形索引。该索引/ID 仅供外部使用
        /// （例如重建多边形面），不会影响 FEManifold 的算法。
        /// </summary>
        std::vector<I> faceID;
        /// <summary>
        /// 可选：用于平滑 Refine() 的 X-Y-Z-W 加权切向量。若非空，其长度必须
        /// 恰好是 Mesh.triVerts 的四倍。索引方式为 4 * (3 * tri + i) + j，
        /// i &lt; 3，j &lt; 4，表示 Mesh.triVerts[tri][i] 沿逆时针方向的切向量值。
        /// 若为空，则网格为分面（faceted）形式。
        /// </summary>
        std::vector<Precision> halfedgeTangent;
        /// <summary>
        /// 网格简化的容差。创建 FEManifold 时，实际使用的容差取此值与
        /// 由包围盒尺寸得出的基准容差中的较大者。任何短于容差的边都可能被折叠。
        /// 当浮点误差累积时，容差可能会被放大。
        /// </summary>
        Precision tolerance = 0;

        MeshGLP() = default;

        /// <summary>
        /// 更新 mergeFromVert 和 mergeToVert 向量，以创建一个流形实体。如果该 MeshGL
        /// 已经是流形，则不做任何修改，函数返回 false。否则，将在容差范围内（取 MeshGL
        /// 容差与基准包围盒容差中的较大者）沿开放边合并顶点，保留现有合并向量中的内容，
        /// 并返回 true。
        /// </summary>
        /// <remarks>
        /// 不保证结果是流形——这是一个尽力而为的辅助函数，主要用于以下情形：
        /// 生成了流形的多材质 MeshGL，但其合并向量在经由某种文件格式往返后丢失。
        /// 若结果不是流形，用其构造 FEManifold 时会报告错误状态。
        /// </remarks>
        bool Merge();

        /// <summary>
        /// 返回第 i 个顶点的 x, y, z 位置。
        /// </summary>
        /// <param name="v">顶点索引。</param>
        glm::tvec3<Precision> GetVertPos(size_t v) const
        {
            size_t offset = v * numProp;
            return glm::tvec3<Precision>(vertProperties[offset],
                                         vertProperties[offset + 1],
                                         vertProperties[offset + 2]);
        }

        /// <summary>
        /// 返回第 i 个三角形的三个顶点索引。
        /// </summary>
        /// <param name="t">三角形索引。</param>
        glm::tvec3<I> GetTriVerts(size_t t) const
        {
            size_t offset = 3 * t;
            return glm::tvec3<I>(triVerts[offset], triVerts[offset + 1],
                                 triVerts[offset + 2]);
        }

        /// <summary>
        /// 返回第 i 条半边的 x, y, z, w 切向量。
        /// </summary>
        /// <param name="h">半边索引（3 * 三角形索引 + [0|1|2]）。</param>
        glm::tvec4<Precision> GetTangent(size_t h) const
        {
            size_t offset = 4 * h;
            return glm::tvec4<Precision>(
                halfedgeTangent[offset], halfedgeTangent[offset + 1],
                halfedgeTangent[offset + 2], halfedgeTangent[offset + 3]);
        }
    };

    /// <summary>
    /// 单精度——适用于大多数用途，尤其是图形领域。
    /// </summary>
    using MeshGL = MeshGLP<float>;
    /// <summary>
    /// 双精度、64 位索引——最适合超大型网格。
    /// </summary>
    using MeshGL64 = MeshGLP<double, uint64_t>;

    /// <summary>
    /// 本库对有向二维流形三角形网格的内部表示——固体对象的一种简单边界表示。
    /// 使用此类来存储和操作实体，并使用 MeshGL 进行输入输出。
    /// </summary>
    /// <remarks>
    /// 除了存储几何数据之外，FEManifold 还可以存储任意数量的顶点属性。这些属性可以是
    /// 任何内容，例如法线、UV 坐标、颜色等，但本库完全不限定其含义。所有属性都只是
    /// 按通道号索引的 float 值，通道号的含义由用户自行维护。
    ///
    /// FEManifold 允许共享顶点属性以提高存储效率，也允许单个几何顶点关联多个属性顶点，
    /// 从而在不牺牲流形性的前提下支持属性的突变，例如在布尔交集处。
    ///
    /// FEManifold 还通过 OriginalID 以及可经 MeshGL 访问的 faceID 和变换，记录其与输入
    /// 之间的关系。这使得经过多次操作后仍能将对象级属性重新关联到输出上，尤其适用于
    /// 材质。由于不同对象的属性不会混合，因此不要求各输入之间通道的含义保持一致。
    /// </remarks>
    class FEManifold
    {
    public:
        // ===== 基础操作 =====
        // 复制 / 移动 / 赋值
        FEManifold();
        ~FEManifold();
        FEManifold(const FEManifold& other);
        FEManifold& operator=(const FEManifold& other);
        FEManifold(FEManifold&&) noexcept;
        FEManifold& operator=(FEManifold&&) noexcept;

        // ===== 输入与输出 =====
        // 创建并获取任意流形
        FEManifold(const MeshGL&);
        FEManifold(const MeshGL64&);
        MeshGL   GetMeshGL(int normalIdx = -1) const;
        MeshGL64 GetMeshGL64(int normalIdx = -1) const;

        // ===== 构造函数 =====
        // 拓扑操作、基本图元以及 SDF

        /// <summary>
        /// 此操作返回一个包含拓扑上不连通的流形（FEManifold）数组。
        /// 如果所有内容都是连通的，则该向量的长度为1，包含原始对象的副本。
        /// 它是Compose()操作的逆操作。
        /// </summary>
        /// <returns>一个包含拓扑上不连通的流形的数组。</returns>
        std::vector<FEManifold> Decompose() const;

        /// <summary>
        /// 从其他流形的向量构造一个新的流形。这是一个纯拓扑操作，因此应谨慎以避免创建重叠的结果。
        /// 它是Decompose()操作的逆操作。
        /// </summary>
        /// <param name="manifolds">要联合在一起的流形集合</param>
        /// <remarks>
        /// 与此方法相对的是Decompose()方法，它将一个流形分解成多个拓扑上不连通的子流形。
        /// </remarks>
        /// <returns>一个新的流形，它是输入流形集合的联合</returns>
        static FEManifold Compose(const std::vector<FEManifold>&);
        /// <summary>
        /// 构造一个以原点为中心的正四面体，其中一个顶点位于(1,1,1)，其余顶点位于对称位置。
        /// </summary>
        /// <remarks>
        /// 此构造函数用于创建一个正四面体，它是一个具有四个等边三角形的多面体。
        /// 正四面体的一个顶点位于坐标(1,1,1)，其余三个顶点则位于与原点对称的位置，
        /// 确保了正四面体的对称性和中心位于原点。
        /// </remarks>
        static FEManifold Tetrahedron();

        /// <summary>
        /// 构造一个单位立方体（所有边长为1），默认情况下位于第一象限并接触原点。
        /// 如果尺寸中的任何维度为负，或者如果全部为零，则返回一个空的流形。
        /// </summary>
        /// <param name="size">盒子的X、Y和Z维度。</param>
        /// <param name="center">设置为true以将中心移至原点。</param>
        /// <remarks>
        /// 此构造函数用于创建一个单位立方体，其所有边长默认都为1。
        /// 如果<paramref name="size"/>中的任何值为负，或者所有值都为0，
        /// 则构造函数将返回一个空的流形对象，表示没有几何体被构造。
        /// <paramref name="center"/>参数控制立方体的中心位置，
        /// 如果设置为true，则立方体的中心将位于原点，否则立方体将位于默认位置（通常是第一象限的角落）。
        /// </remarks>
        /// <returns>构造的立方体流形对象，或者如果尺寸无效，则返回一个空的流形。</returns>

        static FEManifold Cube(vec3 size = vec3(1.0), bool center = false);

        /// <summary>
        /// 一个用于挤出圆圈的常用情况的便捷构造函数。如果指定了两个半径，也可以形成圆锥体。
        /// </summary>
        /// <param name="height">Z轴方向上的高度。</param>
        /// <param name="radiusLow">底部圆圈的半径。必须为正数。</param>
        /// <param name="radiusHigh">顶部圆圈的半径。可以为零。默认为与radiusLow相等。</param>
        /// <param name="circularSegments">围绕圆圈使用的线段数量。默认值由静态类Defaults计算。</param>
        /// <param name="center">设置为true以将中心移至原点。默认为原点在底部。</param>
        /// <remarks>
        /// 此构造函数提供了一种快速创建挤出圆圈或圆锥体的方法。通过调整高度和两个半径的值，可以生成不同形状的几何体。
        /// circularSegments参数控制圆圈的平滑度，线段数量越多，圆圈越平滑。
        /// center参数决定了几何体的中心位置，如果设置为true，则中心将位于原点，否则原点将位于底部。
        /// </remarks>
        static FEManifold Cylinder(double height, double radiusLow, double radiusHigh = -1.0, int circularSegments = 0, bool center = false);

        /// <summary>
        /// 构造一个给定半径的测地线球体。
        /// </summary>
        /// <param name="radius">球体的半径。必须为正数。</param>
        /// <param name="circularSegments">沿球体直径的分段数。由于该球体是通过细化正八面体构造的，因此此数字将始终向上舍入到最近的4的倍数。这意味着在所有三个轴平面上都有一个顶点圆。默认值由静态类Defaults计算。</param>
        /// <remarks>
        /// 测地线球体是一种特殊的球体，其表面由沿着大圆的等距点（即测地线）连接而成。
        /// 通过细化正八面体，可以生成一个近似的测地线球体，其顶点数总是4的倍数。
        /// </remarks>
        /// <returns>构造的测地线球体对象（具体类型取决于实现）。</returns>
        static FEManifold Sphere(double radius, int circularSegments = 0);

        /// <summary>
        /// 从输入的符号距离函数（SDF）构造水平集流形。
        /// 使用类似于行进立方体但更适合流形性的行进四面体算法。
        /// 方法采用体心立方网格，并尽可能将网格点吸附到表面上以避免短边的形成。
        /// </summary>
        /// <param name="sdf">符号距离函数，其函数签名为 `double Invoke(vec3 point)`，返回给定点在三维空间中的符号距离。正值表示内部，负值表示外部。该函数不需要是真正的距离函数，甚至也不需要连续。</param>
        /// <param name="bounds">定义网格范围的轴对齐边界框。</param>
        /// <param name="edgeLength">最终结果中三角形的近似最大边长。这会影响网格间距，从而对性能产生强烈影响。</param>
        /// <param name="level">从SDF中提取表面的值；默认为零。使用正值可以内缩网格，使用负值可以外扩网格。</param>
        /// <param name="tolerance">确保每个顶点与真实表面的距离不超过此值。默认为-1，将返回基于两个最近网格点的插值交叉点。小的正值将要求每个输出顶点进行更多的SDF评估。</param>
        /// <param name="canParallel">指示是否允许并行处理的标志。在某些情况下，并行策略可能会违反语言运行时的假设，导致崩溃。此参数允许绑定在编译时启用了MANIFOLD_PAR的情况下仍然使用LevelSet。</param>
        /// <remarks>
        /// 此方法主要用于从符号距离函数生成三维网格表示。
        /// </remarks>
        /// <returns>构造的水平集流形。</returns>
        static FEManifold LevelSet(std::function<double(vec3)> sdf, Box bounds, double edgeLength, double level = 0, double tolerance = -1, bool canParallel = true);

        /// <summary>
        /// 返回此对象在指定 Z 高度（默认为零）处与 X-Y 平面平行的横截面。
        /// 使用等于包围盒底部的高度将返回底部的 _faces，而使用等于包围盒顶部的
        /// 高度则返回空。
        /// </summary>
        /// <param name="height"></param>
        /// <returns></returns>
        Polygons Slice(double height = 0) const;

        /// <summary>
        /// 返回表示该对象在X-Y平面上投影轮廓的多边形。
        /// 这些多边形通常会发生自相交，因此在使用它们之前，建议使用CrossSection的正填充规则
        /// 对它们进行处理，以获得合理的结果。
        /// </summary>
        /// <returns></returns>
        Polygons Project() const;
        /// <summary>
        /// 通过沿Z轴拉伸一组非重叠多边形来构造一个流形。
        /// 请注意，如果扭转角度（twistDegrees）较大而分段数（nDivisions）较小，
        /// 可能会导致自相交。这里不进行此类检查，用户需要自行选择合适的参数。
        /// </summary>
        /// <param name="crossSection">要拉伸的一组非重叠多边形</param>
        /// <param name="height">拉伸的Z轴方向上的长度</param>
        /// <param name="nDivisions">形状垂直方向上插入的横截面额外副本的数量；与扭转角度(twistDegrees)结合使用时特别有用，可以避免插值伪影,默认为无额外副本</param>
        /// <param name="twistDegrees">顶部横截面相对于底部的扭转角度,中间的分段将线性插值此扭转</param>
        /// <param name="scaleTop">顶部在X和Y方向上的缩放比例（独立缩放）。如果缩放比例为{0, 0}，则形成一个纯锥体，顶部只有一个顶点。请注意，缩放是在扭转之后应用的。默认为{1, 1}。</param>
        /// <returns></returns>
        static FEManifold Extrude(const Polygons& crossSection, double height, int nDivisions = 0, double twistDegrees = 0.0, vec2 scaleTop = vec2(1.0));
        /// <summary>
        /// 通过围绕Y轴旋转横截面多边形集合，并将旋转后的形状设置为结果流形的Z轴，来构造一个流形。
        /// 如果多边形跨越Y轴，则仅使用X轴正侧的部分。
        /// 几何上有效的输入将产生几何上有效的输出。
        /// </summary>
        /// <param name="crossSection">要旋转的非重叠多边形集合。</param>
        /// <param name="circularSegments">沿直径的分段数。默认值由静态类Defaults计算。</param>
        /// <param name="revolveDegrees">旋转的度数。默认为360度。</param>
        /// <returns>构造的流形。</returns>
        static FEManifold Revolve(const Polygons& crossSection, int circularSegments = 0, double revolveDegrees = 360.0f);

        enum class Error
        {
            NoError,
            NonFiniteVertex,
            NotManifold,
            VertexOutOfBounds,
            PropertiesWrongLength,
            MissingPositionProperties,
            MergeVectorsDifferentLengths,
            MergeIndexOutOfBounds,
            TransformWrongLength,
            RunIndexWrongLength,
            FaceIDWrongLength,
            InvalidConstruction,
        };

        // ===== 信息查询 =====
        // 流形的详细信息
        Error  Status() const;
        bool   IsEmpty() const;
        size_t NumVert() const;
        size_t NumEdge() const;
        size_t NumTri() const;
        size_t NumProp() const;
        size_t NumPropVert() const;
        Box    BoundingBox() const;

        /// <summary>
        /// 属（Genus）：在数学和拓扑学中，属是一个用于描述曲面类型的整数。
        /// 它表示曲面上“把手”的数量，这里的“把手”可以理解为曲面上可以穿过而不离开曲面的环的数量。
        /// 例如，一个球体（没有洞）的属为0，因为它没有把手；一个环面（有一个洞）的属为1，因为它有一个把手。
        /// 流形：在这里，流形通常指的是一个二维曲面，它嵌入在三维空间中，并且没有自相交或边界。流形可以是简单的形状，如球体或环面，也可以是更复杂的形状。
        /// Decompose()方法：这个注释提到，在获取属之前最好先调用Decompose()方法。
        /// 这可能是因为流形可能由多个相互连接的网格（或组件）组成，而属这个属性仅对单个、不连通的网格有意义。Decompose()方法可能用于将流形分解成这样的单个网格，以便可以分别计算它们的属。
        /// </summary>
        /// <returns></returns>
        int Genus() const;

        /// <summary>
        /// 容差值：
        /// 这是一个数值参数，用于定义“接近”或“相似”的标准。在这个上下文中，它决定了何时两个三角形应该被视为共面并合并，
        /// 以及何时一条边应该被视为太短而需要被折叠。
        /// 共面三角形：
        /// 在计算机图形学中，如果两个或多个三角形在几何上非常接近并且几乎位于同一平面上，则它们可以被视为共面。
        /// 当这些三角形在容差范围内时，软件可能会将它们合并为一个更大的三角形，以减少多边形的数量并简化模型。
        /// 折叠短边：
        /// 如果一条边的长度小于容差值，软件可能会决定这条边太短，不足以在视觉上产生显著效果，因此会将其折叠掉。
        /// 这通常意味着将这条边所连接的两个顶点合并为一个顶点。
        /// </summary>
        /// <returns></returns>
        double GetTolerance() const;

        /// <summary>
        /// 返回表面积
        /// </summary>
        /// <returns></returns>
        double SurfaceArea() const;
        /// <summary>
        /// 返回体积
        /// </summary>
        /// <returns></returns>
        double Volume() const;
        /// <summary>
        /// 返回两个流形之间的最小间隙。返回一个介于0和searchLength之间的double类型值
        /// </summary>
        /// <param name="other"></param>
        /// <param name="searchLength"></param>
        /// <returns></returns>
        double MinGap(const FEManifold& other, double searchLength) const;

        // ===== 网格 ID =====
        // 流形与输入网格之间关系的详细信息，用于重新应用网格属性。
        int             OriginalID() const;
        FEManifold        AsOriginal() const;
        static uint32_t ReserveIDs(uint32_t);

        // ===== 变换 =====
        FEManifold Translate(vec3) const;
        FEManifold Scale(vec3) const;
        FEManifold Rotate(double xDegrees, double yDegrees = 0.0,
                        double zDegrees = 0.0) const;
        FEManifold Mirror(vec3) const;
        FEManifold Transform(const mat3x4&) const;
        FEManifold Warp(std::function<void(vec3&)>) const;
        FEManifold WarpBatch(std::function<void(FETArrayView<vec3>)>) const;
        FEManifold SetTolerance(double) const;

        // ===== 布尔运算 =====
        // 合并两个流形
        FEManifold        Boolean(const FEManifold& second, OpType op) const;
        static FEManifold BatchBoolean(const std::vector<FEManifold>& manifolds,
                                     OpType                       op);
        // 布尔运算简写
        FEManifold                      operator+(const FEManifold&) const; // 相加（并集）
        FEManifold&                     operator+=(const FEManifold&);
        FEManifold                      operator-(const FEManifold&) const; // 相减（差集）
        FEManifold&                     operator-=(const FEManifold&);
        FEManifold                      operator^(const FEManifold&) const; // 交集
        FEManifold&                     operator^=(const FEManifold&);
        std::pair<FEManifold, FEManifold> Split(const FEManifold&) const;
        std::pair<FEManifold, FEManifold> SplitByPlane(vec3 normal, double originOffset) const;

        FEManifold TrimByPlane(vec3 normal, double originOffset) const;

        // ===== 属性 =====
        // 创建和修改顶点属性。
        FEManifold SetProperties(int numProp, std::function<void(double*, vec3, const double*)> propFunc) const;
        FEManifold CalculateCurvature(int gaussianIdx, int meanIdx) const;
        FEManifold CalculateNormals(int normalIdx, double minSharpAngle = 60) const;

        // ===== 平滑 =====
        // 通过计算切向量并将网格细化为更高的三角形数量来实现平滑。
        FEManifold        Refine(int) const;
        FEManifold        RefineToLength(double) const;
        FEManifold        RefineToTolerance(double) const;
        FEManifold        SmoothByNormals(int normalIdx) const;
        FEManifold        SmoothOut(double minSharpAngle = 60, double minSmoothness = 0) const;
        static FEManifold Smooth(const MeshGL&,
                               const std::vector<Smoothness>& sharpenedEdges = {});
        static FEManifold Smooth(const MeshGL64&,
                               const std::vector<Smoothness>& sharpenedEdges = {});

        // ===== 凸包 =====

        FEManifold        Hull() const;
        static FEManifold Hull(const std::vector<FEManifold>& manifolds);
        static FEManifold Hull(const std::vector<vec3>& pts);

        // ===== 测试钩子 =====
        // 这些仅用于内部测试。
        bool MatchesTriNormals() const;
        /// <summary>
        /// 共线的三角形数量
        /// </summary>
        /// <returns></returns>
        size_t NumDegenerateTris() const;
        /// <summary>
        /// 简单地返回此碰撞体与其他碰撞体之间边-面边界框重叠的总数
        /// </summary>
        /// <param name="second"></param>
        /// <returns></returns>
        size_t NumOverlaps(const FEManifold& second) const;
        /// <summary>
        ///
        /// </summary>
        /// <returns></returns>
        double GetEpsilon() const;

        struct Impl;

#ifdef MANIFOLD_EXPORT
        static FEManifold ImportMeshGL64(std::istream& stream);
#endif

    private:
        FEManifold(std::shared_ptr<FECsgNode> pNode_);
        FEManifold(std::shared_ptr<Impl> pImpl_);
        static FEManifold                  Invalid();
        mutable std::shared_ptr<FECsgNode> pNode_;

        FECsgLeafNode& GetCsgLeafNode() const;
    };

}
