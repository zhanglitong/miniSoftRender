
#pragma once
#include <functional>
#include <memory>

#ifdef MANIFOLD_EXPORT
#include <iostream>
#endif

#include "manifold/common.h"
#include "manifold/vec_view.h"

namespace manifold
{
/**
 * @ingroup Debug
 *
 * Allows modification of the assertions checked in MANIFOLD_DEBUG mode.
 *
 * @return ExecutionParams&
 */
ExecutionParams& ManifoldParams();

class CsgNode;
class CsgLeafNode;

/** @addtogroup Core
 *  @brief The central classes of the library
 *  @{
 */

/**
 * @brief Mesh input/output suitable for pushing directly into graphics
 * libraries.
 *
 * This may not be manifold since the verts are duplicated along property
 * boundaries that do not match. The additional merge vectors store this missing
 * information, allowing the manifold to be reconstructed. MeshGL is an alias
 * for the standard single-precision version. Use MeshGL64 to output the full
 * double precision that Manifold uses internally.
 */
template <typename Precision, typename I = uint32_t>
struct MeshGLP 
{
    using   IType   =   I;
  /// Number of property vertices
  I NumVert() const { return (I)(vertProperties.size()) / numProp; };
  /// Number of triangles
  I NumTri() const { return (I)(triVerts.size()) / 3; };
  /// Number of properties per vertex, always >= 3.
  I numProp = 3;
  /// Flat, GL-style interleaved list of all vertex properties: propVal =
  /// vertProperties[vert * numProp + propIdx]. The first three properties are
  /// always the position x, y, z.
  std::vector<Precision> vertProperties;
  /// The vertex indices of the three triangle corners in CCW (from the outside)
  /// order, for each triangle.
  std::vector<I> triVerts;
  /// Optional: A list of only the vertex indicies that need to be merged to
  /// reconstruct the manifold.
  std::vector<I> mergeFromVert;
  /// Optional: The same length as mergeFromVert, and the corresponding value
  /// contains the vertex to merge with. It will have an identical position, but
  /// the other properties may differ.
  std::vector<I> mergeToVert;
  /// Optional: Indicates runs of triangles that correspond to a particular
  /// input mesh instance. The runs encompass all of triVerts and are sorted
  /// by runOriginalID. Run i begins at triVerts[runIndex[i]] and ends at
  /// triVerts[runIndex[i+1]]. All runIndex values are divisible by 3. Returned
  /// runIndex will always be 1 longer than runOriginalID, but same length is
  /// also allowed as input: triVerts.size() will be automatically appended in
  /// this case.
  std::vector<I> runIndex;
  /// Optional: The OriginalID of the mesh this triangle run came from. This ID
  /// is ideal for reapplying materials to the output mesh. Multiple runs may
  /// have the same ID, e.g. representing different copies of the same input
  /// mesh. If you create an input MeshGL that you want to be able to reference
  /// as one or more originals, be sure to set unique values from ReserveIDs().
  std::vector<uint32_t> runOriginalID;
  /// Optional: For each run, a 3x4 transform is stored representing how the
  /// corresponding original mesh was transformed to create this triangle run.
  /// This matrix is stored in column-major order and the length of the overall
  /// vector is 12 * runOriginalID.size().
  std::vector<Precision> runTransform;
  /// Optional: Length NumTri, contains the source face ID this
  /// triangle comes from. When auto-generated, this ID will be a triangle index
  /// into the original mesh. This index/ID is purely for external use (e.g.
  /// recreating polygonal faces) and will not affect Manifold's algorithms.
  std::vector<I> faceID;
  /// Optional: The X-Y-Z-W weighted tangent vectors for smooth Refine(). If
  /// non-empty, must be exactly four times as long as Mesh.triVerts. Indexed
  /// as 4 * (3 * tri + i) + j, i < 3, j < 4, representing the tangent value
  /// Mesh.triVerts[tri][i] along the CCW edge. If empty, mesh is faceted.
  std::vector<Precision> halfedgeTangent;
  /// Tolerance for mesh simplification. When creating a Manifold, the tolerance
  /// used will be the maximum of this and a baseline tolerance from the size of
  /// the bounding box. Any edge shorter than tolerance may be collapsed.
  /// Tolerance may be enlarged when floating point error accumulates.
  Precision tolerance = 0;

  MeshGLP() = default;

  /**
   * Updates the mergeFromVert and mergeToVert vectors in order to create a
   * manifold solid. If the MeshGL is already manifold, no change will occur and
   * the function will return false. Otherwise, this will merge verts along open
   * edges within tolerance (the maximum of the MeshGL tolerance and the
   * baseline bounding-box tolerance), keeping any from the existing merge
   * vectors, and return true.
   *
   * There is no guarantee the result will be manifold - this is a best-effort
   * helper function designed primarily to aid in the case where a manifold
   * multi-material MeshGL was produced, but its merge vectors were lost due to
   * a round-trip through a file format. Constructing a Manifold from the result
   * will report an error status if it is not manifold.
   */
  bool Merge();

  /**
   * Returns the x, y, z position of the ith vertex.
   *
   * @param v vertex index.
   */
  glm::tvec3<Precision> GetVertPos(size_t v) const {
    size_t offset = v * numProp;
    return glm::tvec3<Precision>(vertProperties[offset],
                                 vertProperties[offset + 1],
                                 vertProperties[offset + 2]);
  }

  /**
   * Returns the three vertex indices of the ith triangle.
   *
   * @param t triangle index.
   */
  glm::tvec3<I> GetTriVerts(size_t t) const {
    size_t offset = 3 * t;
    return glm::tvec3<I>(triVerts[offset], triVerts[offset + 1],
                         triVerts[offset + 2]);
  }

  /**
   * Returns the x, y, z, w tangent of the ith halfedge.
   *
   * @param h halfedge index (3 * triangle_index + [0|1|2]).
   */
  glm::tvec4<Precision> GetTangent(size_t h) const {
    size_t offset = 4 * h;
    return glm::tvec4<Precision>(
        halfedgeTangent[offset], halfedgeTangent[offset + 1],
        halfedgeTangent[offset + 2], halfedgeTangent[offset + 3]);
  }
};

/**
 * @brief Single-precision - ideal for most uses, especially graphics.
 */
using MeshGL = MeshGLP<float>;
/**
 * @brief Double-precision, 64-bit indices - best for huge meshes.
 */
using MeshGL64 = MeshGLP<double, uint64_t>;

/**
 * @brief This library's internal representation of an oriented, 2-manifold,
 * triangle mesh - a simple boundary-representation of a solid object. Use this
 * class to store and operate on solids, and use MeshGL for input and output.
 *
 * In addition to storing geometric data, a Manifold can also store an arbitrary
 * number of vertex properties. These could be anything, e.g. normals, UV
 * coordinates, colors, etc, but this library is completely agnostic. All
 * properties are merely float values indexed by channel number. It is up to the
 * user to associate channel numbers with meaning.
 *
 * Manifold allows vertex properties to be shared for efficient storage, or to
 * have multiple property verts associated with a single geometric vertex,
 * allowing sudden property changes, e.g. at Boolean intersections, without
 * sacrificing manifoldness.
 *
 * Manifolds also keep track of their relationships to their inputs, via
 * OriginalIDs and the faceIDs and transforms accessible through MeshGL. This
 * allows object-level properties to be re-associated with the output after many
 * operations, particularly useful for materials. Since separate object's
 * properties are not mixed, there is no requirement that channels have
 * consistent meaning between different inputs.
 */
class Manifold {
 public:
  /** @name Basics
   *  Copy / move / assignment
   */
  ///@{
  Manifold();
  ~Manifold();
  Manifold(const Manifold& other);
  Manifold& operator=(const Manifold& other);
  Manifold(Manifold&&) noexcept;
  Manifold& operator=(Manifold&&) noexcept;
  ///@}

  /** @name Input & Output
   *  Create and retrieve arbitrary manifolds
   */
  ///@{
  Manifold(const MeshGL&);
  Manifold(const MeshGL64&);
  MeshGL GetMeshGL(int normalIdx = -1) const;
  MeshGL64 GetMeshGL64(int normalIdx = -1) const;
  ///@}

  /** @name Constructors
   *  Topological ops, primitives, and SDF
   */
  
   /// <summary>
   /// 此操作返回一个包含拓扑上不连通的流形（Manifold）数组。
   /// 如果所有内容都是连通的，则该向量的长度为1，包含原始对象的副本。
   /// 它是Compose()操作的逆操作。
   /// </summary>
   /// <returns>一个包含拓扑上不连通的流形的数组。</returns>
  std::vector<Manifold> Decompose() const;

  /// <summary>
  /// 从其他流形的向量构造一个新的流形。这是一个纯拓扑操作，因此应谨慎以避免创建重叠的结果。
  /// 它是Decompose()操作的逆操作。
  /// </summary>
  /// <param name="manifolds">要联合在一起的流形集合</param>
  /// <remarks>
  /// 与此方法相对的是Decompose()方法，它将一个流形分解成多个拓扑上不连通的子流形。
  /// </remarks>
  /// <returns>一个新的流形，它是输入流形集合的联合</returns>
  static Manifold       Compose(const std::vector<Manifold>&);
  /// <summary>
  /// 构造一个以原点为中心的正四面体，其中一个顶点位于(1,1,1)，其余顶点位于对称位置。
  /// </summary>
  /// <remarks>
  /// 此构造函数用于创建一个正四面体，它是一个具有四个等边三角形的多面体。
  /// 正四面体的一个顶点位于坐标(1,1,1)，其余三个顶点则位于与原点对称的位置，
  /// 确保了正四面体的对称性和中心位于原点。
  /// </remarks>
  static Manifold Tetrahedron();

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

  static Manifold Cube(vec3 size = vec3(1.0), bool center = false);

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
  static Manifold Cylinder( double height
                          , double radiusLow
                          , double radiusHigh = -1.0
                          , int circularSegments = 0
                          , bool center = false);

  /// <summary>
  /// 构造一个给定半径的测地线球体。
  /// </summary>
  /// <param name="radius">球体的半径。必须为正数。</param>
  /// <param name="circularSegments">沿球体直径的分段数。由于该球体是通过细化正八面体构造的，
  /// 因此此数字将始终向上舍入到最近的4的倍数。这意味着在所有三个轴平面上都有一个顶点圆。
  /// 默认值由静态类Defaults计算。</param>
  /// <remarks>
  /// 测地线球体是一种特殊的球体，其表面由沿着大圆的等距点（即测地线）连接而成。
  /// 通过细化正八面体，可以生成一个近似的测地线球体，其顶点数总是4的倍数。
  /// </remarks>
  /// <returns>构造的测地线球体对象（具体类型取决于实现）。</returns>
  static Manifold Sphere(double radius, int circularSegments = 0);

  /// <summary>
  /// 从输入的符号距离函数（SDF）构造水平集流形。
  /// 使用类似于行进立方体但更适合流形性的行进四面体算法。
  /// 方法采用体心立方网格，并尽可能将网格点吸附到表面上以避免短边的形成。
  /// </summary>
  /// <param name="sdf">符号距离函数，其函数签名为 `double Invoke(vec3 point)`，
  /// 返回给定点在三维空间中的符号距离。正值表示内部，负值表示外部。
  /// 该函数不需要是真正的距离函数，甚至也不需要连续。</param>
  /// <param name="bounds">定义网格范围的轴对齐边界框。</param>
  /// <param name="edgeLength">最终结果中三角形的近似最大边长。
  /// 这会影响网格间距，从而对性能产生强烈影响。</param>
  /// <param name="level">从SDF中提取表面的值；默认为零。
  /// 使用正值可以内缩网格，使用负值可以外扩网格。</param>
  /// <param name="tolerance">确保每个顶点与真实表面的距离不超过此值。
  /// 默认为-1，将返回基于两个最近网格点的插值交叉点。
  /// 小的正值将要求每个输出顶点进行更多的SDF评估。</param>
  /// <param name="canParallel">指示是否允许并行处理的标志。
  /// 在某些情况下，并行策略可能会违反语言运行时的假设，导致崩溃。
  /// 此参数允许绑定在编译时启用了MANIFOLD_PAR的情况下仍然使用LevelSet。</param>
  /// <remarks>
  /// 此方法主要用于从符号距离函数生成三维网格表示。
  /// </remarks>
  /// <returns>构造的水平集流形。</returns>
  static Manifold LevelSet(std::function<double(vec3)> sdf, Box bounds,double edgeLength, double level = 0,double tolerance = -1, bool canParallel = true);
  ///@}

  /// Returns the cross section of this object parallel to the X-Y plane at the
  /// specified Z height, defaulting to zero. Using a height equal to the bottom of
  /// the bounding box will return the bottom _faces, while using a height equal to
  /// the top of the bounding box will return empty.

  /// <summary>
  /// 返回此对象在指定Z高度（默认为零）处与X-Y平面平行的横截面。
  /// 如果使用的高度等于边界框的底部，则返回底部的面；
  /// 如果使用的高度等于边界框的顶部，则返回空（表示没有横截面）。
  /// </summary>
  /// <param name="height"></param>
  /// <returns></returns>
  Polygons  Slice(double height = 0) const;

  /// <summary>
  /// 返回表示该对象在X-Y平面上投影轮廓的多边形。
  /// 这些多边形通常会发生自相交，因此在使用它们之前，建议使用CrossSection的正填充规则
  /// 对它们进行处理，以获得合理的结果。
  /// </summary>
  /// <returns></returns>
  Polygons  Project() const;
  /// <summary>
  /// 通过沿Z轴拉伸一组非重叠多边形来构造一个流形。
  /// 请注意，如果扭转角度（twistDegrees）较大而分段数（nDivisions）较小，
  /// 可能会导致自相交。这里不进行此类检查，用户需要自行选择合适的参数。
  /// </summary>
  /// <param name="crossSection">要拉伸的一组非重叠多边形</param>
  /// <param name="height">拉伸的Z轴方向上的长度</param>
  /// <param name="nDivisions">形状垂直方向上插入的横截面额外副本的数量；与扭转角度(twistDegrees)结合使用时特别有用，可以避免插值伪影,默认为无额外副本</param>
  /// <param name="twistDegrees">顶部横截面相对于底部的扭转角度,中间的分段将线性插值此扭转</param>
  /// <param name="scaleTop">顶部在X和Y方向上的缩放比例（独立缩放）。
  /// 如果缩放比例为{0, 0}，则形成一个纯锥体，顶部只有一个顶点。
  /// 请注意，缩放是在扭转之后应用的。
  /// 默认为{1, 1}。</param>
  /// <returns></returns>
  static Manifold   Extrude(  const Polygons& crossSection
                            , double height
                            , int nDivisions = 0
                            , double twistDegrees = 0.0
                            , vec2 scaleTop = vec2(1.0));
  /// <summary>
  /// 通过围绕Y轴旋转横截面多边形集合，并将旋转后的形状设置为结果流形的Z轴，来构造一个流形。
  /// 如果多边形跨越Y轴，则仅使用X轴正侧的部分。
  /// 几何上有效的输入将产生几何上有效的输出。
  /// </summary>
  /// <param name="crossSection">要旋转的非重叠多边形集合。</param>
  /// <param name="circularSegments">沿直径的分段数。默认值由静态类Defaults计算。</param>
  /// <param name="revolveDegrees">旋转的度数。默认为360度。</param>
  /// <returns>构造的流形。</returns>
  static Manifold   Revolve(const Polygons& crossSection,int circularSegments = 0,double revolveDegrees = 360.0f);


  enum class Error {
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

  /** @name Information
   *  Details of the manifold
   */
  ///@{
  Error Status() const;
  bool IsEmpty() const;
  size_t NumVert() const;
  size_t NumEdge() const;
  size_t NumTri() const;
  size_t NumProp() const;
  size_t NumPropVert() const;
  Box BoundingBox() const;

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
  ///@}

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
  double MinGap(const Manifold& other, double searchLength) const;

  /** @name Mesh ID
   *  Details of the manifold's relation to its input meshes, for the purposes
   * of reapplying mesh properties.
   */
  ///@{
  int       OriginalID() const;
  Manifold  AsOriginal() const;
  static uint32_t ReserveIDs(uint32_t);
  ///@}

  /** @name Transformations
   */
  ///@{
  Manifold Translate(vec3) const;
  Manifold Scale(vec3) const;
  Manifold Rotate(double xDegrees, double yDegrees = 0.0,
                  double zDegrees = 0.0) const;
  Manifold Mirror(vec3) const;
  Manifold Transform(const mat3x4&) const;
  Manifold Warp(std::function<void(vec3&)>) const;
  Manifold WarpBatch(std::function<void(TArrayView<vec3>)>) const;
  Manifold SetTolerance(double) const;
  ///@}

  /** @name Boolean
   *  Combine two manifolds
   */
  ///@{
  Manifold Boolean(const Manifold& second, OpType op) const;
  static Manifold BatchBoolean(const std::vector<Manifold>& manifolds,
                               OpType op);
  // Boolean operation shorthand
  Manifold operator+(const Manifold&) const;  // Add (Union)
  Manifold& operator+=(const Manifold&);
  Manifold operator-(const Manifold&) const;  // Subtract (Difference)
  Manifold& operator-=(const Manifold&);
  Manifold operator^(const Manifold&) const;  // Intersect
  Manifold& operator^=(const Manifold&);
  std::pair<Manifold, Manifold> Split(const Manifold&) const;
  std::pair<Manifold, Manifold> SplitByPlane(vec3 normal,double originOffset) const;


  Manifold TrimByPlane(vec3 normal, double originOffset) const;
  ///@}

  /** @name Properties
   * Create and modify vertex properties.
   */
  ///@{
  Manifold SetProperties(int numProp,std::function<void(double*, vec3, const double*)> propFunc) const;
  Manifold CalculateCurvature(int gaussianIdx, int meanIdx) const;
  Manifold CalculateNormals(int normalIdx, double minSharpAngle = 60) const;
  ///@}

  /** @name Smoothing
   * Smooth meshes by calculating tangent vectors and refining to a higher
   * triangle count.
   */
  ///@{
  Manifold Refine(int) const;
  Manifold RefineToLength(double) const;
  Manifold RefineToTolerance(double) const;
  Manifold SmoothByNormals(int normalIdx) const;
  Manifold SmoothOut(double minSharpAngle = 60, double minSmoothness = 0) const;
  static Manifold Smooth(const MeshGL&,
                         const std::vector<Smoothness>& sharpenedEdges = {});
  static Manifold Smooth(const MeshGL64&,
                         const std::vector<Smoothness>& sharpenedEdges = {});
  ///@}

  /** @name Convex Hull
   */

  Manifold Hull() const;
  static Manifold Hull(const std::vector<Manifold>& manifolds);
  static Manifold Hull(const std::vector<vec3>& pts);


  /** @name Testing Hooks
   *  These are just for internal testing.
   */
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
  size_t NumOverlaps(const Manifold& second) const;
  /// <summary>
  /// 
  /// </summary>
  /// <returns></returns>
  double GetEpsilon() const;

  struct Impl;

#ifdef MANIFOLD_EXPORT
  static Manifold ImportMeshGL64(std::istream& stream);
#endif

 private:
  Manifold(std::shared_ptr<CsgNode> pNode_);
  Manifold(std::shared_ptr<Impl> pImpl_);
  static Manifold Invalid();
  mutable std::shared_ptr<CsgNode> pNode_;

  CsgLeafNode& GetCsgLeafNode() const;
};
/** @} */

} 
