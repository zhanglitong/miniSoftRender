#pragma     once

#include    <string>
#include    <unordered_map>
#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/mesh/FEMeshOptimizer.hpp"

namespace   FE
{
    /// <summary>
    /// 模型优化选项
    /// </summary>
    struct  OptimizeOption
    {
        /// <summary>是否执行参数化(非参数网格升级为参数化几何)</summary>
        bool        _param          =   true;
        /// <summary>是否执行网格去重</summary>
        bool        _dedup          =   true;
        /// <summary>
        /// 是否递归删除没有有效 Mesh 的空叶子节点及其空父链;
        /// 判定只依据有效 Mesh 与子节点,组件不单独阻止删除
        /// </summary>
        bool        _removeEmptyLeaves  =   true;
        /// <summary>去重时是否识别顶点已烘焙平移/缩放/旋转的副本</summary>
        bool        _dedupTransform =   false;
        /// <summary>参数化等价判定容差(相对包围盒对角线)</summary>
        real        _tolerance      =   1e-4;
        /// <summary>只统计不写文件</summary>
        bool        _dryRun         =   false;
        /// <summary>启用的参数化类型名;为空表示全部启用</summary>
        Strings     _types;
    };

    /// <summary>
    /// 模型优化统计
    /// </summary>
    struct  OptimizeStats
    {
        /// <summary>优化前节点数量</summary>
        uint32                              _nodes          =   0;
        /// <summary>
        /// 优化后剩余节点数量
        /// </summary>
        uint32                              _nodesAfter     =   0;
        /// <summary>
        /// 空叶子清理删除的节点数量(含级联变空的父节点)
        /// </summary>
        uint32                              _emptyNodesRemoved  =   0;
        /// <summary>
        /// 清理过程中从被删除节点上解除的 Mesh 引用数量
        /// </summary>
        uint32                              _removedMeshRefs    =   0;
        /// <summary>
        /// 因节点及空父链被删除而不再被场景引用的唯一 Mesh 数量
        /// </summary>
        uint32                              _removedMeshes      =   0;
        /// <summary>
        /// 优化前唯一网格数量
        /// </summary>
        uint32                              _meshes         =   0;
        /// <summary>
        /// 优化后场景仍引用的唯一网格数量
        /// </summary>
        uint32                              _meshesAfter    =   0;
        /// <summary>唯一几何体数量</summary>
        uint32                              _geometries     =   0;
        /// <summary>参与参数化判定的网格数量</summary>
        uint32                              _paramCandidates=   0;
        /// <summary>成功参数化的网格数量</summary>
        uint32                              _paramConverted =   0;
        /// <summary>参数化失败或跳过的网格数量</summary>
        uint32                              _paramSkipped   =   0;
        /// <summary>按几何类型统计的参数化成功数量</summary>
        std::unordered_map<std::string,uint32>  _paramByType;
        /// <summary>参数化网格合并数量</summary>
        uint32                              _paramMeshMerged=   0;
        /// <summary>参数化几何对象共享数量</summary>
        uint32                              _geometryShared =   0;
        /// <summary>网格去重统计</summary>
        MeshDedupStats                      _dedup;
        /// <summary>材质去重后唯一材质数量</summary>
        uint32                              _materials      =   0;
        /// <summary>材质内容去重合并数量</summary>
        uint32                              _materialMerged =   0;
        /// <summary>纹理去重后唯一纹理数量</summary>
        uint32                              _textures       =   0;
        /// <summary>纹理内容去重合并数量</summary>
        uint32                              _textureMerged  =   0;
    };

    /// <summary>
    /// fepj 模型优化器:读取后的场景对象做参数化与网格去重,原地修改后由调用方回写
    /// </summary>
    class   FEModelOptimizer
    {
    public:
        /// <summary>
        /// 执行优化
        /// </summary>
        /// <param name="roots">fepj 入口对象列表(通常为根节点)</param>
        /// <param name="option">优化选项</param>
        /// <returns>优化统计结果</returns>
        static  OptimizeStats   optimize(Objects& roots,const OptimizeOption& option);
    };
}
