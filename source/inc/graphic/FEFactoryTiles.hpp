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
            /// <summary>
            /// 创建时所属材质(决定顶点布局,复用时校验)
            /// </summary>
            Material    _mat    =   nullptr;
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
            /// <summary>
            /// 所属材质(决定实例绑定布局,复用时校验)
            /// </summary>
            Material    _mat    =   nullptr;
        };
        using   GpuNodes    =   std::unordered_map<const FENode*,GpuNode>;
        /// <summary>
        /// 已卸载但暂不销毁的 mesh GPU 资源,按 mesh 复用
        /// </summary>
        using   GpuMeshPool =   std::unordered_map<Mesh,GpuMesh>;
        /// <summary>
        /// 已卸载但暂不销毁的节点实例缓冲,按节点地址复用
        /// </summary>
        using   GpuNodePool =   std::unordered_map<const FENode*,GpuNode>;
        /// <summary>
        /// 一次待提交的实例数据拷贝:共享暂存缓冲中的一段 → 某个节点的实例缓冲
        /// </summary>
        struct  StageCopy
        {
            /// <summary>
            /// 目标实例缓冲
            /// </summary>
            VBO     _dst    =   nullptr;
            /// <summary>
            /// 源偏移(共享暂存缓冲内)
            /// </summary>
            uint64  _src    =   0;
            /// <summary>
            /// 拷贝字节数
            /// </summary>
            uint64  _bytes  =   0;
        };
        using   StageCopys  =   std::vector<StageCopy>;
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
        /// <summary>
        /// 在共享暂存缓冲中预留一段连续区间(容量不足时扩容,扩容前先提交已排布的拷贝)
        /// </summary>
        /// <param name="bytes">需要的字节数</param>
        /// <param name="offset">输出:区间起始偏移(16 字节对齐)</param>
        /// <returns>是否预留成功</returns>
        bool            stageReserve(uint64 bytes,uint64& offset);
        /// <summary>
        /// 提交本帧累积的实例数据拷贝,并释放暂存缓冲的排布区间
        /// </summary>
        void            flushStage();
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
        /// <summary>
        /// 卸载暂存的 mesh GPU 资源:命中即复用,避免"卸载-重挂"时整块重建顶点/索引缓冲
        /// </summary>
        GpuMeshPool     _meshPool;
        /// <summary>
        /// 卸载暂存的节点实例缓冲:命中即复用,避免每帧为同一瓦片重建实例 VBO
        /// </summary>
        GpuNodePool     _nodePool;
        /// <summary>
        /// 实例数据共享暂存缓冲:所有节点共用一块,按需扩容,避免每次更新都新建 VBO
        /// </summary>
        VBO             _instStage      =   nullptr;
        /// <summary>
        /// 共享暂存缓冲中已排布的字节数
        /// </summary>
        uint64          _stageOffset    =   0;
        /// <summary>
        /// 本帧累积的实例数据拷贝,帧末一次性提交
        /// </summary>
        StageCopys      _stageCopys;
        /// <summary>
        /// 暂存池容量上限(条目数),超出后整体释放,避免显存无限增长
        /// </summary>
        static  constexpr   size_t  kMaxMeshPool   =   128;
        static  constexpr   size_t  kMaxNodePool   =   1024;
    };
}
