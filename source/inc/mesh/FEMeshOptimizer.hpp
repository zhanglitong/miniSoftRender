#pragma     once

#include    "../node/FENode.hpp"

namespace   FE
{
    /// <summary>
    /// 两个 mesh 可重合的关系类型(按自由度递增)
    /// </summary>
    enum    MeshMatchType
    {
        MM_NONE         =   0,      // 无法重合
        MM_TRANSLATE    =   1,      // 仅平移
        MM_SCALE        =   2,      // 平移 + 均匀缩放
        MM_ROTATE       =   3,      // 平移 + 旋转
        MM_SIMILARITY   =   4,      // 平移 + 旋转 + 均匀缩放
    };

    /// <summary>
    /// Mesh 去重统计
    /// </summary>
    struct  FE_API  MeshDedupStats
    {
        /// <summary>
        /// 扫描的节点数量
        /// </summary>
        uint32      _nodes              =   0;
        /// <summary>
        /// 带 mesh 的节点引用数量
        /// </summary>
        uint32      _meshRefs           =   0;
        /// <summary>
        /// 去重后剩余的唯一 mesh 数量
        /// </summary>
        uint32      _uniqueMeshes       =   0;
        /// <summary>
        /// 被替换为共享 mesh 的节点引用数量(含严格匹配和变换匹配)
        /// </summary>
        uint32      _mergedRefs         =   0;
        /// <summary>
        /// 平移匹配合并数量
        /// </summary>
        uint32      _translatedMerged   =   0;
        /// <summary>
        /// 缩放匹配合并数量
        /// </summary>
        uint32      _scaledMerged       =   0;
        /// <summary>
        /// 旋转匹配合并数量
        /// </summary>
        uint32      _rotatedMerged      =   0;
        /// <summary>
        /// 相似变换匹配合并数量
        /// </summary>
        uint32      _similarityMerged   =   0;
        /// <summary>
        /// 变换匹配尝试过但残差超容差而拒绝的数量
        /// </summary>
        uint32      _matchRejected      =   0;
        /// <summary>
        /// 因蒙皮/骨骼属性/LOD/参数化几何/动画而跳过合并的引用数量
        /// </summary>
        uint32      _skipped            =   0;
        /// <summary>
        /// 去重前所有节点引用占用的顶点+索引字节
        /// </summary>
        uint64      _bytesBefore        =   0;
        /// <summary>
        /// 去重后节省的字节
        /// </summary>
        uint64      _bytesSaved         =   0;
        /// <summary>
        /// 变换匹配中所有成功匹配的最大残差(相对包围盒对角线)
        /// </summary>
        real        _maxResidual        =   0.0f;
    };

    /// <summary>
    /// Mesh 去重选项
    /// </summary>
    struct  FE_API  MeshDedupOption
    {
        /// <summary>
        /// 是否启用"平移/缩放/旋转后重合"的变换匹配(默认关闭,只做字节严格去重)
        /// </summary>
        bool        _matchTransform    =   false;
        /// <summary>
        /// 允许尝试的最高匹配类型;默认 MM_SIMILARITY
        /// </summary>
        MeshMatchType   _maxMatchType  =   MM_SIMILARITY;
        /// <summary>
        /// 匹配残差容差:残差 RMS / 包围盒对角线
        /// </summary>
        real        _tolerance          =   1e-4f;
        /// <summary>
        /// 参与变换匹配的最小顶点数
        /// </summary>
        uint32      _minVertices        =   3;
        /// <summary>
        /// 均匀缩放允许范围下限
        /// </summary>
        real        _minScale           =   0.01f;
        /// <summary>
        /// 均匀缩放允许范围上限
        /// </summary>
        real        _maxScale           =   100.0f;
    };

    /// <summary>
    /// 场景 Mesh 去重:把内容完全相同的 FEMesh 合并为同一个对象,
    /// 节点各自保留自己的变换,渲染工厂因此只上传一份顶点/索引数据。
    /// 必须在节点提交给渲染工厂(dispatchNodesToSystem)之前调用。
    /// 蒙皮节点引用的网格、带骨骼属性的网格、带 LOD 的网格以及绑定参数化几何的
    /// 网格不参与合并,保证行为不变。
    /// 开启 _matchTransform 后还会识别"顶点已被烘焙变换"的副本:
    /// 平移 / 缩放 / 旋转 / 相似变换可重合时共享同一 mesh,并把补偿矩阵乘回节点变换。
    /// </summary>
    class   FE_API  FEMeshOptimizer
    {
    public:
        /// <summary>
        /// 对多个根节点递归去重(只做字节严格去重)
        /// </summary>
        /// <param name="roots">根节点列表</param>
        /// <param name="logToConsole">是否输出统计日志</param>
        /// <returns>去重统计结果</returns>
        static  MeshDedupStats  dedup(Nodes& roots,bool logToConsole = true);
        /// <summary>
        /// 对单个根节点递归去重(只做字节严格去重)
        /// </summary>
        /// <param name="root">根节点</param>
        /// <param name="logToConsole">是否输出统计日志</param>
        /// <returns>去重统计结果</returns>
        static  MeshDedupStats  dedup(Node& root,bool logToConsole = true);
        /// <summary>
        /// 对多个根节点递归去重(可开启变换匹配)
        /// </summary>
        /// <param name="roots">根节点列表</param>
        /// <param name="option">去重选项</param>
        /// <param name="logToConsole">是否输出统计日志</param>
        /// <returns>去重统计结果</returns>
        static  MeshDedupStats  dedup(Nodes& roots,const MeshDedupOption& option,bool logToConsole = true);
        /// <summary>
        /// 对单个根节点递归去重(可开启变换匹配)
        /// </summary>
        /// <param name="root">根节点</param>
        /// <param name="option">去重选项</param>
        /// <param name="logToConsole">是否输出统计日志</param>
        /// <returns>去重统计结果</returns>
        static  MeshDedupStats  dedup(Node& root,const MeshDedupOption& option,bool logToConsole = true);
    };
}
