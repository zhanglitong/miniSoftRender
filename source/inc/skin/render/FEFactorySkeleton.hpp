#pragma     once

#include    <unordered_map>

#include    "../../graphic/FEFactoryRender.hpp"
#include    "../asset/FESkin.hpp"

namespace   FE
{
    /// <summary>
    /// 蒙皮 mesh 渲染工厂:按 MeshKey 承接带 FESkin 节点的渲染,并按骨骼模板登记实例。
    ///
    /// 背景:带 FESkin 组件的 mesh 节点原先与普通 mesh 同走 FEFactoryRender,
    /// 渲染路径上无法区分"蒙皮实例",无法按骨骼模板做批量处理。
    /// 本特化工厂在承接相同 MeshKey 渲染的同时,额外维护:
    ///   - 骨骼模板表:同拓扑(关节数 + inverseBind + 朝向)的克隆实例归入同一模板段;
    ///   - 实例 -> 模板映射:为后续按模板批量采集关节矩阵、单段上传铺路。
    ///
    /// 渲染本身完全复用基类机制(实例缓冲 / 材质槽 / 间接命令 / 裁剪),
    /// 对外表现与基类工厂一致;图元归属、增删节点语义与基类一致,
    /// 移除节点时同步摘除实例的模板登记。
    /// 约束:不修改 FENode、FEMesh。
    /// </summary>
    class   FE_API  FEFactorySkeleton :public FEFactoryRender
    {
    public:
        /// <summary>
        /// 骨骼模板:同一 Soldier 模型的所有克隆实例共享一份。
        /// 指纹由"骨骼数量 + inverseBind 表 + 朝向修正"导出,同一拓扑必然同指纹。
        /// </summary>
        struct  SkinTemplate
        {
            /// <summary>
            /// 模板指纹(骨骼拓扑哈希)
            /// </summary>
            uint64      _templateKey    =   0;
            /// <summary>
            /// 该模板的关节数量(所有实例一致)
            /// </summary>
            uint16      _jointCount     =   0;
            /// <summary>
            /// 已登记到本模板的实例数
            /// </summary>
            uint32      _instanceCount  =   0;
        };
        /// <summary>
        /// 骨骼模板数组(按 _templateKey 升序)
        /// </summary>
        using   SkinTemplates   =   std::vector<SkinTemplate>;
    public:
        /// <summary>
        /// 构造蒙皮渲染工厂
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFactorySkeleton(FEContext& ctx);
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEFactorySkeleton();
    public:
        /// <summary>
        /// 按骨骼数据计算模板指纹:同拓扑(关节数 + inverseBind 内容 + 朝向)得同指纹。
        /// 静态工具,供分发阶段在创建工厂前判定模板归属。
        /// </summary>
        /// <param name="data">共享骨骼数据</param>
        /// <returns>模板指纹;data 为空时返回 0</returns>
        static  uint64      computeTemplateKey(const SkeletonPtr& data);
        /// <summary>
        /// 登记一个蒙皮实例:按模板指纹归并到对应模板段,并记录实例->模板映射。
        /// 节点本身仍经基类 addNodesFlat 入材质槽(instance 世界变换走基类机制),
        /// 这里只追加模板归属与计数。
        /// </summary>
        /// <param name="node">蒙皮 mesh 节点</param>
        /// <param name="skin">节点上的蒙皮组件(用于取骨骼数据)</param>
        /// <returns>该实例归属的模板下标;失败返回 SIZE_MAX</returns>
        size_t              registerInstance(Node node,Skin skin);
        /// <summary>
        /// 当前工厂内的模板列表(只读,供诊断/测试读取)
        /// </summary>
        /// <returns>模板列表常量引用</returns>
        const   SkinTemplates&  templates() const
        {
            return  _templates;
        }
        /// <summary>
        /// 工厂内已登记的蒙皮实例总数
        /// </summary>
        /// <returns>实例总数</returns>
        uint32              instanceCount() const;
    protected:
        /// <summary>
        /// 销毁时释放模板表
        /// </summary>
        virtual void    onDestroy() override;
        /// <summary>
        /// 批量移除节点后同步摘除实例的模板登记并回退模板计数
        /// </summary>
        /// <param name="nodes">待移除节点列表(已按材质排序)</param>
        /// <returns>实际移除的节点数量</returns>
        virtual size_t  removeNodesSorted(const Nodes& nodes) override;
        /// <summary>
        /// 按指纹查找已有模板下标,不存在则新建并返回其下标
        /// </summary>
        /// <param name="tplKey">模板指纹</param>
        /// <param name="jointCount">关节数量(新建时写入)</param>
        /// <returns>模板下标</returns>
        size_t              findOrCreateTemplate(uint64 tplKey,uint16 jointCount);
    protected:
        /// <summary>
        /// 实例节点指针到模板下标的映射表
        /// </summary>
        using   InstanceTemplateMap =   std::unordered_map<const FENode*,size_t>;
    protected:
        /// <summary>
        /// 模板表:按 _templateKey 有序,二分查找
        /// </summary>
        SkinTemplates       _templates;
        /// <summary>
        /// 实例节点 -> 模板下标的映射(供后续批量采集反查)
        /// </summary>
        InstanceTemplateMap _instanceToTemplate;
    };
    /// <summary>
    /// 蒙皮渲染工厂共享指针别名
    /// </summary>
    using   FactorySkeleton   =   SharedPtr<FEFactorySkeleton>;
}
