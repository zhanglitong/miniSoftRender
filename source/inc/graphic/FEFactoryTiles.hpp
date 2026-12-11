#pragma     once

#include    "FEFactoryRender.hpp"

namespace   FE
{
    /// <summary>
    /// 3D Tiles 倾斜摄影逐瓦片网格工厂。
    /// 每个节点(带 mesh)同时持有自己的顶点/索引缓冲与只含 1 个实例的实例缓冲,
    /// 渲染时逐节点绑定并独立绘制一次,瓦片增删只影响该瓦片自身的缓冲,不做全量交错重建。
    /// 顶点布局按"节点所属材质组"的管线声明构建,避免点云工厂只能用首组材质管线布局的问题。
    /// 与基类工厂的区别:不使用组级共享实例缓冲、不构建包围球/间接命令,
    /// 因此新增/卸载一个瓦片的 CPU 开销只与瓦片自身节点数相关。
    /// </summary>
    class   FE_API  FEFactoryTiles :public FEFactoryRender
    {
    public:
        /// <summary>
        /// 单个 mesh 的 GPU 资源
        /// </summary>
        struct  GpuMesh
        {
            /// <summary>
            /// 顶点绑定(按所属材质组管线 binding 交错后的独立缓冲)
            /// </summary>
            VBinds  _vbinds;
            /// <summary>
            /// 索引缓冲(非索引绘制为 nullptr)
            /// </summary>
            IBO     _ibo;
        };
        using   GpuMeshs    =   std::unordered_map<Mesh,GpuMesh>;
        /// <summary>
        /// 单个节点的实例数据缓冲:每条实例绑定一条独立 VBO,只含 1 个实例
        /// </summary>
        struct  GpuNode
        {
            /// <summary>
            /// 实例缓冲(与所属材质组管线的实例 binding 一一对应)
            /// </summary>
            VBinds  _vbinds;
            /// <summary>
            /// 稳定实例编号(拾取反馈用,创建后不再变化)
            /// </summary>
            uint32  _instId =   0;
        };
        using   GpuNodes    =   std::unordered_map<const FENode*,GpuNode>;
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFactoryTiles(FEContext& ctx);
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEFactoryTiles();
    public:
        /// <summary>
        /// 每帧更新网格/实例缓冲缓存
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        virtual void    update(CMDPtr cmd) override;
        /// <summary>
        /// 每帧逐瓦片独立绘制
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        /// <param name="pass">渲染通道信息</param>
        virtual void    render(CMDPtr cmd,const FERenderPassInfo& pass = FERenderPassInfo()) override;
    protected:
        /// <summary>
        /// 销毁时释放全部网格/实例资源
        /// </summary>
        virtual void    onDestroy() override;
        /// <summary>
        /// 按当前组内节点同步 mesh 缓冲缓存:新增 mesh 建缓冲,不再被引用的释放。
        /// 顶点布局取自"该 mesh 所属节点所在材质组"的管线声明。
        /// </summary>
        void            syncMeshes();
        /// <summary>
        /// 同步每节点实例缓冲:为新增节点建立缓冲,释放已移除节点的缓冲。
        /// 只处理本帧发生增删的节点,不重建其他瓦片的缓冲。
        /// </summary>
        void            syncNodes();
        /// <summary>
        /// 建立单个节点的实例缓冲(只含 1 个实例)
        /// </summary>
        /// <param name="gpu">节点 GPU 资源</param>
        /// <param name="node">节点</param>
        /// <param name="mat">节点所属材质组的材质</param>
        /// <returns>是否创建成功</returns>
        bool            createNodeInstance(GpuNode& gpu,Node node,Material mat);
        /// <summary>
        /// 重写单个节点实例缓冲中发生变化的属性(只拷贝该节点自己的 1 个实例)
        /// </summary>
        /// <param name="gpu">节点 GPU 资源</param>
        /// <param name="node">节点</param>
        /// <param name="mat">节点所属材质组的材质</param>
        /// <param name="slots">本次变化的实例属性槽位</param>
        void            updateNodeInstance(GpuNode& gpu,Node node,Material mat,uint slots);
    protected:
        /// <summary>
        /// 每 mesh 独立的顶点/索引缓冲
        /// </summary>
        GpuMeshs        _meshes;
        /// <summary>
        /// 每节点独立的实例缓冲(1 个实例)
        /// </summary>
        GpuNodes        _nodes;
        /// <summary>
        /// 下一个可用实例编号
        /// </summary>
        uint32          _nextInstId =   0;
    };
}
