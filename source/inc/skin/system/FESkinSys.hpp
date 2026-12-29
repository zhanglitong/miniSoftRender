#pragma     once
#include    <algorithm>
#include    <functional>
#include    <memory>
#include    <unordered_map>
#include    <vector>
#include    "../../FEComponentSys.hpp"
#include    "../../graphic/FEScene.h"
#include    "../../graphic/FEShaderDefine.h"
#include    "../../node/FENode.hpp"
#include    "../asset/FESkin.hpp"
#include    "../runtime/FESkeletonInstance.hpp"
#include    "../runtime/FESkinPalette.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FESkinSys, "{8F2C4A61-3B7D-4E52-9C6A-1D5E7B9A0C43}");
    /// <summary>
    /// 骨骼动画系统(对应参考实现的 SkinningManager):管理挂在节点上的 FESkin 组件,
    /// 每帧在动画/约束之后、渲染工厂更新之前完成蒙皮。
    /// 组件由场景在节点入场景时通过 dispatchToSystem 自动登记(FEAnimation 同一套机制),
    /// 系统不再每帧遍历整棵节点树。
    /// 唯一执行路径为两级 GPU compute:共享 palette 每骨骼每帧合成一次并上传,
    /// 各节点再把 inverse(meshGlobal) 应用到自己的输出缓冲,不支持 compute 则跳过。
    /// 关节姿态变化通过节点树 eventsChangedNode 被动通知,本系统只把命中的
    /// FESkeleton 标脏,不再每帧轮询关节的 FLAG_PROP_TRANS/SCALE/ROT;
    /// 实际采集与派发仍在 UO_Skin 阶段(动画、约束之后)统一执行,
    /// 保证读到的是约束求解后的最终关节世界矩阵。
    /// 本系统负责事件标脏、按数据去重维护关节索引与运行期输入(palette / 关节快照),
    /// 以及共享 compute 命令缓冲的创建与帧末提交。
    /// </summary>
    class   FE_API  FESkinSys   :public FEComponentSys ,public FESkinNotify
    {
        IMPLEMENT_CLASS_REFLECT(FESkinSys)
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FESkinSys(FEContext& ctx);
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源骨骼动画系统</param>
        FESkinSys(const FESkinSys& other);
        /// <summary>
        /// 析构:断开组件对系统的反向引用,避免系统销毁后组件仍回调
        /// </summary>
        virtual ~FESkinSys();
        /// <summary>
        /// 登记一个蒙皮组件
        /// </summary>
        /// <param name="com">待登记的组件</param>
        /// <returns>1 表示登记成功,0 表示无效或已存在</returns>
        virtual size_t  addObject(Component com) override;
        /// <summary>
        /// 共享骨骼数据变更回调(FESkinNotify):重挂运行期输入并恢复登记项有序
        /// </summary>
        /// <param name="skin">发生变更的组件</param>
        /// <param name="oldData">变更前的数据指针(只用于定位,不得解引用)</param>
        virtual void    onDataChanged(FESkin& skin,const FESkeleton* oldData) override;
        /// <summary>
        /// 批量登记蒙皮组件
        /// </summary>
        /// <param name="coms">待登记的组件列表</param>
        /// <returns>返回实际登记的数量</returns>
        virtual size_t  addObjects(const Components& coms) override;
        /// <summary>
        /// 摘除一个蒙皮组件
        /// </summary>
        /// <param name="com">待摘除的组件</param>
        /// <returns>1 表示摘除成功,0 表示无效或未登记</returns>
        virtual size_t  removeObject(Component com) override;
        /// <summary>
        /// 批量摘除蒙皮组件
        /// </summary>
        /// <param name="coms">待摘除的组件列表</param>
        /// <returns>返回实际摘除的数量</returns>
        virtual size_t  removeObjects(const Components& coms) override;
        /// <summary>
        /// 每帧蒙皮:按共享骨骼数据去重刷新骨骼索引、采集关节输入并合成上传 palette,
        /// 再逐个组件执行第二级 compute;所有皮肤共用同一个 compute 命令缓冲,帧末统一提交
        /// </summary>
        /// <param name="tmDelta">帧时间增量(秒),未使用</param>
        virtual void    update(const real& tmDelta) override;
        /// <summary>
        /// 清空所有已登记的蒙皮组件与运行期输入
        /// </summary>
        virtual void    clear() override;
    protected:
        /// <summary>
        /// 登记项:蒙皮组件 + 其共享骨骼数据 + 该数据的关节快照与 palette。
        /// 同一份骨骼数据的多个登记项指向同一个运行期对象。
        /// </summary>
        struct  Entry
        {
            /// <summary>
            /// 蒙皮组件(节点宿主由组件自身记录)
            /// </summary>
            Skin            _skin;
            /// <summary>
            /// 组件当前的共享骨骼数据(数据被替换时重挂)
            /// </summary>
            SkeletonPtr     _data;
            /// <summary>
            /// 该骨骼数据的运行期关节快照(同数据多项共用)
            /// </summary>
            SkeletonInstancePtr     _instance;
            /// <summary>
            /// 该骨骼数据的共享 palette(同数据多项共用)
            /// </summary>
            SkinPalettePtr          _palette;
        };
        /// <summary>
        /// 蒙皮登记项数组
        /// </summary>
        using   Entries     =   std::vector<Entry>;
        /// <summary>
        /// 按共享数据指针定位登记项:登记项始终按 _data 升序排列,
        /// 因此注册期用二分查找代替线性扫描
        /// </summary>
        /// <param name="data">目标共享骨骼数据指针(可为空,空指针排在最前)</param>
        /// <returns>第一个不小于 data 的登记项迭代器</returns>
        Entries::iterator   lowerBound(const FESkeleton* data);
        /// <summary>
        /// 按共享数据指针有序插入登记项,维持二分查找前提
        /// </summary>
        /// <param name="entry">待插入的登记项(已挂接数据与运行期输入)</param>
        void    insertEntry(Entry&& entry);
        /// <summary>
        /// 挂接登记项的共享骨骼数据,并复用已有同类数据的关节快照与 palette:
        /// 同一份骨骼数据只保留一份关节世界矩阵与一块 palette 缓冲。
        /// 入口条目只允许是数组之外的项(新登记或已摘出待重插的重挂项)。
        /// </summary>
        /// <param name="entry">待挂接的登记项</param>
        void    bindData(Entry& entry);
        /// <summary>
        /// 节点树属性变更回调(FENodeTree::eventsChangedNode):
        /// 动画/约束/编辑器写入关节变换后,由各自的 updateObjectList 统一 fireChanged,
        /// 事件递归传到每个后代关节,因此只需按关节指针命中索引并标脏对应 FESkeleton。
        /// subtree=true 时只收到一次根事件,本类迭代遍历子树完成同样的关节标脏,
        /// 避免大场景下逐节点重复分发;节点 ModifyValue 由场景在帧末统一清除,本类只消费不清除;
        /// 此处也只标脏不采集——约束系统可能尚未执行,最终姿态由 UO_Skin 阶段采集。
        /// </summary>
        /// <param name="node">发生属性变更的节点</param>
        /// <param name="source">变更发起者(组件系统/编辑器),当前不区分来源</param>
        /// <param name="subtree">是否为整棵子树的批量变更</param>
        void    onNodeChanged(FENode* node,const void* source,bool subtree);
        /// <summary>
        /// 按骨骼数据修订号刷新关节索引:骨骼集合经 setBones 变更时重建,
        /// 其余情况直接命中缓存,不扫描关节数组
        /// </summary>
        /// <param name="data">共享骨骼数据</param>
        void    refreshDataIndex(const FESkeleton& data);
        /// <summary>
        /// 摘除某份骨骼数据的全部关节索引项(最后一个使用者移除时调用)
        /// </summary>
        /// <param name="data">共享骨骼数据</param>
        void    removeDataIndex(const FESkeleton& data);
        /// <summary>
        /// 组件更换共享骨骼数据后立即重挂运行期输入,并恢复登记项按数据指针有序。
        /// 由组件的数据变更通知触发,因此不存在"缓存数据滞后于组件"的窗口
        /// </summary>
        /// <param name="skin">更换了骨骼数据的组件</param>
        /// <param name="oldData">更换前的数据指针(二分查找键,不解引用)</param>
        void    rebindData(FESkin& skin,const FESkeleton* oldData);
    protected:
        /// <summary>
        /// 引用同一关节节点的骨骼数据列表(同一关节可能被多份骨骼数据共享)
        /// </summary>
        using   SkeletonPtrs    =   std::vector<FESkeleton*>;
        /// <summary>
        /// 关节节点到骨骼数据的索引表:事件回调按命中关节直接定位数据
        /// </summary>
        using   JointIndexMap   =   std::unordered_map<const FENode*,SkeletonPtrs>;
        /// <summary>
        /// 骨骼数据到其索引修订号的映射表:用于 setBones 后重建索引
        /// </summary>
        using   IndexedRevMap   =   std::unordered_map<const FESkeleton*,uint64>;
        /// <summary>
        /// 登记的蒙皮组件及其共享数据(由场景分发,节点移除时摘除)。
        /// 始终按 _data 指针升序:注册期二分查找共享运行期输入,
        /// 组件换数据时经变更通知即时重挂并重插,始终维持有序
        /// </summary>
        Entries                 _entries;
        /// <summary>
        /// 关节节点到共享骨骼数据的索引:事件回调按命中关节标脏,不逐个扫描骨骼数组
        /// </summary>
        JointIndexMap           _jointIndex;
        /// <summary>
        /// 各骨骼数据建立索引时的修订号,用于 setBones 后重建索引
        /// </summary>
        IndexedRevMap           _indexedRevision;
    };

    using   SkinSys =   SharedPtr<FESkinSys>;
}
