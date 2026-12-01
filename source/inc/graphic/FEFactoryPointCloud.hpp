#pragma     once

#include    "FEFactoryRender.hpp"

namespace   FE
{
    /// <summary>
    /// 逐节点网格工厂:每个节点(带 mesh)持有自己的顶点/索引缓冲,渲染时逐节点
    /// 绑定并绘制一次,不做"全量交错重建"。
    ///
    /// 适用场景(点云 LOD 等):节点几何互不相同、运行期频繁增删。
    /// 基类工厂把组内所有 mesh 打进一份大 VBO,任何增删都要整体重算并重传;
    /// 本工厂把顶点数据按 mesh 缓存,增删只影响该 mesh 自身的缓冲,O(1)。
    /// 代价是绘制次数从"每组 1 次间接绘制"变为"每节点 1 次",
    /// 因此关闭 GPU 裁剪(裁剪命令与逐节点绑定无法对应)。
    /// </summary>
    class   FE_API  FEFactoryPointCloud :public FEFactoryRender
    {
    public:
        /// <summary>
        /// 单个 mesh 的 GPU 资源
        /// </summary>
        struct  GpuMesh
        {
            /// <summary>
            /// 顶点绑定(按管线 binding 交错后的独立缓冲)
            /// </summary>
            VBinds  _vbinds;
            /// <summary>
            /// 索引缓冲(非索引绘制为 nullptr)
            /// </summary>
            IBO     _ibo;
        };
        using   GpuMeshs    =   std::unordered_map<Mesh,GpuMesh>;
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFactoryPointCloud(FEContext& ctx);
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEFactoryPointCloud();
    public:
        /// <summary>
        /// 每帧更新网格缓冲缓存
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        virtual void    update(CMDPtr cmd) override;
        /// <summary>
        /// 每帧逐节点绘制
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        /// <param name="pass">渲染通道信息</param>
        virtual void    render(CMDPtr cmd,const FERenderPassInfo& pass = FERenderPassInfo()) override;
    protected:
        /// <summary>
        /// 销毁时释放全部网格资源
        /// </summary>
        virtual void    onDestroy() override;
        /// <summary>
        /// 按当前组内节点同步 mesh 缓冲缓存:新增 mesh 建缓冲,不再被引用的释放
        /// </summary>
        void            syncMeshes();
    protected:
        /// <summary>
        /// 每 mesh 独立的顶点/索引缓冲
        /// </summary>
        GpuMeshs        _meshes;
        /// <summary>
        /// 每组起始实例号:实例按 _groupNode 顺序连续编号,预先算好后
        /// 按队列段重排绘制顺序也不会取错实例
        /// </summary>
        std::vector<uint32> _groupInstBase;
    };
}
