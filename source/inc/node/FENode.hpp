#pragma     once

#include    <cstddef>   // size_t, SIZE_MAX
#include    "../FEItem.hpp"
#include    "../FEObjectHelper.hpp"
#include    "../FEString.hpp"
#include    "../FEColor.hpp"
#include    "../material/FEMaterial.hpp"
#include    "../geometry/FEGeometry.hpp"
#include    "../FEPickup.hpp"
#include    "../FEMathUtil.hpp"
#include    "../FEComponent.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FENode,"{4ED0DD0C-AC55-4C7F-86FC-6E3BA46FFA97}");

    class   FE_API  FENode :public FEItem<FENode>
    {
    public:
        /// <summary>
        /// 节点状态标志位: 可按位 OR 组合, 由节点所在工厂消费后清除
        /// </summary>
        enum    NodeFlag
        {
            /// <summary>
            /// 添加对象, 会触发实例更新
            /// (IS_INSTANCE_TRANSLATE / IS_INSTANCE_SCALE / IS_INSTANCE_ROTATE)
            /// 该状态会在节点所在工厂中消费后移除
            /// </summary>
            FLAG_ADD_CHILD      =   ((FE::FLAG_LAST)    <<0),
            /// <summary>
            /// 移除对象
            /// </summary>
            FLAG_REMOVE_CHILD   =   ((FLAG_ADD_CHILD)   <<1),

            /// <summary>
            /// 影响绘制的 vbo,ibo,ito
            /// 该状态会在节点所在工厂中消费后移除
            /// </summary>
            FLAG_PROP_MESH      =   (FLAG_REMOVE_CHILD  <<1),
            /// <summary>
            /// 修改材质
            /// </summary>
            FLAG_PROP_MATERIAL  =   (FLAG_PROP_MESH     <<1),

            /// <summary>
            /// 修改本地平移
            /// </summary>
            FLAG_PROP_TRANS     =   (FLAG_PROP_MATERIAL <<1),
            /// <summary>
            /// 修改本地缩放
            /// </summary>
            FLAG_PROP_SCALE     =   (FLAG_PROP_TRANS    <<1),
            /// <summary>
            /// 数据是四元数
            /// </summary>
            FLAG_PROP_ROT       =   (FLAG_PROP_SCALE    <<1),
            /// <summary>
            /// 节点颜色修改,影响绘制的instance,触发更新:IS_INSTANCE_COLOR
            /// </summary>
            FLAG_PROP_COLOR     =   (FLAG_PROP_ROT      <<1),
            /// <summary>
            /// 渲染状态发生变化，触发更新 IS_INSTANCE_FLAG，当修改了renderBits()
            /// 需要增加该状态，该状态会在节点所在工厂中消费后移除
            /// </summary>
            FLAG_PROP_STATE     =   (FLAG_PROP_COLOR    <<1),
            /// <summary>
            /// 产生阴影,触发更新 IS_INSTANCE_FLAG,当修改了renderBits()需要增加该状态，该状态会在节点所在工厂中消费后移除
            /// </summary>
            FLAG_CAST_SHADOW    =   (FLAG_PROP_STATE    << 1),
            /// <summary>
            /// 接收阴影,触发更新 IS_INSTANCE_FLAG,当修改了renderBits()需要增加该状态，该状态会在节点所在工厂中消费后移除
            /// </summary>
            FLAG_RECV_SHADOW    =   (FLAG_CAST_SHADOW   << 1),
            /// <summary>
            /// 接收灯光,触发更新 IS_INSTANCE_FLAG,当修改了renderBits()需要增加该状态，该状态会在节点所在工厂中消费后移除
            /// </summary>
            FLAG_RECV_LIGHTING  =   (FLAG_RECV_SHADOW   << 1),
            /// <summary>
            /// 环境光遮蔽(AO)效果开关
            /// </summary>
            FLAG_EFFECT_AO      =   (FLAG_RECV_LIGHTING << 1),
            /// <summary>
            /// 泛光(Bloom)效果开关
            /// </summary>
            FLAG_EFFECT_BLOOM   =   (FLAG_EFFECT_AO     << 1),
            /// <summary>
            /// 已设置旋转轴心,轴心值保存在 _rotationCenter(父空间)
            /// </summary>
            FLAG_ROTATION_CENTER=   (FLAG_EFFECT_BLOOM  << 1),
        };
        /// <summary>
        /// 修改标志聚合: 用于判断属性与实例是否需要刷新
        /// </summary>
        enum    EModify
        {
            /// <summary>
            /// 参与本地缓存刷新的全部标志组合
            /// </summary>
            ModifyValue     =   FLAG_ADD_CHILD
                                | FLAG_REMOVE_CHILD
                                | FLAG_PROP_MESH
                                | FLAG_PROP_MATERIAL
                                | FLAG_PROP_TRANS
                                | FLAG_PROP_SCALE
                                | FLAG_PROP_ROT
                                | FLAG_PROP_COLOR
                                | FLAG_PROP_STATE
                                | FLAG_NEEDS_UPDATE,

            /// <summary>
            /// 影响实例属性的标志组合
            /// </summary>
            InstanceProps   =   FLAG_PROP_TRANS
                                | FLAG_PROP_SCALE
                                | FLAG_PROP_ROT
                                | FLAG_PROP_COLOR
                                | FLAG_PROP_STATE,
        };
        /// <summary>
        /// 渲染状态标志集合类型
        /// </summary>
        using   RenderFlags =   FEFlags<RenderFlag,uint32>;
        /// <summary>
        /// 节点共享指针类型
        /// </summary>
        using   Node        =   SharedPtr<FENode>;
    public:
        IMPLEMENT_CLASS_REFLECT(FENode)
    public:
        /// <summary>
        /// 构造节点并绑定渲染上下文
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FENode(FEContext& ctx);

        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源节点</param>
        FENode(const FENode& other);
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual~FENode();
        /// <summary>
        /// 获取当前节点的根节点
        /// </summary>
        /// <returns>根节点指针(自身即根时返回 this)</returns>
        inline  FENode* root()
        {
            if (_parent == nullptr)
                return  this;
            else
                return  _parent->root();
        }
        /// <summary>
        /// 获取节点本地颜色
        /// </summary>
        /// <returns>RGBA8 颜色值</returns>
        inline  auto    color() const
        {
            return  _color;
        }
        /// <summary>
        /// 设置节点颜色, 修改后置 FLAG_PROP_COLOR 标志
        /// </summary>
        /// <param name="color">新颜色值(RGBA8)</param>
        /// <returns>this, 支持链式调用</returns>
        inline  FENode& setColor(const Rgba8& color)
        {
            _color  =   color;
            flags().addFlag(FLAG_PROP_COLOR);
            return  *this;
        }
        /// <summary>
        /// 从 NodeFlag 计算 RenderFlag, 每次先重置再重算, 避免 addFlag 累积
        /// </summary>
        /// <returns>本次重算后的渲染状态标志</returns>
        inline  auto    renderBits()
        {
            _renderBits = RenderFlags();
            if (flags().hasFlag(FLAG_VISIBLE))          _renderBits.addFlag(RF_VISIBLE);
            if (flags().hasFlag(FLAG_PROP_COLOR))       _renderBits.addFlag(RF_COLOR);
            if (flags().hasFlag(FLAG_SELECTED))         _renderBits.addFlag(RF_SELECTED);
            if (flags().hasFlag(FLAG_CAST_SHADOW))      _renderBits.addFlag(RF_CAST_SHADOW);
            if (flags().hasFlag(FLAG_RECV_SHADOW))      _renderBits.addFlag(RF_RECV_SHADOW);
            if (flags().hasFlag(FLAG_RECV_LIGHTING))    _renderBits.addFlag(RF_RECV_LIGHTING);
            if (flags().hasFlag(FLAG_EFFECT_AO))        _renderBits.addFlag(RF_EFFECT_AO);
            if (flags().hasFlag(FLAG_EFFECT_BLOOM))     _renderBits.addFlag(RF_EFFECT_BLOOM);

            return  _renderBits;
        }

        /// <summary>
        /// 获取本地平移分量
        /// </summary>
        /// <returns>本地空间平移向量</returns>
        inline  auto    localTranslation() const
        {
            return  _local._position;
        }
        /// <summary>
        /// 获取本地缩放分量
        /// </summary>
        /// <returns>本地空间缩放向量</returns>
        inline  auto    localScaling() const
        {
            return  _local._scale;
        }
        /// <summary>
        /// 获取本地旋转分量
        /// </summary>
        /// <returns>本地空间旋转四元数</returns>
        inline  auto    localRotation() const
        {
            return  _local.rotation();
        }
        /// <summary>
        /// 设置本地平移, 修改后置 FLAG_PROP_TRANS 标志
        /// </summary>
        /// <param name="trans">本地空间平移向量</param>
        /// <returns>this, 支持链式调用</returns>
        inline  FENode& setLocalTranslation(const real3& trans)
        {
            _local.setPosition(trans);
            flags().addFlag(FLAG_PROP_TRANS);
            return  *this;
        }
        /// <summary>
        /// 设置本地缩放, 修改后置 FLAG_PROP_SCALE 标志
        /// </summary>
        /// <param name="scale">本地空间缩放向量</param>
        /// <returns>this, 支持链式调用</returns>
        inline  FENode& setLocalScaling(const real3& scale)
        {
            _local.setScale(scale);
            flags().addFlag(FLAG_PROP_SCALE);
            return  *this;
        }
        /// <summary>
        /// 设置本地旋转, 修改后置 FLAG_PROP_ROT 标志
        /// </summary>
        /// <param name="rot">本地空间旋转四元数</param>
        /// <returns>this, 支持链式调用</returns>
        inline  FENode& setLocalRotation(const quatr& rot)
        {
            _local.setRotation(rot);
            flags().addFlag(FLAG_PROP_ROT);
            return  *this;
        }
        /// <summary>
        /// 本地欧拉角(度)。账本有效时为累计角(可超过 ±180°、可多圈),
        /// 否则由四元数换算(范围 ±180°)
        /// </summary>
        /// <returns>本地欧拉角(度)</returns>
        inline  real3   localEuler() const
        {
            return  real3(_local.euler());
        }
        /// <summary>
        /// 本地累计欧拉角账本是否有效
        /// </summary>
        /// <returns>true 表示账本有效</returns>
        inline  bool    localEulerValid() const
        {
            return  _local.eulerValid();
        }
        /// <summary>
        /// 用欧拉角(度)设置本地旋转;不做 ±180° 归一化,账本保留传入值
        /// </summary>
        /// <param name="eulerDegrees">本地欧拉角(度)</param>
        /// <returns>this, 支持链式调用</returns>
        inline  FENode& setLocalEuler(const real3& eulerDegrees)
        {
            _local.setEuler(float3(eulerDegrees));
            flags().addFlag(FLAG_PROP_ROT);
            return  *this;
        }
        /// <summary>
        /// 只同步累计欧拉角账本(不改变四元数),采样回写时使用
        /// </summary>
        /// <param name="eulerDegrees">要写入账本的欧拉角(度)</param>
        /// <param name="valid">账本是否有效</param>
        /// <returns>this, 支持链式调用</returns>
        inline  FENode& adoptLocalEuler(const real3& eulerDegrees,bool valid = true)
        {
            _local.adoptEuler(float3(eulerDegrees),valid);
            return  *this;
        }
        /// <summary>
        /// 用四元数设置本地旋转,同时把累计欧拉角账本展开到上一次账本附近,
        /// 保留累计圈数(抓手拖拽、任意轴增量旋转使用)
        /// </summary>
        /// <param name="rot">目标旋转四元数</param>
        /// <returns>this, 支持链式调用</returns>
        inline  FENode& setLocalRotationAccumulated(const quatr& rot)
        {
            _local.setRotationUnwrapped(quatf(rot),float3(localEuler()));
            flags().addFlag(FLAG_PROP_ROT);
            return  *this;
        }
        /// <summary>
        /// 是否已设置旋转轴心(父空间)
        /// </summary>
        /// <returns>true 表示已设置轴心</returns>
        inline  bool    hasRotationCenter() const
        {
            return  flags().hasFlag(FLAG_ROTATION_CENTER);
        }
        /// <summary>
        /// 旋转轴心(父空间):位置轨道保存的是绕轴心旋转后的位置,
        /// 回放时用它把位置重建到圆弧上
        /// </summary>
        /// <returns>父空间下的旋转轴心坐标</returns>
        const   real3&  rotationCenter() const
        {
            return  _rotationCenter;
        }
        /// <summary>
        /// 设置旋转轴心(父空间), 并置 FLAG_ROTATION_CENTER 标志
        /// </summary>
        /// <param name="center">父空间下的旋转轴心坐标</param>
        /// <returns>this, 支持链式调用</returns>
        inline  FENode& setRotationCenter(const real3& center)
        {
            _rotationCenter    =   center;
            flags().addFlag(FLAG_ROTATION_CENTER);
            return  *this;
        }
        /// <summary>
        /// 清除旋转轴心:平移/缩放改变位置与旋转的关系后,回放不再做圆弧重建
        /// </summary>
        /// <returns>this, 支持链式调用</returns>
        inline  FENode& clearRotationCenter()
        {
            flags().removeFlag(FLAG_ROTATION_CENTER);
            return  *this;
        }

        /// <summary>
        /// 设置 从世界到节点的位置变换
        /// </summary>
        /// <param name="vec">从世界到节点的位置变换</param>
        /// <returns>this, 支持链式调用</returns>
        inline  auto&   setGlobalTranslation(const real3& vec)
        {
            if (_parent != nullptr)
                _local._position    =   FE::inverse(_parent->globalTransform()) * real4(vec,1.0);
            else
                _local._position    =   vec;
            flags().addFlag(FLAG_PROP_TRANS);
            return  *this;
        }
        /// <summary>
        /// 获取 从世界到节点的位置变换
        /// </summary>
        /// <returns>从世界到节点的位置变换</returns>
        inline  real3   globalTranslation() const
        {
            return  _gloabal.position();
        }
        /// <summary>
        /// 获取世界空间旋转
        /// </summary>
        /// <returns>世界空间旋转四元数</returns>
        inline  quatr   globalRotation() const
        {
            return  quatr(_gloabal.rotation());
        }
        /// <summary>
        /// 设置 从世界到节点的旋转变换
        /// </summary>
        /// <param name="quat">q从世界到节点的旋转变换</param>
        /// <returns>this, 支持链式调用</returns>
        inline  auto&   setGlobalRotation(const quatr& quat)
        {
            if (_parent != nullptr)
            {
                mat4r   rMat    =   mat4_cast(quat);
                        rMat    =   FE::inverse(rMat * _parent->as<FENode>()->globalRSTransform());
                real3   pos;
                real3   scale;
                quatr   rot;
                FE::decompose<real>(rMat, pos, scale, rot);
                _local.setRotation(rot);

            }
            else
            {
                _local.setRotation(quat);
            }
            flags().addFlag(FLAG_PROP_TRANS);
            return  *this;
        }
        /// <summary>
        /// 获取世界空间缩放
        /// </summary>
        /// <returns>世界空间缩放向量</returns>
        inline  real3   globalScaling() const
        {
            return  real3(_gloabal.scale());
        }
        /// <summary>
        /// 设置 从世界到节点的缩放变换
        /// 本地缩放 = 目标世界缩放 / 父链世界缩放(逐轴换算)
        /// </summary>
        /// <param name="vec">从世界到节点的缩放变换</param>
        /// <returns>this, 支持链式调用</returns>
        inline  auto&   setGlobalScaling(const real3& vec)
        {
            if (_parent != nullptr)
            {
                /// 父链的全局缩放
                real3   ps      =   _parent->_gloabal.scale();
                _local._scale   =   real3(vec.x / ps.x, vec.y / ps.y, vec.z / ps.z);
            }
            else
            {
                _local._scale   =   vec;
            }
            return  *this;
        }
    protected:
        /// <summary>
        /// 仅节点树可调用:交给 FENodeTree 是为了同时维护顶层集合(_topLevelNodes)
        /// </summary>
        friend  class   FENodeTree;
        /// <summary>
        /// 修改父节点(传 nullptr 表示提升为顶层节点)—— 内部实现。
        /// 只改父子关系,不会维护节点树的顶层集合,外部请统一调用
        /// FENodeTree::setParent(节点树唯一入口,会同步顶层集合并广播事件)。
        /// 修改后保持场景世界变换不变,即 globalTransform 不变:
        ///     global = parentGlobal_old * local_old = parentGlobal_new * local_new
        ///     => local_new = inverse(parentGlobal_new) * global
        /// </summary>
        /// <param name="node">新父节点,nullptr 表示脱离父节点成为顶层节点</param>
        /// <param name="index">插入到新父子节点列表的位置(SIZE_MAX=追加末尾,与 V3 CELLNode::reparent 签名一致)</param>
        void    reparent(FENode* node, size_t index = SIZE_MAX);
    public:
        /// <summary>
        /// 设置节点名字
        /// </summary>
        /// <param name="name">新名字</param>
        inline  void    setName(const String& name)
        {
            _name   =   name;
        }
        /// <summary>
        /// 获取节点名字
        /// </summary>
        /// <returns>名字的 C 字符串指针</returns>
        inline  PCSTR   name() const
        {
            return  _name.c_str();
        }
        /// <summary>
        /// 节点名字是否有效(非空)
        /// </summary>
        /// <returns>true 表示名字非空</returns>
        inline  bool    nameIsValid() const
        {
            return  !(_name.empty());
        }
        /// <summary>
        /// 材质
        /// </summary>
        /// <returns>节点挂接的材质</returns>
        inline  auto    material() const
        {
            return  _material;
        }
        /// <summary>
        /// 几何体
        /// </summary>
        /// <returns>节点挂接的几何体</returns>
        inline  auto    mesh() const
        {
            return  _mesh;
        }
        /// <summary>
        /// 节点上的组件列表(按优先级排序)
        /// </summary>
        /// <returns>组件列表引用</returns>
        inline  auto&   components() const
        {
            return  _coms;
        }
        /// <summary>
        /// 获取所有T类型对象
        /// </summary>
        /// <typeparam name="T">模板参数</typeparam>
        /// <returns>T*类型对象数组</returns>
        template<class T>
        inline  auto    objects() const
        {
            std::vector<T*>   objs;
            for (auto& var :_coms)
            {
                const T*    obj =   dynamic_cast<const T*>(var.get());
                if (obj)    objs.push_back((T*)obj);
            }
            return  objs;
        }
        template<class T>
        inline  auto    object() const
        {
            std::vector<T*>   objs;
            for (auto& var :_coms)
            {
                const T*    obj =   dynamic_cast<const T*>(var.get());
                if (obj)
                    return  obj;
            }
            return  nullptr;
        }
        template<class T>
        inline  auto    object()
        {
            std::vector<T*>   objs;
            for (auto& var :_coms)
            {
                T*    obj =   dynamic_cast<T*>(var.get());
                if (obj)
                    return  obj;
            }
            return  nullptr;
        }
        /// <summary>
        /// 设置材质, 指针有变化时才更新并置 FLAG_PROP_MATERIAL 标志
        /// </summary>
        /// <param name="pMat">新材质指针(可为 nullptr)</param>
        /// <returns>true 表示材质实际发生变化</returns>
        virtual bool    setMaterial(FEMaterial* pMat)
        {
            if (_material.get() == pMat)
                return  false;
            _material   =   pMat;
            flags().addFlag(FLAG_PROP_MATERIAL);
            return  true;
        }
        /// <summary>
        /// 设置网格几何体, 指针有变化时才更新并置 FLAG_PROP_MESH 标志
        /// </summary>
        /// <param name="mesh">新几何体指针(可为 nullptr)</param>
        /// <returns>true 表示几何体实际发生变化</returns>
        virtual bool    setMesh(FEMesh* mesh)
        {
            if (_mesh.get() == mesh)
                return  false;
            _mesh   =   mesh;
            flags().addFlag(FLAG_PROP_MESH);
            return  true;
        }
        /// <summary>
        /// 添加组件, 按优先级插入到组件列表的合适位置
        /// </summary>
        /// <param name="com">待添加的组件(不能为空)</param>
        /// <returns>true 表示添加成功</returns>
        virtual bool    addComponent(Component com)
        {
            if (com == nullptr)
                return  false;
            auto    itr     =   std::lower_bound(_coms.begin(), _coms.end(), com,FEComponent::compare);
            if (itr != _coms.end() && *itr == com)
                return  0;
            com->attach(this);
            _coms.insert(itr, com);
            return  true;
        }
        /// <summary>
        /// 移除组件, 并从节点上 detach
        /// </summary>
        /// <param name="com">待移除的组件</param>
        /// <returns>true 表示组件存在并已移除</returns>
        virtual bool    removeComponent(Component com)
        {
            if (com == nullptr)
                return  false;
            auto    itr     =   std::lower_bound(_coms.begin(), _coms.end(), com,FEComponent::compare);
            if (itr != _coms.end() && *itr == com)
            {
                _coms.erase(itr);
                com->detach();
                return  true;
            }
            return  false;
        }
        /// <summary>
        /// 移除所有组件, 并清空材质与几何体
        /// </summary>
        /// <param name="recursion">是否递归处理子孙节点</param>
        virtual void    clearComponent(bool recursion = true)
        {
            _mesh       =   nullptr;
            _material   =   nullptr;
            for (auto& var : _coms)
            {
                var->detach();
            }
            _coms.clear();
            if (recursion)
            {
                for (auto& var : _childs)
                {
                    var->clearComponent(recursion);
                }
            }
        }
        /// <summary>
        /// 排序组件列表,根据优先级与排序值
        /// 当修改了组件优先级或排序值后,需要调用该函数刷新组件列表顺序
        /// </summary>
        inline  void    sortComponents()
        {
            std::stable_sort(_coms.begin(),_coms.end(),FEComponent::compare);
        }
        /// <summary>
        /// 清空节点数据，包含子孙节点数据,以及子孙后代的组件数据
        /// </summary>
        inline  void    clear()
        {
            clearComponent(true);
            removeAllChildren();
        }
        /// <summary>
        /// 添加需要更新标记
        /// </summary>
        /// <returns>this, 支持链式调用</returns>
        inline  FENode& makeDirty()
        {
            flags().addFlag(FLAG_NEEDS_UPDATE);
            return  *this;
        }
        /// <summary>
        /// 修改节点属性后调用该函数刷新本地缓存
        /// 检测 ModifyValue 标志,有修改时递归更新 transform 与 aabb,并用 tmDelta 推进本节点组件
        /// 不清除 ModifyValue 标志(由场景在帧末统一清除),也不发送变更通知
        /// 典型用法:
        ///     setLocalTranslation(...);
        ///     update();
        ///     fireChanged();   // 需要外部手动调用以发送变更通知
        /// </summary>
        /// <param name="tm">时间增量(秒), 用于推进组件</param>
        virtual void    update(const real& tm = 0.0);
        /// <summary>
        /// 广播节点属性变更通知给订阅者(携带同一发起者)
        /// subtree=false 时递归子节点逐个广播;
        /// subtree=true 时只向本节点广播一次,由订阅者一次覆盖整棵子树,
        /// 避免大场景下 O(N^2) 的点对点事件分发
        /// </summary>
        /// <param name="source">变更发起者(组件系统/编辑器),可为空</param>
        /// <param name="subtree">是否为整棵子树的批量变更</param>
        virtual void    fireChanged(const void* source = nullptr,bool subtree = false);
        /// <summary>
        /// 批量修改子树后的统一收尾:重算本节点及子树变换/AABB,并以子树模式广播一次。
        /// 前提:本节点已通过常规属性接口置 ModifyValue 标志
        /// </summary>
        /// <param name="source">变更发起者(组件系统/编辑器),可为空</param>
        void            endBatchChange(const void* source = nullptr);
        /// <summary>
        /// 更新包围盒信息，不检测是否需要，直接计算
        /// </summary>
        /// <param name="recursion">是否递归处理子孙节点</param>
        /// <returns>更新后的世界空间包围盒</returns>
        virtual aabb3dr updateAabb(bool recursion = true);
        /// <summary>
        /// 更新矩阵信息，不检测是否需要，直接计算
        /// </summary>
        /// <param name="tm">时间增量(秒)</param>
        /// <param name="recursion">是否递归处理子孙节点</param>
        virtual void    updateTransform(const real& tm,bool recursion = true);
        /// <summary>
        /// 拾取函数
        /// </summary>
        /// <param name="ray">世界空间射线</param>
        /// <param name="result">拾取结果输出</param>
        /// <param name="radius">拾取半径(世界单位),&lt;=0 使用引擎默认容差</param>
        /// <returns>命中数量</returns>
        virtual size_t  intersect(const Ray& ray,Pickups& result,real radius = 0) const;
        /// <summary>
        /// 拾取函数(单结果重载): 只输出第一个命中
        /// </summary>
        /// <param name="ray">世界空间射线</param>
        /// <param name="result">首个拾取结果输出</param>
        /// <returns>命中数量</returns>
        virtual size_t  intersect(const Ray& ray,FEPickup& result) const;
        /// <summary>
        /// 局部坐标矩阵
        /// </summary>
        /// <returns>本地变换矩阵</returns>
        inline  mat4r   localTransform() const
        {
            return  _local.toMatrix();
        }
        /// <summary>
        /// 世界坐标矩阵(无平移信息)
        /// </summary>
        /// <returns>去掉平移分量的世界变换矩阵</returns>
        inline  mat4r   globalRSTransform() const
        {
            mat4r   tMat    =   globalTransform();
                    tMat[3] =   real4(real3(0.0), real(1.0));
            return  tMat;
        }
        /// <summary>
        /// 世界坐标矩阵
        /// </summary>
        /// <returns>世界变换矩阵</returns>
        inline  mat4r   globalTransform() const
        {
            return  _gloabal.toMatrix();
        }
        /// <summary>
        /// 世界坐标 FETransform(位置+旋转+缩放,已分解)
        /// </summary>
        /// <returns>世界变换(已分解)的常量引用</returns>
        inline  const FETransform&   globalFETransform() const
        {
            return  _gloabal;
        }
        /// <summary>
        /// 返回节点自身的transform;不含组件信息
        /// </summary>
        /// <returns>本地变换引用</returns>
        inline  auto&   transform()
        {
            return  _local;
        }
        /// <summary>
        /// 返回节点自身的transform(只读);不含组件信息
        /// </summary>
        /// <returns>本地变换常量引用</returns>
        const   auto&   transform() const
        {
            return  _local;
        }
        /// <summary>
        /// 批量动画路径:直接写入局部变换(位置/旋转/缩放)。
        /// 不经过属性系统、不触发事件、不递归刷新子树,
        /// 由调用方(实例组批处理)随后按拓扑序统一刷新世界矩阵。
        /// 仅供同构实例的批量动画使用,普通编辑路径仍走 setProperty
        /// </summary>
        /// <param name="pos">局部位置</param>
        /// <param name="rot">局部旋转</param>
        /// <param name="scale">局部缩放</param>
        inline  void    setLocalTRS(const real3& pos,const quatf& rot,const float3& scale)
        {
            _local.setPosition(pos);
            _local.setRotation(rot);
            _local.setScale(scale);
            flags().addFlag(FLAG_PROP_TRANS | FLAG_PROP_ROT | FLAG_PROP_SCALE);
        }
        /// <summary>
        /// 批量动画路径:按父节点的世界矩阵刷新自身世界矩阵。
        /// 只处理自身,不递归子节点、不重算包围盒、不发事件
        /// </summary>
        inline  void    updateGlobalFromParent()
        {
            if (parent() != nullptr)
                _gloabal    =   (parent()->_gloabal * _local);
            else
                _gloabal    =   _local;
        }
        /// <summary>
        /// 获取世界空间包围盒
        /// </summary>
        /// <returns>世界空间包围盒</returns>
        inline  aabb3dr globalAabb() const
        {
            return  _aabb;
        }
    public:
        /// <summary>
        /// 返回子对象个数，重写FEObject
        /// return  childs().size() + coms.size() + mesh(1) + material(1);
        /// 配合traverseObject 使用
        /// </summary>
        /// <returns>子对象总数</returns>
        virtual size_t  objectCount() const override;
        /// <summary>
        /// 重写FEObject,childs() + coms() + mesh() + material();
        /// 遍历子对象,如果遍历中断，返回false,否则返回true
        /// 隐藏内部细节：调用者不需要知道 Object 是如何存储的(是 std::vector、std::list，还是复杂的平衡树)。
        /// 可以在不改变外部调用的情况下，随时更换底层的存储结构。
        /// 控制访问权限：通过传递一个 const 引用或特定的 Object 副本，你可以严格控制外部代码对内部数据的修改权限。
        /// 提前退出：std::function 的返回值允许回调函数控制遍历过程。
        /// 返回 true：继续下一个。
        /// 返回 false：立即停止遍历(类似于 break)
        /// </summary>
        /// <param name="visitor">子对象访问回调</param>
        /// <param name="depth">当前遍历深度</param>
        /// <param name="recur">是否递归遍历子孙对象</param>
        /// <returns>true 表示遍历完成, false 表示被回调中断</returns>
        virtual bool    traverseObject(const ObjectVisitor&,uint depth = 0,bool recur = false) const override;
    protected:
        /// <summary>
        /// 子节点添加回调, 由基类在挂接子节点时触发
        /// </summary>
        /// <param name="child">刚挂上的子节点</param>
        virtual void    onAddChild(Node) override;
        /// <summary>
        /// 子节点移除回调, 由基类在摘除子节点时触发
        /// </summary>
        /// <param name="child">刚摘除的子节点</param>
        virtual void    onRemoveChild(Node) override;
        /// <summary>
        /// 子类实现
        /// </summary>
        /// <param name="writer">序列化写入器</param>
        /// <param name="chunk">当前序列化块信息</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">上下文对象</param>
        virtual void    serializeTraits(FEWriter& writer,FEChunkInf& chunk,uint version,FESerializeCtx& ctx) const override;
        /// <summary>
        /// 子类实现,只关注自己需要读取的数据
        /// </summary>
        /// <param name="reader">序列化读取器</param>
        /// <param name="chunk">当前反序列化块信息</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">上下文对象</param>
        virtual void    deserializeTraits(FEReader& reader,const FEChunkInf& chunk,uint version,FESerializeCtx& ctx) override;
        /// <summary>
        /// 获取依赖的对象,子类实现
        /// </summary>
        /// <param name="uset">依赖对象集合输出</param>
        /// <returns>返回依赖的对象个数</returns>
        virtual size_t  queryDepends(ObjectUSet& uset) const override;
        /// <summary>
        /// 通用设置对象属性接口，子类实现
        /// </summary>
        virtual void    beginSetProp() override;
        /// <summary>
        /// 设置属性
        /// </summary>
        /// <param name="prop">属性索引(别名)</param>
        /// <param name="value">属性值</param>
        /// <returns>true,表示修改成功,否则没有修改</returns>
        virtual bool    setProperty(int prop,const KFValue& value) override;
        /// <summary>
        /// 获取属性函数
        /// </summary>
        /// <param name="prop">属性索引(别名)</param>
        /// <returns>属性值</returns>
        virtual KFValue getProperty(int) const override;
        /// <summary>
        /// @ref setProperty 返回结果作为输入参数，用来决定是否需要更新操作
        /// </summary>
        /// <param name="tm">时间增量(秒)</param>
        /// <param name="bModify">setProperty 是否产生修改</param>
        virtual void    endSetProp(const real& tm,bool bModify) override;
        /// <summary>
        /// 是否支持绕轴心回放(由 FLAG_ROTATION_CENTER 决定)
        /// </summary>
        /// <returns>true 表示支持绕轴心回放</returns>
        virtual bool    hasRotationPivot() const override;
    protected:
        /// <summary>
        /// 单次递归同时完成世界变换(自顶向下)与包围盒(自底向上)刷新,
        /// 替代 updateTransform + updateAabb 的两遍子树遍历
        /// </summary>
        /// <returns>本节点合并后的世界空间包围盒</returns>
        aabb3dr         updateSubtree();
    protected:
        /// <summary>
        /// 允许 FENodeHelper 维护组件列表顺序,安全修改组件优先级
        /// </summary>
        friend  class   FENodeHelper;
    protected:
        /// <summary>
        /// 本地空间变换(位置+旋转+缩放)
        /// </summary>
        FETransform     _local;
        /// <summary>
        /// 世界空间变换缓存, 由 updateTransform 重算
        /// </summary>
        FETransform     _gloabal;
        /// <summary>
        /// 旋转轴心(父空间),是否已设置由 FLAG_ROTATION_CENTER 标记;
        /// 动画回放据此重建位置
        /// </summary>
        real3           _rotationCenter   =   real3(0.0);
        /// <summary>
        /// 渲染状态标志, 由 renderBits() 从 NodeFlag 重算
        /// </summary>
        RenderFlags     _renderBits;
        /// <summary>
        /// 节点颜色(RGBA8)
        /// </summary>
        Rgba8           _color;
        /// <summary>
        /// 世界空间包围盒缓存
        /// </summary>
        aabb3r          _aabb;
        /// <summary>
        /// 节点挂接的几何体(可为空)
        /// </summary>
        Mesh            _mesh;
        /// <summary>
        /// 节点挂接的材质(可为空)
        /// </summary>
        Material        _material;
        /// <summary>
        /// 节点名字
        /// </summary>
        FEString        _name;
        /// <summary>
        /// 节点上的组件列表(按优先级排序)
        /// </summary>
        Components      _coms;
    };

    using   Node    =   SharedPtr<FENode>;
    using   Nodes   =   std::vector<Node>;

}
