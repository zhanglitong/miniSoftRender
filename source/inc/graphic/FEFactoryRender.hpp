#pragma     once

#include    "../FEPriority.hpp"
#include    "../FEKeyValues.hpp"
#include    "../FEFactory.hpp"
#include    "../node/FENode.hpp"
#include    "../FECamera.hpp"
#include    "FEDevice.h"
#include    "FEGraphicEnums.h"
#include    "FEShaderDefine.h"

namespace   FE
{
    class   FEScene;
    /// <summary>
    /// 一个工厂对应一种类型的属性
    /// 节点数据更新流程，当有节点更新，需要通知工厂，只标记工程需要更新，不做其他处理
    /// 工程根据标记进行检测更新
    /// 1. 如果是位置属性数据发生变化，节点组会循环检测所有节点标记，更新instance 数据
    /// 2. 如果是材质发生变化，外部需要移除/添加节点
    /// 3. 如果是mesh发生变化，如果是mesh数据，则更新vbo,ito
    /// 4. 如果是图元发生变化，更新索引，ito信息
    /// 没有按照材质 继续细分: 会有大量的mesh 重复
    /// mesh vbo 与工厂对应
    /// 工厂: 属性(mesh) + 绘制类型+ 图元类型
    /// </summary>


    /// <summary>
    /// 节点更新，局部更新最大值，如果同时要更新的对象超过了 MAX_LOCAL_UPDATE值，则全部更新
    /// </summary>
    constexpr   uint    MAX_LOCAL_UPDATE    =   64;
    class   FE_API  FEFactoryRender :public FEFactory
    {
    public:
        /// <summary>
        /// 阴影级联数量:与 FEShadowMap::CASCADE_COUNT 一致。
        /// 每级级联的视锥不同,裁剪结果不能互相复用,因此独立保存
        /// </summary>
        static  constexpr   uint    SHADOW_CULL_COUNT    =   3;
    public:
        struct  NodesPrimitives
        {
            /// <summary>
            /// 记录工厂类型对应的节点数量
            /// </summary>
            Nodes       _nodes;
            /// <summary>
            /// 一个mesh有多个primitive,类型可能是一样，记录 factory 与 Primitives 对应关系
            /// </summary>
            Primitives  _pris;
        };
    public:
        using   RFactory            =   SharedPtr<FEFactoryRender>;
        using   RFactorys           =   std::vector<RFactory>;
        using   MeshKeyMap          =   std::map<uint64,NodesPrimitives>;

        using   BufferCopy          =   FECmdBuffer::BufferCopy;
        using   BufferCopys         =   FECmdBuffer::BufferCopys;
        using   BufferCopyss        =   FECmdBuffer::BufferCopyss;
    public:
        /// <summary>
        /// 组键:一组对应一条母版管线,由 program/前缀/渲染队列段共同决定。
        /// 不含渲染状态与趟:换贴图、改参数、改状态都不换组,
        /// 只有程序、管线前缀或所属队列段变化时才换组
        /// </summary>
        struct  FE_API  GroupKey
        {
            uint32      _program    =   0;      ///< 程序标识(材质类型编号)
            String      _prefix;                ///< 管线前缀(pbr/pbr2s/pbrBlend...)
            uint32      _segment    =   0;      ///< 渲染队列段下标(RENDER_QUEUE_SEGMENTS)
            /// <summary>
            /// 相等比较
            /// </summary>
            /// <param name="rhs">比较对象</param>
            /// <returns>三个字段都一致时返回 true</returns>
            bool    operator==(const GroupKey& rhs) const
            {
                return  _program == rhs._program && _segment == rhs._segment && _prefix == rhs._prefix;
            }
            /// <summary>
            /// 不等比较
            /// </summary>
            /// <param name="rhs">比较对象</param>
            /// <returns>任一字段不同时返回 true</returns>
            bool    operator!=(const GroupKey& rhs) const
            {
                return  !(*this == rhs);
            }
            /// <summary>
            /// 排序比较:程序 → 队列段 → 前缀,用于组列表的有序查找
            /// </summary>
            /// <param name="rhs">比较对象</param>
            /// <returns>本键严格小于 rhs 时返回 true</returns>
            bool    operator<(const GroupKey& rhs) const
            {
                if (_program != rhs._program)
                    return  _program < rhs._program;
                if (_segment != rhs._segment)
                    return  _segment < rhs._segment;
                return  _prefix < rhs._prefix;
            }
        };
        /// <summary>
        /// 组内材质槽:一个材质在组内的实例区间、命令区间与其裁剪材质。
        /// 槽按材质指针有序,实例与命令都按槽分段连续排布,
        /// 渲染时逐槽绑定材质并只绘制该槽自己的命令区间
        /// </summary>
        struct  FE_API  MaterialSlot
        {
            Material    _mat;                               ///< 材质
            uint32      _instBegin  =   0;                  ///< 组内实例起始
            uint32      _instCount  =   0;                  ///< 组内实例数量
            uint32      _cmdBegin   =   0;                  ///< 组内命令起始
            uint32      _cmdCount   =   0;                  ///< 组内命令数量
            Material    _cullMat;                           ///< 本槽主相机裁剪材质
            /// <summary>
            /// 本槽各级联阴影裁剪材质:级联视锥不同,裁剪结果各自保存
            /// </summary>
            Material    _cullMatShadow[SHADOW_CULL_COUNT];
            uint32      _cullCount  =   0;                  ///< 本槽裁剪后命令数缓存
            bool        _cullValid  =   false;              ///< 缓存是否有效
        };
        using   MaterialSlots   =   std::vector<MaterialSlot>;
    public:
        struct  FE_API  GroupNode :public FEObject
        {
        public:
            friend  class   FEFactoryRender;
            /// 逐节点绘制工厂需要直接遍历组内节点与其命令偏移
            friend  class   FEFactoryPointCloud;
            /// 3D Tiles 逐节点工厂同样需要遍历组内节点
            friend  class   FEFactoryTiles;
        public:
            struct  NodeUpdate
            {
                Node    node;       ///< 待更新的节点
                uint    offset;     ///< 该节点在组内实例数据中的偏移
            };
            using   NodeUpdates     =   std::vector<NodeUpdate>;
        public:
            /// <summary>
            /// 构造函数
            /// </summary>
            /// <param name="ctx">引擎上下文</param>
            GroupNode(FEContext& ctx)
                :FEObject(ctx)
            {
                _updates.reserve(MAX_LOCAL_UPDATE);
            }
            /// <summary>
            /// 组键:程序 / 管线前缀 / 渲染队列段
            /// </summary>
            /// <returns>组键</returns>
            const   GroupKey&   key() const     {   return  _key;      }
            /// <summary>
            /// 组内首个材质(渲染层据此给 PBR 材质分发烘焙好的天空环境贴图)。
            /// 一组可含多个材质,需要全部材质时用 materials()
            /// </summary>
            /// <returns>首个材质,空组返回空</returns>
            Material    material() const
            {
                return  _mats.empty() ? Material() : _mats.front()._mat;
            }
            /// <summary>
            /// 组内材质槽列表:按材质指针有序,实例与命令按槽分段连续排布
            /// </summary>
            /// <returns>材质槽列表</returns>
            const   MaterialSlots&  materials() const   {   return  _mats;  }
            /// <summary>
            /// 组内材质槽列表(可写)
            /// </summary>
            /// <returns>材质槽列表</returns>
            MaterialSlots&          materials()         {   return  _mats;  }
            /// <summary>
            /// 查找某材质在本组内的槽(按材质指针二分)
            /// </summary>
            /// <param name="mat">目标材质</param>
            /// <returns>材质槽,该材质不在本组时返回 nullptr</returns>
            MaterialSlot*   materialSlot(Material mat);
            /// <summary>
            /// 裁剪后的绘制命令数(GPU 裁剪结果,供测试/调试读取)
            /// </summary>
            /// <returns>裁剪后的命令数</returns>
            uint32      gpuCullCount()      {   return  cullCount();    }
            /// <summary>
            /// 指定材质槽裁剪后的命令数(GPU 裁剪结果,供测试/调试读取)。
            /// 一组可含多个材质,按材质取数才是单类对象的命令数
            /// </summary>
            /// <param name="slot">材质槽</param>
            /// <returns>裁剪后的命令数</returns>
            uint32      gpuCullCount(MaterialSlot& slot)    {   return  cullCount(slot);    }
            /// <summary>
            /// 组内绘制命令总数(未裁剪,供测试/调试读取)
            /// </summary>
            /// <returns>全部命令数</returns>
            uint32      commandCount() const{   return  _cmdCount;      }
        protected:
            GroupKey        _key;       ///< 组键:程序 / 前缀 / 队列段
            Nodes           _objects;   ///< 组内节点列表,按(材质,节点指针)排序
            /// <summary>
            /// 组内材质槽:实例与命令都按槽分段连续排布,裁剪材质逐槽一份
            /// </summary>
            MaterialSlots   _mats;
            aabb3dr     _aabb;          ///< 组内节点合并后的包围盒
            /// <summary>
            /// 相对于大数组中的偏移量,一个工厂有多个 GroupNode
            /// _start 记录当前groupNode,在大数组中的其实位置
            /// </summary>
            uint32      _start      =   0;
            /// <summary>
            /// 命令偏移量,一个节点有可能会产生多个cmd,一个mesh 对应多个primative
            /// </summary>
            uint32      _cmdOffset  =   0;
            /// <summary>
            /// 全部命令的总数
            /// </summary>
            uint        _cmdCount   =   0;
            /// <summary>
            /// 需要被更新的节点,每一帧会检测该数组中是否有数据
            /// 如果有数据同步更新GPU 数据后，清空
            /// 该数组大小是固定的,如果超过最大值,则全部更新
            /// </summary>
            NodeUpdates _updates;
        protected:
            /// <summary>
            /// 设置组键
            /// </summary>
            /// <param name="key">组键</param>
            void    setKey(const GroupKey& key) {   _key    =   key;    }
            /// <summary>
            /// 节点排序准则:先按材质指针,再按节点指针。
            /// 同一组可含多个材质,只有按材质聚在一起才能切出连续的材质槽
            /// </summary>
            /// <param name="left">左节点</param>
            /// <param name="right">右节点</param>
            /// <returns>left 严格小于 right 时返回 true</returns>
            static  bool    nodeLess(const Node& left,const Node& right)
            {
                auto    l   =   left->material().get();
                auto    r   =   right->material().get();
                if (l != r)
                    return  l < r;
                return  left.get() < right.get();
            }
            /// <summary>
            /// 按节点列表重建材质槽的实例区间(丢弃没有实例的材质槽)。
            /// 节点已按(材质,节点)有序,同一材质的节点因此是一段连续区间
            /// </summary>
            void    layoutInstances();
            /// <summary>
            /// 设置组在大数组中的起始偏移
            /// </summary>
            /// <param name="start">起始偏移</param>
            void    setStart(uint32 start)      {   _start  =   start;  }
            /// <summary>
            /// 获取组在大数组中的起始偏移
            /// </summary>
            /// <returns>起始偏移</returns>
            uint32  start() const               {   return  _start;     }
            /// <summary>
            /// 获取组内节点数量
            /// </summary>
            /// <returns>节点数量</returns>
            uint    count() const               {   return  uint(_objects.size());}

            /// <summary>
            /// 添加单个节点
            /// </summary>
            /// <param name="node">待添加节点</param>
            /// <returns>添加后组内节点数量</returns>
            size_t  addNode(Node node);
            /// <summary>
            /// 添加节点区间
            /// </summary>
            /// <param name="nBegin">区间起始迭代器</param>
            /// <param name="eEnd">区间结束迭代器</param>
            /// <returns>添加后组内节点数量</returns>
            size_t  addNodes(Nodes::iterator nBegin, Nodes::iterator eEnd);
            /// <summary>
            /// 批量添加节点
            /// </summary>
            /// <param name="nodes">待添加节点列表</param>
            /// <returns>添加后组内节点数量</returns>
            size_t  addNodes(Nodes&  nodes);
            /// <summary>
            /// 移除单个节点
            /// </summary>
            /// <param name="node">待移除节点</param>
            /// <returns>移除后组内节点数量</returns>
            size_t  removeNode(Node node);
            /// <summary>
            /// 批量移除节点
            /// </summary>
            /// <param name="nodes">待移除节点列表</param>
            /// <returns>移除后组内节点数量</returns>
            size_t  removeNodes(Nodes& nodes);
            /// <summary>
            /// 修改intance
            /// </summary>
            /// <param name="node">属性发生变化的节点</param>
            /// <returns>处理结果</returns>
            size_t  nodePropChanged(Node node);
            /// <summary>
            /// 节点是否已登记在本组(按节点指针二分查找)
            /// </summary>
            /// <param name="node">目标节点</param>
            /// <returns>是否已登记</returns>
            bool    containsNode(Node node) const;
            /// <summary>
            /// 清除更新标记
            /// </summary>
            void    resetFlags();
            /// <summary>
            /// 清空待更新节点队列
            /// </summary>
            void    clearUpdates();

            /// <summary>
            /// 绘制命令数量,裁剪过后的命令数量:各组内材质槽求和
            /// </summary>
            /// <returns>裁剪后的命令数</returns>
            uint32  cullCount();
            /// <summary>
            /// 单个材质槽裁剪后的命令数
            /// </summary>
            /// <param name="slot">材质槽</param>
            /// <returns>裁剪后的命令数</returns>
            uint32  cullCount(MaterialSlot& slot);
            /// <summary>
            /// 命令的起始偏移量(对象于整个总命令缓冲区)
            /// </summary>
            /// <returns>命令起始偏移</returns>
            uint32  cmdOffset() const
            {
                return  _cmdOffset;
            }
            /// <summary>
            /// 全部可用命令，没有被裁剪之前的数据
            /// </summary>
            /// <returns>全部命令数</returns>
            uint32  cmdCount() const
            {
                return  _cmdCount;
            }
            /// <summary>
            /// 设置命令总数
            /// </summary>
            /// <param name="cnt">命令总数</param>
            void    setCmdCount(uint32 cnt)
            {
                _cmdCount   =   cnt;
            }
            /// <summary>
            /// 设置命令起始偏移
            /// </summary>
            /// <param name="offset">命令起始偏移</param>
            void    setCmdOffset(uint32 offset)
            {
                _cmdOffset  =   offset;
            }
            /// <summary>
            /// 检测是否按局部更新.
            /// 如果 _objects 数据量较少,且全部都需要更新,则使用全局更新
            /// </summary>
            /// <returns>是否采用局部更新</returns>
            bool    isLocalUpdate() const
            {
                return  _updates.size() <= MAX_LOCAL_UPDATE && _updates.size() < _objects.size();
            }
            /// <summary>
            /// 登记待更新的节点
            /// </summary>
            /// <param name="node">待更新节点</param>
            /// <param name="offset">该节点在组内实例数据中的偏移</param>
            void    addUpdateNode(Node node,size_t offset);
            /// <summary>
            /// 收集组内局部更新数据
            /// </summary>
            /// <param name="slots">需要更新的槽数据</param>
            /// <param name="stride">一个元素大小</param>
            /// <param name="regions">输出更新区域信息</param>
            /// <param name="pStart">缓冲区首地址,用来计算拷贝偏移量使用</param>
            /// <param name="pDst">数据输出缓冲区地址</param>
            /// <returns>返回新的地址 = pDst + 拷贝的数据长度</returns>
            uint8*  copyPartial(const uints& slots,uint stride,BufferCopys& regions,const uint8*pStart,uint8* pDst);
            /// <summary>
            /// 全量拷贝实例数据到目标缓冲
            /// </summary>
            /// <param name="slots">实例槽位列表</param>
            /// <param name="startInst">起始实例下标</param>
            /// <param name="pDst">数据输出缓冲区地址</param>
            /// <param name="removeFlagBits">需要清除的渲染标志位</param>
            /// <returns>返回新的地址 = pDst + 拷贝的数据长度</returns>
            uint8*  copyFull(const uints& slots,uint startInst,uint8* pDst,uint removeFlagBits = 0);
            /// <summary>
            /// 使裁剪命令数缓存失效(逐材质槽)
            /// </summary>
            void    invalidateCullCount()
            {
                for (auto& slot : _mats)
                    slot._cullValid =   false;
            }
        };
        using   Group       =   SharedPtr<GroupNode>;
        /// <summary>
        /// 按照材质排序
        /// </summary>
        using   Groups      =   std::vector<Group>;
    public:
        struct  VBind
        {
            uint32          _binding    =   0;      ///< 顶点输入绑定槽位
            uint32          _slots      =   0;      ///< 槽位数量
            VBOs            _vbos;                  ///< 顶点缓冲列表
            BufferCopyss    _regions;               ///< 各缓冲的拷贝区域
        };
        /// <summary>
        /// 顶点绑定列表
        /// </summary>
        using   VBinds    =   std::vector<VBind>;
        /// <summary>
        /// LOD 信息列表
        /// </summary>
        using   LodInfs   =   std::vector<LodInf>;
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFactoryRender(FEContext& ctx);

        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源工厂</param>
        FEFactoryRender(const FEFactoryRender& other);

        /// <summary>
        /// 析构函数
        /// </summary>
        ~FEFactoryRender();

    public:
        /// <summary>
        /// 工厂的类型Id,标识该工厂中的节点类型,例如 mesh + primitive + material
        /// </summary>
        /// <returns>工厂类型 key</returns>
        inline  auto    key()   const
        {
           return   _key;
        }
        /// <summary>
        /// 设置工厂类型 key(MeshKey)
        /// </summary>
        /// <param name="value">工厂类型 key</param>
        inline  void    setKey(MeshKey value)
        {
            _key = value;
        }
        /// <summary>
        /// 设置工厂类型 key(原始整数)
        /// </summary>
        /// <param name="value">工厂类型 key</param>
        inline  void    setKey(uint64 value)
        {
            _key.setValue(value);
        }
        /// <summary>
        /// 所有node的数量
        /// </summary>
        /// <returns>节点总数</returns>
        inline  size_t  nodeCount() const
        {
            size_t      count   =   0;
            for (auto& var : _groupNode)
            {
                count   +=  var->_objects.size();
            }
            return  count;
        }
        /// <summary>
        /// 获取包围盒
        /// </summary>
        /// <returns>合并后的包围盒</returns>
        inline  aabb3dr aabb() const
        {
            aabb3dr aabb;
            for (auto grp : _groupNode)
                aabb.merge(grp->_aabb);
            return  aabb;
        }
        /// <summary>
        /// 主要是清除更新标记
        /// </summary>
        inline  void    resetFlags()
        {
            for (auto& grp: _groupNode)
            {
                grp->resetFlags();
            }
        }
        /// <summary>
        /// 获取工厂支持的场景层
        /// </summary>
        /// <returns>场景层标志集合常量引用</returns>
        const   auto&   usages() const
        {
            return  _usages;
        }
        /// <summary>
        /// 获取工厂支持的场景层
        /// </summary>
        /// <returns>场景层标志集合引用</returns>
        inline  auto&   usages()
        {
            return  _usages;
        }
        /// <summary>
        /// 标志clear函数，如果 _resident == true 不做任何操作
        /// </summary>
        /// <param name="flag">是否为常驻工厂</param>
        inline  void    setResident(bool flag)
        {
            _resident   =   flag;
        }
        /// <summary>
        /// 是否为常驻工厂
        /// </summary>
        /// <returns>是否常驻</returns>
        inline  bool    isResident() const
        {
            return  _resident;
        }
        /// <summary>
        /// 获取或者创建裁剪所需的材质
        /// 并用 camera 参数填充材质数据
        /// </summary>
        /// <param name="camera">用于裁剪的相机</param>
        /// <returns>裁剪材质列表</returns>
        Materials       getOrCreateCullMaterials(Camera camera);
        /// <summary>
        /// 获取或者创建某级阴影级联的裁剪材质
        /// 并用该级光源相机与主相机观察位置填充参数
        /// </summary>
        /// <param name="cascade">阴影级联下标</param>
        /// <param name="camera">该级级联的光源相机(正交)</param>
        /// <param name="lodPos">LOD 选级使用的观察位置(主相机位置)</param>
        /// <returns>裁剪材质列表</returns>
        Materials       getOrCreateShadowCullMaterials(uint32 cascade,Camera camera,const float4& lodPos);
        /// <summary>
        /// 当前后端是否支持 GPU 裁剪
        /// </summary>
        /// <returns>是否支持</returns>
        bool            supportGPUCull() const;
        /// <summary>
        /// 开关 GPU 裁剪
        /// </summary>
        /// <param name="bFlag">是否启用</param>
        void            setGPUCull(bool bFlag)
        {
            _gpuCull    =   bFlag;
        }
        /// <summary>
        /// 设置主趟最小可见像素阈值
        /// </summary>
        /// <param name="pixels">投影半径小于该值的实例按不可见剔除;<=0 关闭像素剔除</param>
        void            setMinVisiblePixels(float pixels)
        {
            _minVisiblePixels   =   pixels;
        }
        /// <summary>
        /// 获取主趟最小可见像素阈值
        /// </summary>
        /// <returns>当前阈值,<=0 表示不做像素剔除</returns>
        float           minVisiblePixels() const
        {
            return  _minVisiblePixels;
        }
        /// <summary>
        /// 获取材质分组列表
        /// </summary>
        /// <returns>分组列表引用</returns>
        Groups&         groups()
        {
            return  _groupNode;
        }
        /// <summary>
        /// 获取材质分组列表(const)
        /// </summary>
        /// <returns>分组列表常量引用</returns>
        const Groups&   groups() const
        {
            return  _groupNode;
        }
    public:
        /// <summary>
        /// 添加节点:递归收集该节点及其带 mesh 的子节点,调用方只传顶层节点
        /// </summary>
        virtual size_t  addNode(Node  node);
        /// <summary>
        /// 批量添加:与 addNode 相同,对每个节点递归收集子节点
        /// </summary>
        virtual size_t  addNodes(Nodes&  nodes);
    public:
        /// <summary>
        /// 移除单个节点
        /// </summary>
        /// <param name="node">待移除节点</param>
        /// <returns>移除后的节点数量</returns>
        virtual size_t  removeNode(Node node);
        /// <summary>
        /// 批量移除:不修改入参顺序(内部复制后按材质排序)
        /// </summary>
        virtual size_t  removeNodes(const Nodes& nodes);
        /// <summary>
        /// 节点属性变化通知
        /// </summary>
        /// <param name="node">属性变化的节点</param>
        /// <returns>处理结果</returns>
        virtual size_t  nodePropChanged(Node node);
    public:
        /// <summary>
        /// 每帧更新 GPU 数据
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        virtual void    update(CMDPtr cmd);
        /// <summary>
        /// 每帧绘制
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        /// <param name="pass">渲染通道信息</param>
        virtual void    render(CMDPtr cmd,const FERenderPassInfo& pass = FERenderPassInfo());
        /// <summary>
        /// 图元 LOD 变化(FEPrimitive::setLod 调用):标记下次 update 重建 LOD 数据
        /// </summary>
        virtual void    lodChanged() override
        {
            flags().addFlag(FLAG_LOD_CHANGED);
        }
        /// <summary>
        /// 工厂内含任意透明材质组(alpha 混合/transmission)时返回 true,
        /// 渲染层据此把工厂排到不透明工厂之后绘制
        /// </summary>
        virtual bool    isTransparent() const;
        /// <summary>
        /// 工厂内是否存在 transmission 材质组(KHR_materials_transmission 因子>0),
        /// FEScene 据此决定是否需要先渲染不透明场景到 sceneTex 再做折射双趟
        /// </summary>
        bool            hasTransmissionMaterial() const;
        /// <summary>
        /// 销毁 GPU 数据:先释放工厂自身资源,再调用派生类 onDestroy()
        /// </summary>
        void            destroy();
        /// <summary>
        /// 清除工厂级标志位
        /// </summary>
        virtual void    clearFlagBits();
    protected:
        /// <summary>
        /// 派生类自有资源的释放扩展点,由 destroy() 内部调用(派生类无需再调基类)
        /// </summary>
        virtual void    onDestroy()
        {}
    protected:
        /// <summary>
        /// 绑定材质描述符集(SB_Global 等)。自定义 render() 的派生工厂,
        /// 每次 bindPipeline 之后都要调用:未绑定全局 UBO 时着色器读到全 0,
        /// 天空昼夜门控(与颜色相乘)会把图元刷成黑色
        /// </summary>
        void    bindMaterial(CMDPtr cmd,FEMaterial* mat,EPrimitive pri);

        /// <summary>
        /// 添加节点并构建 GPU 数据
        /// </summary>
        /// <param name="nodes">待添加节点列表</param>
        /// <returns>添加的节点数量</returns>
        size_t  addNodesImpl(Nodes&  nodes);
        /// <summary>
        /// 不做子节点递归,直接把给定列表并入工厂(调用方须已完成收集)
        /// </summary>
        /// <param name="nBegin">区间起始迭代器</param>
        /// <param name="nEnd">区间结束迭代器</param>
        /// <returns>添加的节点数量</returns>
        size_t  addNodesFlat(Nodes::iterator nBegin,Nodes::iterator nEnd);
        /// <summary>
        /// 批量移除已按材质排序的节点列表(供跨工厂移除时只排序一次)
        /// </summary>
        /// <param name="nodes">待移除节点列表</param>
        /// <returns>移除的节点数量</returns>
        virtual size_t  removeNodesSorted(const Nodes& nodes);
        /// <summary>
        /// 更新函数
        /// </summary>
        /// <param name="cmd">命令缓冲</param>
        void    updateImpl(CMDPtr cmd);
        /// <summary>
        /// 节点关联的几何体mesh数据生成vbo /  vertex 非instance数据
        /// </summary>
        /// <param name="meshSet">mesh 集合</param>
        /// <returns>顶点绑定列表</returns>
        VBinds  buildVertexVBOs(MeshUSet& meshSet);
        /// <summary>
        /// 构建索引缓冲
        /// </summary>
        /// <param name="meshSet">mesh 集合</param>
        /// <returns>索引缓冲对象</returns>
        IBO     buildVertexIBO(MeshUSet& meshSet);
        /// <summary>
        /// 生成instance 数据
        /// </summary>
        /// <returns>实例顶点绑定列表</returns>
        VBinds  buildInstanceVBOs();
        /// <summary>
        /// 构建包围球顶点缓冲
        /// </summary>
        /// <returns>包围球顶点缓冲</returns>
        VBO     buildSphereVBO();
        /// <summary>
        /// 按需部分更新
        /// </summary>
        /// <param name="slots">待更新的实例槽位列表</param>
        void    updateInstanceLocal(uint slots);
        /// <summary>
        /// 更新实例包围球数据
        /// </summary>
        void    updateInstanceBSphere();
        /// <summary>
        /// 统计待更新实例:局部更新数量 / 整组更新组数 / 整组实例数量
        /// </summary>
        bool    calcPendingInstances(uint32& localCnt,uint32& grpCnt,uint32& grpInstCnt);
        /// <summary>
        /// 把待更新实例写入暂存缓冲,并输出相对目标缓冲的拷贝区域
        /// </summary>
        void    fillInstanceUpdates(const uints& indexs,uint stride,uint localCnt,
                                   uint grpInstCnt,VBO staging,BufferCopys& regions,
                                   uint removeFlagBits);
        /// <summary>
        /// 新建暂存缓冲(不复用:实例更新频率低,缓存只会长期占用显存)
        /// </summary>
        VBO     acquireStaging(uint64 length);
        /// <summary>
        /// 收集并创建命令缓冲区
        /// </summary>
        /// <param name="gpuFull">全量命令缓冲</param>
        /// <param name="gpuDraw">绘制命令缓冲</param>
        /// <returns>间接绘制命令缓冲</returns>
        ITO     buildIndirect(ITO&  gpuFull,ITO& gpuDraw);
        /// <summary>
        /// 上传 LOD 大缓冲:
        /// 每图元固定 4 项 LodInf,以及每绘制命令(即每图元)的 LOD 起始下标
        /// </summary>
        /// <param name="data">CPU 数据</param>
        /// <param name="length">字节数</param>
        VBO     buildLodVBO(const void* data,uint64 length);
        /// <summary>
        /// 材质对应的组键:程序(材质类型编号) / 管线前缀 / 渲染队列段。
        /// 不含渲染状态与趟:同键材质共用一条母版管线
        /// </summary>
        /// <param name="mat">目标材质</param>
        /// <returns>组键</returns>
        static  GroupKey    groupKeyOf(Material mat);
        /// <summary>
        /// 按组键查找组
        /// </summary>
        /// <param name="key">组键</param>
        /// <returns>材质分组,未找到返回空</returns>
        GroupNode*      queryGroup(const GroupKey& key)
        {
            auto    itr = std::lower_bound(_groupNode.begin(), _groupNode.end(), key,[](const Group& left,const GroupKey& right)
            {
                return  left->_key < right;
            });
            if (itr != _groupNode.end() && (*itr)->_key == key)
                return  *(itr);
            else
                return  nullptr;
        }
        /// <summary>
        /// 根据材质获取节点所在的组:按键查组,再确认该材质在组内确实有槽
        /// </summary>
        /// <param name="mat">目标材质</param>
        /// <returns>材质分组,未找到返回空</returns>
        GroupNode*      queryGroup(Material mat)
        {
            if (mat == nullptr)
                return  nullptr;
            auto    grp =   queryGroup(groupKeyOf(mat));
            return  (grp != nullptr && grp->materialSlot(mat) != nullptr) ? grp : nullptr;
        }
        /// <summary>
        /// 如果有，返回，没有插入
        /// </summary>
        /// <param name="key">组键</param>
        /// <returns>材质分组</returns>
        GroupNode*      queryOrCreateGroup(const GroupKey& key);
        /// <summary>
        /// 创建材质槽的裁剪材质
        /// </summary>
        /// <param name="grp">目标分组</param>
        /// <param name="slot">目标材质槽</param>
        /// <param name="camera">用于裁剪的相机</param>
        /// <returns>裁剪材质</returns>
        Material        createCullMaterial(Group grp,MaterialSlot& slot,Camera camera);
        /// <summary>
        /// 更新材质槽的裁剪材质参数
        /// </summary>
        /// <param name="grp">目标分组</param>
        /// <param name="slot">目标材质槽</param>
        /// <param name="camera">用于裁剪的相机</param>
        void            updateCullMaterial(Group grp,MaterialSlot& slot,Camera camera);
        /// <summary>
        /// 创建材质槽的阴影级联裁剪材质
        /// </summary>
        /// <param name="grp">目标分组</param>
        /// <param name="slot">目标材质槽</param>
        /// <param name="cascade">阴影级联下标</param>
        /// <param name="camera">该级级联的光源相机</param>
        /// <param name="lodPos">LOD 选级使用的观察位置</param>
        /// <returns>裁剪材质</returns>
        Material        createShadowCullMaterial(Group grp,MaterialSlot& slot,uint32 cascade,Camera camera,const float4& lodPos);
        /// <summary>
        /// 更新材质槽的阴影级联裁剪材质参数
        /// </summary>
        /// <param name="grp">目标分组</param>
        /// <param name="slot">目标材质槽</param>
        /// <param name="cascade">阴影级联下标</param>
        /// <param name="camera">该级级联的光源相机</param>
        /// <param name="lodPos">LOD 选级使用的观察位置</param>
        void            updateShadowCullMaterial(Group grp,MaterialSlot& slot,uint32 cascade,Camera camera,const float4& lodPos);
        /// <summary>
        /// 填充裁剪材质参数与绑定(创建/更新共用)
        /// </summary>
        /// <param name="cull">裁剪材质</param>
        /// <param name="grp">目标分组</param>
        /// <param name="slot">目标材质槽(决定裁剪的命令区间)</param>
        /// <param name="camera">用于裁剪的相机</param>
        /// <param name="minVisiblePixels">最小可见像素阈值,<=0 表示不做像素剔除</param>
        /// <param name="clip">裁剪结果命令缓冲,为空时用主相机裁剪结果</param>
        /// <param name="viewPos">LOD 选级位置,为空时用相机位置</param>
        void    fillCullParams(class FEMaterialCull* cull,Group grp,MaterialSlot& slot,Camera camera,
                               float minVisiblePixels,ITO clip = nullptr,
                               const float4* viewPos = nullptr);
        /// <summary>
        /// 按输入绑定描述构建顶点缓冲
        /// </summary>
        /// <param name="meshSet">mesh 集合</param>
        /// <param name="bind">顶点输入绑定描述</param>
        /// <returns>顶点缓冲</returns>
        VBO     buildBuffer(MeshUSet& meshSet,const FEInputBindDesc& bind);
        /// <summary>
        /// CPU数据上传到GPU上
        /// </summary>
        /// <param name="cpuBinds">CPU 侧绑定数据</param>
        /// <param name="gpuBinds">GPU 侧绑定数据</param>
        void    copyVBinds(VBinds& cpuBinds,VBinds& gpuBinds);
        /// <summary>
        /// 按区间把 CPU 绑定数据上传到 GPU
        /// </summary>
        /// <param name="cpuBinds">CPU 侧绑定数据</param>
        /// <param name="gpuBinds">GPU 侧绑定数据</param>
        void    copyVBindsRegions(VBinds& cpuBinds,VBinds& gpuBinds);
        /// <summary>
        /// 按区间列表拷贝缓冲数据
        /// </summary>
        /// <param name="src">源缓冲</param>
        /// <param name="dsts">目标缓冲</param>
        /// <param name="">拷贝区间列表</param>
        void    copyBuffer(VBO src,VBO dsts,const BufferCopys& );
        /// <summary>
        /// 一次待提交的缓冲拷贝(可合并进同一次传输提交)
        /// </summary>
        struct  CopyOp
        {
            /// <summary>
            /// 源缓冲
            /// </summary>
            GPUBuffer   _src    =   nullptr;
            /// <summary>
            /// 目标缓冲
            /// </summary>
            GPUBuffer   _dst    =   nullptr;
            /// <summary>
            /// 拷贝字节数
            /// </summary>
            uint64      _size   =   0;
            /// <summary>
            /// 源偏移
            /// </summary>
            uint64      _srcOff =   0;
            /// <summary>
            /// 目标偏移
            /// </summary>
            uint64      _dstOff =   0;
        };
        using   CopyOps     =   std::vector<CopyOp>;
        /// <summary>
        /// 开始累积拷贝:随后的 submitCopy 只入队,由 commitCopys 统一提交一次
        /// </summary>
        void    beginCopys();
        /// <summary>
        /// 入队一次缓冲拷贝:批处理中只记录,否则立即独立提交
        /// </summary>
        /// <param name="src">源缓冲</param>
        /// <param name="dst">目标缓冲</param>
        /// <param name="size">拷贝字节数</param>
        /// <param name="srcOff">源偏移</param>
        /// <param name="dstOff">目标偏移</param>
        void    submitCopy(GPUBuffer src,GPUBuffer dst,uint64 size,uint64 srcOff = 0,uint64 dstOff = 0);
        /// <summary>
        /// 提交本批全部拷贝(一次 cmd 一次提交)并结束批处理
        /// </summary>
        void    commitCopys();

        /// <summary>
        /// 获取包围球顶点缓冲
        /// </summary>
        /// <returns>包围球顶点缓冲</returns>
        VBO     boundSphereVBO()const;
        /// <summary>
        /// 获取渲染标志位缓冲
        /// </summary>
        /// <returns>标志位缓冲</returns>
        VBO     flagBitsVBO() const;
    public:
        /// <summary>
        /// 索引统计结果
        /// </summary>
        struct  IndexCounts
        {
            /// <summary>
            /// 索引元素总数,即绘制时可用的最大索引数量
            /// </summary>
            uint32  _indices    =   0;
            /// <summary>
            /// IBO 字节数,含逐图元 4 字节对齐填充
            /// </summary>
            uint32  _bytes      =   0;
        };
        /// <summary>
        /// 统计指定图元类型的索引数量与 IBO 字节数
        /// </summary>
        /// <param name="meshSet">参与统计的 mesh 集合</param>
        /// <param name="srcPri">图元类型</param>
        /// <returns>索引数量与所需 IBO 字节数</returns>
        static  IndexCounts indexCount(const MeshUSet& meshSet,EPrimitive srcPri);
        /// <summary>
        /// 收集有多少个node有mesh
        /// </summary>
        /// <param name="node">待统计的根节点</param>
        /// <returns>带 mesh 的节点数量</returns>
        static  uint    countNode(const Node&  node);
        /// <summary>
        /// 递归收集带 mesh 的节点
        /// </summary>
        /// <param name="node">待收集的根节点</param>
        /// <param name="nodes">输出节点列表</param>
        static  void    collectNode(const Node&  node,Nodes& nodes);
        /// <summary>
        /// 收集mesh,目的是过滤掉一样的mesh，然后生成大的缓冲区
        /// </summary>
        /// <param name="meshSet">输出 mesh 集合</param>
        /// <param name="grps">材质分组列表</param>
        /// <returns>返回有多少给node带有mesh信息</returns>
        static  uint    collectMesh(MeshUSet& meshSet,const Groups& grps);
        /// <summary>
        /// 图元归属冲突记录:同一个 FEPrimitive 只能属于一个工厂
        /// </summary>
        struct  DispatchError
        {
            /// <summary>
            /// 触发冲突的节点
            /// </summary>
            Node        _node   =   nullptr;
            /// <summary>
            /// 已占用该图元的工厂
            /// </summary>
            Factory     _owner  =   nullptr;
            /// <summary>
            /// 冲突的工厂 key
            /// </summary>
            uint64      _key    =   0;
        };
        using   DispatchErrors  =   std::vector<DispatchError>;
        /// <summary>
        /// 工厂分发选项
        /// </summary>
        struct  DispatchOption
        {
            /// <summary>
            /// 是否复用工厂:为真时先从 _factorys 候选中按 key 匹配,
            /// 再查找场景注册表中同 key 的非常驻工厂
            /// </summary>
            bool            _reuseExisting  =   false;
            /// <summary>
            /// 优先备选的工厂(调用方显式指定类型):
            /// key 相同的候选直接使用,key 为 0 的候选由当前分组认领并设置 key
            /// </summary>
            RFactorys       _factorys;
            /// <summary>
            /// 图元归属冲突记录,可为空
            /// </summary>
            DispatchErrors* _errors         =   nullptr;
        };
        /// <summary>
        /// 按 mesh key 分组把节点分派到渲染工厂。
        /// 优先使用 option 中的候选工厂,其次复用场景中同 key 的非常驻工厂;
        /// 图元已被其它工厂占用时:复用模式重定向到占用者,
        /// 独立工厂模式则跳过并记录失败原因
        /// </summary>
        /// <param name="scene">节点所属场景</param>
        /// <param name="nodes">要添加的顶层节点</param>
        /// <param name="option">分发选项(复用策略/候选工厂/错误输出)</param>
        /// <returns>本次涉及到的工厂列表(含被复用的工厂)</returns>
        // GCC 不允许在封闭类结束前以嵌套类临时量作为默认参数,
        // 拆成 2 参数重载以保持所有调用方写法不变
        static  RFactorys   addNodesToFactory(FEScene& scene,const Nodes& nodes);
        static  RFactorys   addNodesToFactory(FEScene& scene,const Nodes& nodes,const DispatchOption& option);
        /// <summary>
        /// 把节点(含其带 mesh 的子节点)从场景所有渲染工厂中移除,
        /// 与 addNodesToFactory 相对应。工厂对象本身保留(可能仍驻留其它节点),
        /// 随场景销毁统一释放
        /// </summary>
        /// <param name="scene">节点所属场景</param>
        /// <param name="nodes">要移除的顶层节点</param>
        /// <returns>实际移除的节点-工厂引用次数</returns>
        static  size_t      removeNodesFromFactory(FEScene& scene,const Nodes& nodes);
        /// <summary>
        /// 更新节点,如果节点不在工厂中，不做任何操作。
        /// </summary>
        /// <param name="scene">节点所属场景</param>
        /// <param name="nodeList">待更新节点列表</param>
        /// <returns>更新节点的数量</returns>
        static  size_t      updateNodesToSystem(FEScene& scene,const Nodes& nodeList);
        /// <summary>
        /// 该工厂是否包含某材质的渲染组(供场景侧按材质定位工厂,如编辑网格的显示/隐藏)
        /// </summary>
        bool    hasMaterialGroup(Material mat)
        {
            return  queryGroup(mat) != nullptr;
        }
        /// <summary>
        /// 节点是否登记在本工厂的任意材质组中
        /// </summary>
        /// <param name="node">目标节点</param>
        /// <returns>存在返回 true</returns>
        bool    holdsNode(Node node) const;
        /// <summary>
        /// 是否还有节点使用该 mesh(摘除后据此判断能否交还图元归属)
        /// </summary>
        /// <param name="mesh">目标 mesh</param>
        /// <returns>仍在使用返回 true</returns>
        bool    holdsMesh(Mesh mesh) const;
        /// <summary>
        /// 交还本工厂对 mesh 各图元的所有权(仅清除仍指向本工厂的)
        /// </summary>
        /// <param name="mesh">目标 mesh</param>
        void    releaseMesh(Mesh mesh);
    protected:
        FEDevice&       _device;        ///< 渲染设备
        MeshKey         _key;           ///< 工厂类型 key
        /// <summary>
        /// 节点按照材质进行分组
        /// </summary>
        Groups          _groupNode;
        VBinds          _vboVertexs;    ///< 顶点缓冲绑定
        VBinds          _vboInstances;  ///< 实例缓冲绑定
        /// <summary>
        /// 所有mesh
        /// </summary>
        IBO             _ibo;
        /// <summary>
        /// 绘制命令
        /// </summary>
        ITO             _indirectClip;
        /// <summary>
        /// 阴影级联裁剪后的绘制命令,每级一份(与 _cullMatShadow 对应)
        /// </summary>
        ITO             _indirectClipShadow[SHADOW_CULL_COUNT];
        /// <summary>
        /// 命令数据，计算裁剪使用,裁剪后的命令存储到_indirectClip
        /// </summary>
        ITO             _indirectFull;
        /// <summary>
        /// 包围球，用来计算裁剪
        /// </summary>
        VBO             _vboSphere;
        /// <summary>
        /// 每图元固定 4 项的 LOD 数据(与 _ibo 一起构建)
        /// </summary>
        VBO             _vboLod;
        /// <summary>
        /// 每绘制命令(即每图元)的 LOD 起始下标,-1 表示该图元没有 LOD
        /// (与 _indirectFull 的命令一一对应,GPU 裁剪使用)
        /// </summary>
        VBO             _vboCmdLod;
        /// <summary>
        /// 工厂默认归属的场景层。
        /// 注意:不能默认为 USAGE_Classic —— 它是 Background|Scene|GUI|Overlay 的并集,
        /// 是给 viewer 声明“启用哪些层”用的;工厂若继承它,会被每个启用层各绘制一遍
        /// (单趟渲染下即 4× 过度绘制,且透明物体被重复混合)。
        /// 需要其它图层的工厂(如 ImGui 工厂)应显式指定自己的 usages。
        /// </summary>
        ViewerUsages    _usages     =   ViewerUsage::USAGE_Scene;  ///< 工厂默认归属的场景层
        bool            _gpuCull    =   true;       ///< 是否启用 GPU 裁剪
        /// <summary>
        /// 主趟最小可见像素阈值:投影半径小于该值的实例被视为不可见而剔除,
        /// <=0 关闭像素剔除。大范围散布模型(远景成片细小实例)时按需调低,
        /// 否则远处实例会被静默裁掉
        /// </summary>
        float           _minVisiblePixels   =   10.0f;
        bool            _resident   =   false;      ///< 是否为常驻工厂
        /// <summary>
        /// 是否处于拷贝批处理中(重建时把多次上传合并成一次传输提交)
        /// </summary>
        bool            _copyBatching   =   false;
        /// <summary>
        /// 批处理中累积的待提交拷贝
        /// </summary>
        CopyOps         _copyOps;
    };
    /// <summary>
    /// 渲染工厂智能指针别名
    /// </summary>
    using   RFactory            =   SharedPtr<FEFactoryRender>;
    /// <summary>
    /// 渲染工厂指针列表
    /// </summary>
    using   RFactorys           =   std::vector<RFactory>;
    /// <summary>
    /// 渲染工厂智能指针别名
    /// </summary>
    using   FactoryRender       =   RFactory;
    /// <summary>
    /// 渲染工厂指针列表
    /// </summary>
    using   FactoryRenders      =   RFactorys;
    /// <summary>
    /// 工厂 key 到工厂的映射表
    /// </summary>
    using   RFactoryMap         =   std::map<uint64,RFactory>;
    /// <summary>
    /// 工厂分发选项别名
    /// </summary>
    using   DispatchOption      =   FEFactoryRender::DispatchOption;
}
