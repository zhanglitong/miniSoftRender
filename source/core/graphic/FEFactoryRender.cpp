
#include    <functional>
#include    <chrono>
#include    "../../inc/graphic/FEFactoryRender.hpp"
#include    "../../inc/skin/render/FEFactorySkeleton.hpp"
#include    "../../inc/graphic/FEPassDefine.h"
#include    "../../inc/graphic/FEGPUBuffer.h"
#include    "../../inc/graphic/FECmdBuffer.h"
#include    "../../inc/graphic/FEInstance.h"
#include    "../../inc/graphic/FEScene.h"
#include    "../../inc/graphic/FEPassBindings.h"
#include    "../../inc/material/FEMaterialCull.hpp"
#include    "../../inc/FEContext.hpp"
#include    "../../inc/FEFormatHelper.hpp"

namespace   FE
{

    using   GroupNode   =   FEFactoryRender::GroupNode;
    using   VBinds      =   FEFactoryRender::VBinds;

    constexpr   uint    instTransSlots  =   IS_INSTANCE_ITRANSLATE | IS_INSTANCE_TRANSLATE | IS_INSTANCE_SCALE | IS_INSTANCE_ROTATE;
    constexpr   uint    instStateSlots  =   IS_INSTANCE_FLAG;
    constexpr   uint    instColorSlots  =   IS_INSTANCE_COLOR;

    uint32  GroupNode::cullCount(MaterialSlot& slot)
    {
        if (slot._cullMat == nullptr)
            return  slot._cmdCount;
        /// 同一帧会渲染多趟(不透明趟 + 透明趟),GPU→CPU 回读只做一次
        if (!slot._cullValid)
        {
            auto    cull    =   slot._cullMat->as<FEMaterialCull>();
            cull->_cullResult.gpu2cpu();
            slot._cullCount =   (std::min)(cull->_cullResult._value.clippedCount,slot._cmdCount);
            slot._cullValid =   true;
        }
        return  slot._cullCount;
    }

    uint32  GroupNode::cullCount()
    {
        uint32  result  =   0;
        for (auto& slot : _mats)
            result  +=  cullCount(slot);
        return  result;
    }

    FEFactoryRender::MaterialSlot*  GroupNode::materialSlot(Material mat)
    {
        if (mat == nullptr)
            return  nullptr;
        auto    itr =   std::lower_bound(_mats.begin(),_mats.end(),mat,[](const MaterialSlot& left,const Material& right)
        {
            return  left._mat.get() < right.get();
        });
        if (itr == _mats.end() || itr->_mat != mat)
            return  nullptr;
        return  &(*itr);
    }

    void    GroupNode::layoutInstances()
    {
        /// 结构变化只改变实例/命令区间,裁剪材质本身可以继续复用:
        /// 参数与缓冲绑定每帧都由 fillCullParams 重填,这里按材质迁移过去,
        /// 避免流式加载时逐帧重建裁剪材质(每次都要新建 GPU 缓冲)
        MaterialSlots   olds;
        olds.swap(_mats);
        for (size_t i = 0; i < _objects.size(); )
        {
            Material    mat =   _objects[i]->material();
            /// 节点按(材质,节点)有序,同材质节点是一段连续区间
            size_t      end =   i + 1;
            while (end < _objects.size() && _objects[end]->material() == mat)
                ++ end;
            if (mat != nullptr)
            {
                MaterialSlot    slot;
                slot._mat       =   mat;
                slot._instBegin =   uint32(i);
                slot._instCount =   uint32(end - i);
                auto    itr =   std::lower_bound(olds.begin(),olds.end(),mat,[](const MaterialSlot& left,const Material& right)
                {
                    return  left._mat.get() < right.get();
                });
                if (itr != olds.end() && itr->_mat == mat)
                {
                    slot._cullMat   =   itr->_cullMat;
                    for (uint32 c = 0; c < SHADOW_CULL_COUNT; ++ c)
                        slot._cullMatShadow[c]  =   itr->_cullMatShadow[c];
                }
                else
                {
                    /// 占用该材质:首个组占用时才真正申请 SSBO/纹理段
                    mat->retainByGroup(this);
                }
                _mats.emplace_back(slot);
            }
            i   =   end;
        }
        /// 空段立即回收:本组已无实例的材质把自身的参数表槽位(SSBO 段)
        /// 与纹理描述符段交回。材质与组 1:1(调用方保证不共享),
        /// 本组不再使用即没有其它使用者
        for (auto& old : olds)
        {
            if (old._mat == nullptr)
                continue;
            auto    itr =   std::lower_bound(_mats.begin(),_mats.end(),old._mat,[](const MaterialSlot& left,const Material& right)
            {
                return  left._mat.get() < right.get();
            });
            if (itr == _mats.end() || itr->_mat != old._mat)
                old._mat->releaseByGroup(this);
        }
    }

    size_t  GroupNode::addNode(Node object)
    {
        auto    itr =   std::lower_bound(_objects.begin(), _objects.end(), object,nodeLess);
        if (itr != _objects.end() && *itr == object)
            return  0;
        _objects.insert(itr, object);
        _aabb.merge(object->globalAabb());

        object->flags().removeFlag(FENode::FLAG_PROP_TRANS | FENode::FLAG_PROP_SCALE | FENode::FLAG_PROP_ROT);

        flags().addFlag(FENode::FLAG_ADD_CHILD);

        /// 如果有移除/添加, _updates 不可用
        _updates.clear();
        layoutInstances();

        return  1;
    }
    size_t  GroupNode::addNodes(Nodes::iterator nBegin, Nodes::iterator eEnd)
    {
        /// 1. 记录原数组大小
        size_t  oldSize =   _objects.size();

        /// 2. 将新元素追加到末尾（会触发扩容，但只扩容一次）
        _objects.insert(_objects.end(), nBegin, eEnd);

        /// 3. 整段已有序时(调用方按(材质,地址)排好序并分批追加)直接跳过排序与归并
        if (!std::is_sorted(_objects.begin(),_objects.end(),nodeLess))
        {
            /// 4. 对新追加的部分排序后与已有序的旧段原地归并
            auto    oldEnd  =   _objects.begin() + oldSize;
            std::sort(oldEnd, _objects.end(),nodeLess);
            std::inplace_merge(_objects.begin(), oldEnd, _objects.end(),nodeLess);
        }
        for (auto itr = nBegin; itr != eEnd; ++ itr )
        {
            _aabb.merge((*itr)->globalAabb());
            (*itr)->flags().removeFlag(FENode::FLAG_PROP_TRANS | FENode::FLAG_PROP_SCALE | FENode::FLAG_PROP_ROT);
        }
            
        flags().addFlag(FENode::FLAG_ADD_CHILD);

        /// 如果有移除/添加, _updates 不可用
        _updates.clear();
        layoutInstances();

        return  _objects.size() - oldSize;
    }

    size_t  GroupNode::addNodes(Nodes& objects)
    {
        return  addNodes(objects.begin(),objects.end());
    }
    size_t  GroupNode::removeNode(Node obj)
    {
        size_t  nOld    =   _objects.size();
        /// 删除逻辑：如果当前值在 deletes 里能找到，就删除(返回 true)
        auto    newEnd  =   std::remove_if(_objects.begin(), _objects.end(), [&](const Node& value) 
        {
            return  obj == value;
        });
        _objects.erase(newEnd, _objects.end());

        /// 删除后包围盒必须整体重算:只在空组时重置会让旧盒保留已删除节点
        /// 的包围范围(场景自动适配相机会读到过期 aabb)
        _aabb   =   aabb3dr();
        for (auto& object : _objects)
            _aabb.merge(object->globalAabb());

        flags().addFlag(FENode::FLAG_REMOVE_CHILD);

        /// 如果有移除/添加, _updates 不可用
        _updates.clear();
        layoutInstances();

        return  nOld - _objects.size();
    }
    size_t  GroupNode::removeNodes(Nodes& deletes)
    {
        size_t  nOld    =   _objects.size();
        /// <summary>
        /// 先排序，后续查找速度快
        /// </summary>
        std::sort(deletes.begin(),deletes.end(),nodeLess);
        /// 删除逻辑：如果当前值在 deletes 里能找到，就删除(返回 true)
        auto    newEnd  =   std::remove_if(_objects.begin(), _objects.end(), [&](const Node& object) 
        {
            return  std::binary_search(deletes.begin(), deletes.end(), object,nodeLess);
        });
        _objects.erase(newEnd, _objects.end());

        /// 同 removeNode:包围盒整体重算,避免残留已删除节点的范围
        _aabb   =   aabb3dr();
        for (auto& object : _objects)
            _aabb.merge(object->globalAabb());

        flags().addFlag(FENode::FLAG_REMOVE_CHILD);

        /// 如果有移除/添加, _updates 不可用
        _updates.clear();
        layoutInstances();

        return  nOld - _objects.size();
    }

    size_t  GroupNode::nodePropChanged(Node node)
    {
        auto    itr = std::lower_bound(_objects.begin(), _objects.end(), node,nodeLess);
        if (itr == _objects.end())
        {
            return  0;
        }
        else if((*itr) == node)
        {
            if (node->flags().containFlag(FENode::InstanceProps))
            {
                flags().addFlags(node->flags().data());
                /// 添加到需要跟新的节点
                addUpdateNode(node,std::distance(_objects.begin(),itr));
            }
            /// 需要整体更新，清除局部更新数据
            if (node->flags().hasFlag(FENode::FLAG_PROP_MESH) || node->flags().hasFlag(FENode::FLAG_PROP_MATERIAL))
            {
                flags().addFlag(FENode::FLAG_PROP_MESH | FENode::FLAG_PROP_MATERIAL);
                clearUpdates();
            }
            return  1;
        }
        return  0;
    }
    bool    GroupNode::containsNode(Node node) const
    {
        if (node == nullptr)
            return  false;
        auto    itr =   std::lower_bound(_objects.begin(),_objects.end(),node,nodeLess);
        return  itr != _objects.end() && (*itr) == node;
    }
    void    GroupNode::resetFlags()
    {
        flags() .removeFlag(FENode::ModifyValue);
    }
    void    GroupNode::clearUpdates()
    {
        /// 节点 ModifyValue 由 FEScene::onFrameEnd 统一清除,此处只清空局部更新列表
        _updates.clear();
    }

    void    GroupNode::addUpdateNode(Node node,size_t offset)
    {
        /// 不在此处丢弃更新:一旦 _updates 超过 MAX_LOCAL_UPDATE,
        /// isLocalUpdate() 会返回 false,由 updateInstanceLocal 改走整组更新;
        /// 直接丢弃会让对应节点一直停留在旧实例数据上
        auto    itr =   std::lower_bound(_updates.begin(), _updates.end(), node,[](const GroupNode::NodeUpdate& left,const Node& right)
        {
            return  left.node.get() < right.get();
        });
        if (itr != _updates.end() && (*itr).node == node)
            return;
        /// 必须按序插入,否则 lower_bound 的有序前提被破坏,查重失效
        _updates.insert(itr,{node,uint(offset)});
    }
    uint8*  GroupNode::copyPartial(const uints& indexs,uint stride,BufferCopys& regions,const uint8*pStart,uint8* pDst)
    {
        /// 与 updateInstanceLocal/updateInstanceBSphere 的 count 统计保持一致:
        /// 只有走局部更新路径的组才写入局部暂存区。
        /// 否则整组更新(_updates.size() >= _objects.size())的组也会被写入,
        /// 导致暂存区越界(WebGPU 验证层直接 panic: copy overrun)
        if (!isLocalUpdate())
            return  pDst;
        FEInstance  inst    =   {};
        uint8*      pSrc    =   (uint8*)&inst;
        for (auto& uData: _updates)
        {   
            /// 节点在整个大数组中的偏移量
            uint    instIdx =   start() + uData.offset;
            auto&   node    =   uData.node;
            /// 实例材质下标按节点所在材质槽取;-1 表示走老路径
            auto    slot    =   materialSlot(node->material());

            inst._color         =   node->color();
            inst._renderBits    =   node->renderBits().data();
            inst._matId         =   (slot != nullptr && slot->_mat != nullptr) ? slot->_mat->matId() : -1;

            inst.setTransform(node->globalFETransform());
            inst.setAabb(node->globalAabb());
            inst.setInstance(instIdx);
            /// 保存要拷贝的目标位置
            BufferCopy  copy;
            copy.srcOffset  =   pDst - pStart;
            copy.dstOffset  =   (instIdx * stride);
            copy.size       =   stride;
            regions.emplace_back(copy);
            for (auto index: indexs)
            {
                auto    nByte   =   FEInstanceHelper::instanceInputs[index].bytes;
                memcpy(pDst,pSrc + FEInstanceHelper::offsets[index],nByte);
                pDst    +=  nByte;
            }
        }
        return  pDst;
    }

    uint8*  GroupNode::copyFull(const uints& indexs,uint startInst,uint8* pDst,uint removeFlagBits)
    {
        FEInstance  inst    =   {};
        uint8*      pSrc    =   (uint8*)&inst;
        /// 逐材质槽输出:槽内实例连续,实例下标 = 组起始 + 槽内偏移
        for (auto& slot : _mats)
        {
            /// 实例材质下标:一个槽共用一个材质,循环外取一次
            const   int matId   =   (slot._mat != nullptr) ? slot._mat->matId() : -1;
            for (uint32 i = 0; i < slot._instCount; ++ i)
            {
                auto&   node    =   _objects[slot._instBegin + i];
                inst._color         =   node->color();
                inst._renderBits    =   node->renderBits().data();
                inst._matId         =   matId;
                inst.setTransform(node->globalFETransform());
                inst.setAabb(node->globalAabb());
                inst.setInstance(startInst + slot._instBegin + i);
                for (auto index: indexs)
                {
                    auto    nByte   =   FEInstanceHelper::instanceInputs[index].bytes;
                    memcpy(pDst,pSrc + FEInstanceHelper::offsets[index],nByte);
                    pDst    +=  nByte;
                }
                if (removeFlagBits)
                    node->flags().removeFlags(removeFlagBits);
            }
        }
        return  pDst;
    }

    FEFactoryRender::FEFactoryRender(FEContext& ctx)
        :FEFactory(ctx)
        ,_device(ctx.device())
    {
        _gpuCull    =   true;
    }

    FEFactoryRender::FEFactoryRender(const FEFactoryRender& other)
        :FEFactory(other)
        ,_device(other._device)
        ,_key(other._key)
        ,_usages(other._usages)
        ,_gpuCull(other._gpuCull)
        ,_minVisiblePixels(other._minVisiblePixels)
        ,_resident(other._resident)
    {
    }

    FEFactoryRender::~FEFactoryRender()
    {
        destroy();
    }

    Materials   FEFactoryRender::getOrCreateCullMaterials(Camera camera)
    {
        Materials   result;
        result.reserve(_groupNode.size());
        /// 裁剪材质逐材质槽一份:裁剪区间与计数都按槽计
        for (auto grp : _groupNode)
        {
            for (auto& slot : grp->materials())
            {
                if (slot._cullMat == nullptr)
                    slot._cullMat   =   createCullMaterial(grp,slot,camera);
                else
                    updateCullMaterial(grp,slot,camera);
                if (slot._cullMat)
                    result.push_back(slot._cullMat);
            }
        }
        return  result;
    }

    Materials   FEFactoryRender::getOrCreateShadowCullMaterials(uint32 cascade,Camera camera,const float4& lodPos)
    {
        Materials   result;
        if (cascade >= SHADOW_CULL_COUNT)
            return  result;
        result.reserve(_groupNode.size());
        for (auto grp : _groupNode)
        {
            for (auto& slot : grp->materials())
            {
                if (slot._cullMatShadow[cascade] == nullptr)
                    slot._cullMatShadow[cascade]    =   createShadowCullMaterial(grp,slot,cascade,camera,lodPos);
                else
                    updateShadowCullMaterial(grp,slot,cascade,camera,lodPos);
                if (slot._cullMatShadow[cascade])
                    result.push_back(slot._cullMatShadow[cascade]);
            }
        }
        return  result;
    }

    bool    FEFactoryRender::supportGPUCull() const
    {
        if (!_gpuCull)
            return  false;
        /// WebGPU 后端的 WGGPUBuffer 用 staging buffer 实现 lock/unlock,
        /// staging 是 CPU 端内存,compute shader 写入 GPU buffer 后 staging 不会更新。
        /// cullCount() -> gpu2cpu() -> lock() 读到的是 staging 旧值(通常为 0),
        /// 导致 clippedCount=0、所有实例被错误剔除、模型不可见。
        /// 在实现正确的 GPU→CPU 回读(mapAsync + copy-to-staging)之前,禁用 GPU 裁剪,
        /// 回退到 cmdCount() 全量绘制(_indirectClip 已由 buildIndirect 填充全部命令)。
        if (_device.supportWGSLShaders())
            return  false;
        else
            return  flagBitsVBO()!= nullptr;
    }

    size_t  FEFactoryRender::addNode(Node node)
    {
        uint    cnt =   countNode(node);
        Nodes   results;
        results.reserve(cnt);
        collectNode(node,results);
        return  addNodesImpl(results);
    }
    size_t  FEFactoryRender::addNodes(Nodes& nodes)
    {
        uint    cnt =   0;
        Nodes   results;
        for (auto node : nodes)
        {
            cnt +=  countNode(node);
        }
        results.reserve(cnt);
        for (auto node : nodes)
        {
            collectNode(node,results);
        }
        return  addNodesImpl(results);
    }

    size_t  FEFactoryRender::addNodesFlat(Nodes::iterator nBegin,Nodes::iterator nEnd)
    {
        Nodes   results(nBegin,nEnd);
        return  addNodesImpl(results);
    }

    size_t  FEFactoryRender::addNodesImpl(Nodes& nodes)
    {
        size_t  result  =   0;
        /// <summary>
        /// 按组键稳定分桶
        /// 1. 输入节点按树序(创建序)到达,分桶不改变桶内相对顺序;
        /// 2. 组键相同的材质共用一条母版管线,先按组键聚拢再交给组,
        ///    由组内再按材质切出材质槽
        /// </summary>
        struct  Bucket
        {
            /// <summary>
            /// 该桶对应的组键
            /// </summary>
            GroupKey    _key;
            /// <summary>
            /// 该组键下的节点(保持输入顺序)
            /// </summary>
            Nodes       _nodes;
        };
        /// <summary>
        /// 组键到桶下标的映射
        /// </summary>
        using   BucketIndex =   std::map<GroupKey,size_t>;
        /// <summary>
        /// 组键桶列表
        /// </summary>
        using   Buckets     =   std::vector<Bucket>;
        BucketIndex bucketOf;
        Buckets     buckets;
        for (auto& node : nodes)
        {
            Material    mat =   node->material();
            assert(mat != nullptr);
            const   GroupKey    key =   groupKeyOf(mat);
            auto    itr =   bucketOf.find(key);
            if (itr == bucketOf.end())
            {
                itr =   bucketOf.emplace(key,buckets.size()).first;
                buckets.push_back({key,{}});
            }
            buckets[itr->second]._nodes.emplace_back(node);
        }
        for (auto& bucket : buckets)
        {
            GroupNode*  pGroup  =   queryOrCreateGroup(bucket._key);
            if (pGroup == nullptr)
                continue;
            result  +=  pGroup->addNodes(bucket._nodes.begin(),bucket._nodes.end());
        }
        if (result)
            flags().addFlag(FENode::FLAG_ADD_CHILD);
        return  result;
    }

    size_t  FEFactoryRender::removeNode(Node node)
    {
        auto    mat     =   node->material();
        if (mat == nullptr)
            return  0;
        Mesh    mesh    =   node->mesh(); 
        if (mesh == nullptr)
            return  0;
        GroupNode*  group   =   queryGroup(mat);
        if (group == nullptr)
            return  0;
        const   size_t  result  =   group->removeNode(node);
        if (result > 0)
            flags().addFlag(FENode::FLAG_REMOVE_CHILD);
        return  result;
    }

    size_t  FEFactoryRender::removeNodes(const Nodes& nodes) 
    {
        /// 排序会改变元素顺序,复制一份,避免修改调用方传入的数据
        Nodes   deletes =   nodes;
        std::sort(deletes.begin(),deletes.end(),[](const Node& left,const Node& right)
        {
            return  left->material().get() < right->material().get();
        });
        return  removeNodesSorted(deletes);
    }

    size_t  FEFactoryRender::removeNodesSorted(const Nodes& nodes)
    {
        size_t      result  =   0;
        /// 本批移除涉及的 mesh(自动去重),整批结束后再统一判断归属
        MeshUSet    meshes;
        /// 入参按材质有序:同一材质的连续区段一次性从组里摘除。
        /// 逐节点摘除会每删一个就重建一次组内材质槽,大批量移除会退化为平方复杂度
        for (size_t i = 0; i < nodes.size(); )
        {
            auto    mat =   nodes[i]->material();
            size_t  end =   i + 1;
            while (end < nodes.size() && nodes[end]->material() == mat)
                ++ end;
            if (mat != nullptr)
            {
                GroupNode*  pGroup  =   queryGroup(mat);
                if (pGroup != nullptr)
                {
                    Nodes   run;
                    run.reserve(end - i);
                    for (size_t k = i; k < end; ++ k)
                    {
                        if (pGroup->containsNode(nodes[k]))
                            run.emplace_back(nodes[k]);
                    }
                    if (!run.empty())
                    {
                        result  +=  pGroup->removeNodes(run);
                        for (auto& node : run)
                        {
                            if (node->mesh() != nullptr)
                                meshes.insert(node->mesh());
                        }
                    }
                }
            }
            i   =   end;
        }
        /// mesh 已不再被本工厂任何节点使用时,交还图元归属,
        /// 否则后续以独立工厂模式分派会误判为"仍被占用"
        for (auto& mesh : meshes)
        {
            if (!holdsMesh(mesh))
                releaseMesh(mesh);
        }
        if (result)
            flags().addFlag(FENode::FLAG_REMOVE_CHILD);
        return  result;
    }

    size_t  FEFactoryRender::nodePropChanged(Node node)
    {
        auto    grp =   queryGroup(node->material());
        if (grp == nullptr || !grp->containsNode(node))
            return  0;
        auto    result  =   grp->nodePropChanged(node);
        if (result)
            flags().addFlag(FLAG_NEEDS_UPDATE);
        return  result;
            
    }

    bool    FEFactoryRender::holdsMesh(Mesh mesh) const
    {
        if (mesh == nullptr)
            return  false;
        for (auto& grp : _groupNode)
        {
            for (auto& obj : grp->_objects)
            {
                if (obj->mesh() == mesh)
                    return  true;
            }
        }
        return  false;
    }

    void    FEFactoryRender::releaseMesh(Mesh mesh)
    {
        if (mesh == nullptr)
            return;
        for (auto pri : mesh->primitives())
        {
            /// 只交还仍归本工厂的,避免误清其它工厂的占用标记
            if (pri->factory().get() == this)
                pri->setFactory(nullptr);
        }
    }

    bool    FEFactoryRender::holdsNode(Node node) const
    {
        if (node == nullptr)
            return  false;
        for (auto& grp : _groupNode)
        {
            if (grp->containsNode(node))
                return  true;
        }
        return  false;
    }

    void    FEFactoryRender::update(CMDPtr cmd)
    {
        if (!flags().hasFlag(FLAG_VISIBLE))
            return;
        updateImpl(cmd);
    }

    bool    FEFactoryRender::isTransparent() const
    {
        for (auto& grp : _groupNode)
        {
            for (auto& slot : grp->materials())
            {
                if (slot._mat != nullptr && slot._mat->isTransparent())
                    return  true;
            }
        }
        return  false;
    }

    bool    FEFactoryRender::hasTransmissionMaterial() const
    {
        for (auto& grp : _groupNode)
        {
            for (auto& slot : grp->materials())
            {
                if (slot._mat != nullptr && slot._mat->isTransmission())
                    return  true;
            }
        }
        return  false;
    }

    void    FEFactoryRender::render(CMDPtr cmd,const FERenderPassInfo& pass)
    {
        /// 不可见工厂不参与绘制(update 已经跳过,render 也必须跳过,
        /// 否则会使用未构建的 VBO/实例缓冲与陈旧绘制计数绘制,导致崩溃)
        if (!flags().hasFlag(FLAG_VISIBLE))
            return;
        if (_groupNode.empty())
            return;
        /// 工厂被摘空(所有组均无节点,如变体二次切换后的旧工厂)时
        /// VBO/IBO 均为空,绑定会空指针崩溃,直接跳过
        {
            bool    hasNodes    =   false;
            for (auto& var : _groupNode)
            {
                if (!var->_objects.empty())
                {
                    hasNodes    =   true;
                    break;
                }
            }
            if (!hasNodes)
                return;
        }
        /// 材质由节点自身决定,趟只决定"用该材质的哪条管线":
        /// 这里不预绑定母版管线,交给第一次实际绘制按趟状态选择
        FEGPipeline*    pl  =   nullptr;

        for (auto& var: _vboVertexs)
        {
            cmd->bindVBO(var._binding,uint(var._vbos.size()),var._vbos,{});
        }
        for (auto& var: _vboInstances)
        {
            cmd->bindVBO(var._binding,uint(var._vbos.size()),var._vbos,{});
        }
        switch(_key._drawType)
        {
        case EDrawType::DRAW_ELEMENT_UINT8:
            /// 8 位索引只是存储形式,IBO 里写入的是展开后的 16 位索引
            cmd->bindIBO(_ibo,0,FEIndexType::INDEX_UINT16);
            break;
        case EDrawType::DRAW_ELEMENT_UINT16:
            cmd->bindIBO(_ibo,0,FEIndexType::INDEX_UINT16);
            break;
        case EDrawType::DRAW_ELEMENT_UINT32:
            cmd->bindIBO(_ibo,0,FEIndexType::INDEX_UINT32);
            break;
        }
        bool    gpuCull     =   pass._gpuCull && supportGPUCull();
        bool    isArray     =   _key._drawType == EDrawType::DRAW_ARRAY;
        /// 阴影趟按级联取自己的裁剪结果:每级视锥不同,
        /// 与主相机的结果不可互换
        const   bool    shadowCull  =   pass._cullCascade >= 0
                                    &&  pass._cullCascade < int(SHADOW_CULL_COUNT);
        const   uint32  cascade     =   shadowCull ? uint32(pass._cullCascade) : 0;
        /// <summary>
        /// 队列筛选:材质只报告自身队列值,批次顺序由 RENDER_QUEUE_SEGMENTS 统一决定
        /// </summary>
        auto    drawGroups  =   [&](uint queueBegin,uint queueEnd)
        {
            if (queueBegin >= queueEnd)
                return;
#if FE_MULTI_PASS_ENABLED
            const   FEPipelineKey   plKey   =   pass.pipelineKey();
#endif
            for (auto& grp : _groupNode)
            {
                /// 组内逐材质槽绘制:同键材质共用母版管线,但描述符集与
                /// 命令区间各自独立,必须逐槽绑定后只画本槽的命令
                for (auto& slot : grp->materials())
                {
                    auto    mat         =   slot._mat;
                    if (mat == nullptr)
                        continue;
                    const   uint    queue   =   mat->renderQueue();
                    if (queue < queueBegin || queue >= queueEnd)
                        continue;
                    /// 趟可携带覆盖材质(如选中描边材质),否则用节点自身材质;
                    /// 材质自己决定本趟用哪条管线,不支持该趟时返回空,本组跳过。
                    FEMaterial* dm  =   mat.get();
#if FE_MULTI_PASS_ENABLED
                    if (pass._materialDesc != nullptr && pass._materialDesc->_material != nullptr)
                        dm  =   pass._materialDesc->_material;
                    auto    grpPl   =   (pass._materialDesc != nullptr)
                                        ?   dm->pipelineForPass(_key._primitive,*pass._materialDesc)
                                        :   mat->pipeline(_key._primitive,plKey);
#else
                    /// 多趟冻结:趟覆盖材质、趟管线变体、材质状态变体一律不生效,
                    /// 整组统一用母版管线绘制。出现被忽略的覆盖时记一次告警,
                    /// 便于确认没有效果依赖被静默断开
                    if (pass._materialDesc != nullptr || !(dm->renderState() == FEMaterialState()))
                    {
                        static  AtomicBool  warned  =   false;
                        if (!warned.exchange(true))
                            ctx().log().warning("FEFactoryRender::render: 多趟已冻结(FE_MULTI_PASS_ENABLED=0),趟覆盖与材质状态变体被忽略");
                    }
                    auto    grpPl   =   mat->pipeline(_key._primitive);
#endif
                    auto    gpl     =   (grpPl != nullptr) ? grpPl->as<FEGPipeline>() : nullptr;
                    if (gpl == nullptr)
                    {
                        continue;
                    }
                    if (gpl != pl)
                    {
                        pl  =   gpl;
                        cmd->bindPipeline(pl);
                    }
                    /// 动态状态按材质逐组下发:同一管线可能被不同材质状态复用
                    dm->appDynamicState(cmd,_key._primitive);
                    /// 趟状态里的光栅/深度覆盖项在材质动态状态之后重新下发
#if FE_MULTI_PASS_ENABLED
                    if (pass._materialDesc != nullptr)
                    {
                        const   FEPassState&    st      =   pass._materialDesc->_state;
                        if (st._cullMode >= 0)
                            cmd->setCullMode(CullMode(st._cullMode));
                        cmd->setDepthTest(st._depthTest);
                        cmd->setDepthWrite(st._depthWrite);
                        if (st._depthCompare != FEDC_INHERIT)
                            cmd->setDepthCompare(st._depthCompare);
                        if (st._depthBias)
                            cmd->setDepthBias(true,st._depthBiasConstant,st._depthBiasSlope,st._depthBiasClamp);
                        if (st._stencil._enable)
                            cmd->setStencil(st._stencil);
                    }
#endif
                    /// 描述符集由材质自己绑定:材质资源 + 趟级全局集
                    dm->bind(cmd,pass._bindings,pl);
                    /// 本槽命令在总命令缓冲中的位置:组起始 + 槽内偏移
                    uint64  offset      =   (grp->cmdOffset() + slot._cmdBegin) * sizeof(FECmdIndex);
                    /// 本趟使用的裁剪材质与裁剪命令缓冲:主趟与阴影各级互不共用
                    Material    cullMat =   shadowCull ? slot._cullMatShadow[cascade] : slot._cullMat;
                    ITO         clipBuf =   shadowCull ? _indirectClipShadow[cascade]  : _indirectClip;
                    /// GPU 裁剪时命令数由 GPU 计数器给出,不再回读 CPU:
                    /// compute shader 把通过裁剪的命令从 offset 起紧凑写入裁剪缓冲,
                    /// 并把条数 atomicAdd 到 _cullResult.clippedCount(每槽建一个裁剪材质)
                    if (gpuCull && cullMat != nullptr)
                    {
                        uint    maxCmd      =   slot._cmdCount;
                        if (maxCmd == 0)
                            continue;
                        auto    cull        =   cullMat->as<FEMaterialCull>();
                        ITO     countBuf    =   cull->_cullResult._gpu;
                        if (isArray)
                            cmd->drawArrayIndirectCount(clipBuf,  offset,countBuf,0,maxCmd,sizeof(FECmdIndex));
                        else
                            cmd->drawIndexedIndirectCount(clipBuf,offset,countBuf,0,maxCmd,sizeof(FECmdIndex));
                        continue;
                    }
                    /// 主趟无裁剪材质时退回 CPU 回读的命令数;阴影级联没有 CPU
                    /// 回读路径,直接退回全量命令缓冲
                    uint    nCmd        =   (gpuCull && !shadowCull) ? grp->cullCount(slot) : slot._cmdCount;
                    if (nCmd == 0)
                        continue;
                    /// 关闭 GPU 裁剪时(clamp 为 0 或渲染探针等旁路相机)必须用完整
                    /// 命令缓冲:_indirectClip 只剩主相机上一帧裁剪通过的命令,
                    /// 直接按 cmdCount 读会取到缺失/错位的命令
                    auto    indirect    =   (gpuCull && !shadowCull) ? clipBuf : _indirectFull;
                    if (isArray)
                    {
                        cmd->drawArrayIndirect(indirect,    offset, nCmd,sizeof(FECmdIndex));
                    }
                    else
                    {
                        cmd->drawIndexedIndirect(indirect,  offset, nCmd,sizeof(FECmdIndex));
                    }
                }
            }
        };
        /// 按段表从前往后逐段绘制:段内保持 _groupNode 顺序,段间保证
        /// 不透明→透射→混合;趟再用 [queueMin,queueMax) 裁一次区间
        for (uint32 i = 0; i < RENDER_QUEUE_SEGMENT_COUNT; ++i)
        {
            const   uint    begin   =   RENDER_QUEUE_SEGMENTS[i]._begin > pass._queueMin ?   RENDER_QUEUE_SEGMENTS[i]._begin : pass._queueMin;
            const   uint    end     =   RENDER_QUEUE_SEGMENTS[i]._end < pass._queueMax   ?   RENDER_QUEUE_SEGMENTS[i]._end   : pass._queueMax;
            drawGroups(begin,end);
        }
    }

    void    FEFactoryRender::bindMaterial(CMDPtr cmd,FEMaterial* mat,EPrimitive pri)
    {
        if  (cmd == nullptr || mat == nullptr)
            return;
        auto    pl  =   mat->pipeline(pri);
        if  (pl == nullptr)
            return;
        auto    gpl =   pl->as<FEGPipeline>();
        if  (gpl == nullptr)
            return;
        /// 统一走材质绑定入口:push 集由材质推送,避免把 nullptr 描述符集交给后端
        mat->bind(cmd,nullptr,gpl);
    }

    void    FEFactoryRender::destroy()
    {
        /// 交还图元归属;工厂销毁后这些组不再绘制,材质占用的 SSBO/纹理段一并交回
        for (auto& grp : _groupNode)
        {
            for (auto& slot : grp->materials())
            {
                if (slot._mat != nullptr)
                    slot._mat->releaseByGroup(grp.get());
            }
            for (auto& obj : grp->_objects)
                releaseMesh(obj->mesh());
        }
        _groupNode.clear();
        _vboVertexs.clear();
        _vboInstances.clear();
        _ibo            =   nullptr;
        _indirectClip   =   nullptr;
        for (uint i = 0; i < SHADOW_CULL_COUNT; ++i)
            _indirectClipShadow[i]  =   nullptr;
        _indirectFull   =   nullptr;
        _vboSphere      =   nullptr;
        _vboLod         =   nullptr;
        _vboCmdLod      =   nullptr;
        /// 派生类释放自有资源
        onDestroy();
    }
    void    FEFactoryRender::clearFlagBits()
    {
        /// 只清渲染组自身标记与局部更新列表;
        /// 节点 ModifyValue 由 FEScene::onFrameEnd 帧级统一清除
        for (auto& var : _groupNode)
        {
            var->resetFlags();
            var->clearUpdates();
        }
    }

    void    FEFactoryRender::updateImpl(CMDPtr cmd)
    {
        UNUSED(cmd);
        if (_groupNode.empty())
            return;

        bool    needUpdateVBO   =   false;
        bool    needUpdateInst  =   false;
        /// 如果需要更新instance,系统中有可能有多个instance 数据;
        /// 例如矩阵，例如状态Instance ，例如颜色Instance,例如lodIndex
        /// 有可能同时更新多个binding
        /// slots 保存了哪些slot需要更新,从而知道更新哪些bingding
        uint    slots           =   0;
        /// 计算更新状态
        for (auto& var : _groupNode)
        {
            /// 裁剪结果按帧失效,render 的多个趟复用同一次 GPU→CPU 回读
            var->invalidateCullCount();

            auto&   flg =   var->flags();
            /// 增删节点或 mesh 变化需要重建顶点/索引/实例/间接命令
            needUpdateVBO   |=  flg.hasFlag(FENode::FLAG_ADD_CHILD)
                            ||  flg.hasFlag(FENode::FLAG_REMOVE_CHILD)
                            ||  flg.hasFlag(FENode::FLAG_PROP_MESH);
            if (flg.hasFlag(FENode::FLAG_PROP_ROT) || flg.hasFlag(FENode::FLAG_PROP_TRANS) || flg.hasFlag(FENode::FLAG_PROP_SCALE))
            {
                needUpdateInst  =   true;
                slots   |=  instTransSlots;
            }
            if (flg.hasFlag(FENode::FLAG_PROP_COLOR))
            {
                needUpdateInst  =   true;
                slots   |=  instColorSlots;
            }
            if (flg.hasFlag(FENode::FLAG_PROP_STATE))
            {
                needUpdateInst  =   true;
                slots   |=  instStateSlots;
            }
        }
        /// 运行期替换 LOD(FEPrimitive::setLod 通知)需要重建
        /// LOD 大缓冲以及每条命令的 LOD 偏移
        if (flags().hasFlag(FLAG_LOD_CHANGED))
        {
            flags().removeFlag(FLAG_LOD_CHANGED);
            needUpdateVBO   =   true;
        }
        if (needUpdateVBO)
        {
            /// 整厂重建会产生多段 CPU→GPU 上传(顶点/索引/实例/包围球/间接命令),
            /// 合并成一次传输提交,避免每段各建一次 cmd+fence 并各自等待完成
            beginCopys();
            MeshUSet    meshSet;
            collectMesh(meshSet,_groupNode);
            _vboVertexs     =   buildVertexVBOs(meshSet);
            _ibo            =   buildVertexIBO(meshSet);
            _vboInstances   =   buildInstanceVBOs();
            _vboSphere      =   buildSphereVBO();
            /// 间接命令与 WGSL 绘制项都依赖本帧最新的实例布局
            buildIndirect(_indirectFull,_indirectClip);
            commitCopys();
        }
        /// 只是更新instance,优化处理
        else if(needUpdateInst) 
        {
            updateInstanceLocal(slots);
            updateInstanceBSphere();
        }
    }

    VBinds  FEFactoryRender::buildVertexVBOs(MeshUSet& meshSet)
    {
        if (meshSet.empty())
            return  {};
        Material    mat     =   _groupNode.front()->material();
        auto        pl      =   mat->pipeline(_key._primitive)->as<FEGPipeline>();
        auto&       binds   =   pl->cInfo()._binds;
        VBinds      vboCPUs;

        for (auto& bind : binds)
        {
            if (bind.inputRate == V_INPUT_INSTANCE)
                continue;
            /// 交错布局必须按管线声明驱动:
            /// 每条记录按 binding.stride 排布,属性写在声明的位置(input.offset),
            /// mesh 缺失的声明属性(如 helmet 无 TEXCOORD1)与声明间隙以 0 填充
            VBO     cpuVBO  =   buildBuffer(meshSet,bind);
            assert(cpuVBO != nullptr);
            if (cpuVBO == nullptr)
                continue;
            VBind   vBind   =   {};
            vBind._vbos.push_back(cpuVBO);
            vBind._binding  =   bind.binding;
            vboCPUs.emplace_back(vBind);
        }
        VBinds      vboGPUs(vboCPUs.size());
        for (size_t i = 0; i < vboCPUs.size(); i++)
        {
            vboGPUs[i]._binding =   vboCPUs[i]._binding;
            for (size_t v = 0; v < vboCPUs[i]._vbos.size(); ++v)
            {
                auto    cpu     =   vboCPUs[i]._vbos[v];
                auto    gpu     =   _device.createVBO();
                gpu->create({cpu->cInfo()._length,DEVICE_DEFAULT_BIT});
                vboGPUs[i]._vbos.emplace_back(gpu);
            }
        }
        /// 更新每一个mesh数据在整个大缓冲区中的偏移
        uint    nCount  =   0;
        for (auto var : meshSet)
        {
            auto&   buffers =   var->buffers();
            auto&   buffer  =   buffers.front();
            
            auto&   pris    =   var->primitives();
            for (auto pri : pris)
            {
                if(pri->type() == _key._drawType && pri->primitive() == _key._primitive)
                {
                    pri->setFactory(this);
                    pri->setVertexOffset(nCount);
                }
            }
            /// 设置mesh 所属工厂
            nCount  +=  buffer.count();
        }
        /// 拷贝数据到显卡
        copyVBinds(vboCPUs,vboGPUs);
        return  vboGPUs;
    }

    IBO     FEFactoryRender::buildVertexIBO(MeshUSet& meshSet)
    {
        LodInfs     lodInfos;
        IndexCounts count   =   indexCount(meshSet,_key._primitive);
        /// <summary>
        /// 按 IBO/顶点流写入顺序为带 LOD 的图元分配偏移(第 n 个带 LOD 图元 = n*4),
        /// 并收集固定 4 项 LOD 数据;没有 LOD 的图元偏移置 -1,不占用 LOD 数据。
        /// LOD 与是否索引绘制无关:非索引图元的 LOD 用顶点区间表达(shader 只对
        /// 命令的 first/count 做 start 累加与 count 覆盖),其 start/count 与命令
        /// 字段同单位。偏移挂在图元上、会跨重建保留,所以这段记账必须在
        /// "无索引数据"的提前返回之前完成,否则会残留上一次构建的偏移
        /// </summary>
        {
            uint    lodIdx  =   0;
            for (auto var : meshSet)
            {
                for (auto srcPri: var->primitives())
                {
                    if (srcPri->primitive() != _key._primitive)
                        continue;
                    auto    lod =   srcPri->lod();
                    if (lod == nullptr)
                    {
                        srcPri->setLodOffset(-1);
                        continue;
                    }
                    /// 图元自身的几何总量:索引绘制取索引数,非索引绘制取顶点数
                    /// (与 applyLod 写回的命令 count 同单位,保证越界校验有效)
                    uint    total   =   0;
                    switch (_key._drawType)
                    {
                    case FE::DRAW_ARRAY:
                        /// 非索引绘制按顶点数校验:LOD 的 start/count 即顶点区间
                        total   =   srcPri->as<FEDrawArray>()->count();
                        break;
                    case FE::DRAW_ELEMENT_UINT8:
                        total   =   srcPri->as<FEDrawElementUint8>()->count();
                        break;
                    case FE::DRAW_ELEMENT_UINT16:
                        total   =   srcPri->as<FEDrawElementUint16>()->count();
                        break;
                    case FE::DRAW_ELEMENT_UINT32:
                        total   =   srcPri->as<FEDrawElementUint32>()->count();
                        break;
                    default:
                        break;
                    }
                    if (!lod->valid(total))
                    {
                        /// 坏 LOD 数据按无 LOD 处理,避免命令 count 被清零或越界读 IBO
                        ctx().log().error("FEFactoryRender: invalid lod data (mesh %p, primitive %d, total %u), treat as no lod"
                                         ,(const void*)var.get(),int(_key._primitive),total);
                        srcPri->setLodOffset(-1);
                        continue;
                    }
                    srcPri->setLodOffset(int(lodIdx * 4));
                    for (uint i = 0; i < 4; ++ i)
                    {
                        LodInf  inf =   {};
                        inf.start   =   lod->_lod[i].start;
                        inf.count   =   lod->_lod[i].count;
                        inf.dist    =   lod->_lod[i].dist;
                        lodInfos.emplace_back(inf);
                    }
                    ++ lodIdx;
                }
            }
        }
        /// 没有任何带 LOD 的图元时仍提供一个空块,保证 binding 6 始终有合法资源
        if (lodInfos.empty())
            lodInfos.assign(4,LodInf{});
        /// 非索引绘制本来就没有索引表;索引数据为空时也不创建空 IBO。
        /// LOD 数据已在上面写定,这里只是不分配 IBO,不影响 LOD 记账
        if (_key._drawType == FE::DRAW_ARRAY || count._bytes == 0)
        {
            _vboLod =   buildLodVBO(lodInfos.data(),uint64(lodInfos.size()) * sizeof(LodInf));
            return  nullptr;
        }
        IBO     cpu     =   _device.createIBO();
        if(!cpu->create({count._bytes,HOST_VISIBLE_BIT}))
        {
            _vboLod =   nullptr;
            return  nullptr;
        }
        uint8*  pDst    =   (uint8*)cpu->lock(count._bytes,0);
        uint    offset  =   0;
        switch (_key._drawType)
        {
        case FE::DRAW_ARRAY:
            break;
        case FE::DRAW_ELEMENT_UINT8:
            for (auto var : meshSet)
            {
                for (auto srcPri: var->primitives())
                {
                    if (srcPri->primitive() != _key._primitive)
                        continue;
                    auto    pri =   srcPri->as<FEDrawElementUint8>();
                    uint32  cnt =   pri->copyIndexTo<uint16>((uint16*)pDst,count._indices);
                    /// 写游标按 4 字节对齐前进,记录的 indexOffset 必须按同一对齐换算,
                    /// 否则奇数 count 图元之后的所有图元索引整体错位(渲染出垃圾三角形)
                    uint    adv =   FE::alignUp<uint>(cnt * sizeof(uint16),4);
                    pDst        +=  adv;
                    pri->setIndexOffset(offset);
                    offset      +=  adv / sizeof(uint16);
                }
            }
            break;
        case FE::DRAW_ELEMENT_UINT16:
            for (auto var : meshSet)
            {
                for (auto srcPri: var->primitives())
                {
                    if (srcPri->primitive() != _key._primitive)
                        continue;
                    auto    pri =   srcPri->as<FEDrawElementUint16>();
                    uint32  cnt =   pri->copyIndexTo<uint16>((uint16*)pDst,count._indices);
                    /// 同 uint8 路径:写入位置与 indexOffset 必须按同一对齐规则推进
                    uint    adv =   FE::alignUp<uint>(cnt * sizeof(uint16),4);
                    pDst        +=  adv;
                    pri->setIndexOffset(offset);
                    offset      +=  adv / sizeof(uint16);
                }
            }
            break;
        case FE::DRAW_ELEMENT_UINT32:
            for (auto var : meshSet)
            {
                for (auto srcPri: var->primitives())
                {
                    if (srcPri->primitive() != _key._primitive)
                        continue;
                    auto    pri =   srcPri->as<FEDrawElementUint32>();
                    uint32  cnt =   pri->copyIndexTo<uint32>((uint32*)pDst,count._indices);
                    pDst        +=  cnt * 4;
                    pri->setIndexOffset(offset);
                    offset      +=  cnt;
                }
            }
            break;
        default:
            break;
        }
        cpu->unlock();

        IBO     gpu     =   _device.createIBO();

        gpu->create({cpu->cInfo()._length, DEVICE_DEFAULT_BIT}); 

        _vboLod     =   buildLodVBO(lodInfos.data(),uint64(lodInfos.size()) * sizeof(LodInf));

        /// 索引缓冲上传同样走拷贝批处理(重建时与顶点/实例上传合并为一次提交)
        submitCopy(cpu,gpu,cpu->cInfo()._length,0,0);
        return  gpu;
    }

    VBO     FEFactoryRender::buildLodVBO(const void* data,uint64 length)
    {
        if (length == 0 || data == nullptr)
            return  nullptr;
        VBO     vboCPU  =   _device.createVBO();
        VBO     vboGPU  =   _device.createVBO();
        vboCPU->create({length,HOST_VISIBLE_BIT});
        vboGPU->create({length,DEVICE_DEFAULT_BIT});
        uint8*  pDst    =   (uint8*)vboCPU->lock(length,0);
        memcpy(pDst,data,size_t(length));
        vboCPU->unlock();

        submitCopy(vboCPU,vboGPU,length,0,0);
        return  vboGPU;
    }

    inline  auto    offfetIndex(const InputDescs& inputs)
    {
        uints   indexs;
        for (auto& input: inputs)
        {
            for (size_t i = 0 ;i < sizeof(FEInstanceHelper::instanceInputs) / sizeof(FEInstanceHelper::instanceInputs[0]); ++ i )
            {
                if (input.slot == FEInstanceHelper::instanceInputs[i].slot)
                    indexs.push_back(uint(i));
            }
        }
        return  indexs;
    };
    inline  auto    offfetIndex(uint slot)
    {
        uints   indexs;
        for (size_t i = 0 ;i < sizeof(FEInstanceHelper::instanceInputs) / sizeof(FEInstanceHelper::instanceInputs[0]); ++ i )
        {
            if (slot == FEInstanceHelper::instanceInputs[i].slot)
                indexs.push_back(uint(i));
        }
        return  indexs;
    };

    /// <summary>
    /// 工厂键:在 mesh key 上折叠材质类型编号。
    /// 材质类型不同的节点必须进入不同工厂(着色器与参数布局不同),
    /// 同类型下的多个材质实例由工厂内的材质槽与实例 matId 区分
    /// </summary>
    static  uint64  factoryKeyOf(MeshKey key,Material mat)
    {
        if (mat != nullptr)
        {
            const   uint32  sig     =   mat->typeId();
            key._fmtSig ^=  uint16(sig ^ (sig >> 16));
        }
        return  key.value();
    }
    
    /// <summary>
    /// inputs中的slot 是否在slots bits中
    /// </summary>
    /// <param name="slots"></param>
    /// <param name="inputs"></param>
    /// <returns></returns>
    inline  bool    containSlot(uint slots,const InputDescs& inputs)
    {
        for (auto& input : inputs)
        {
            if (slots & input.slot)
                return  true;
        }
        return  false;
    }
    
    VBinds  FEFactoryRender::buildInstanceVBOs()
    {
        Material    mat     =   _groupNode.front()->material(); 
        auto        pl      =   mat->pipeline(_key._primitive)->as<FEGPipeline>();
        auto&       binds   =   pl->cInfo()._binds;
        if (binds.empty())
            return  {};
        /// instance数量
        uint32      count   =   0;
        for (auto& var : _groupNode)
        {
            var->setStart(count);
            count   +=  (uint32)var->_objects.size();
        }
        /// 工厂可能被摘空(如变体二次切换后旧工厂全部节点被移除),
        /// 0 实例不能创建 0 字节 VBO(vkCreateBuffer 要求 size>0)
        if (count == 0)
            return  {};
        VBinds      vboCPUs;
        /// 节点 ModifyValue 由 FEScene::onFrameEnd 帧级统一清除,这里不再顺带清除
        uint        flgBits =   0;
        for (auto& bind : binds)
        {   
            if (bind.inputRate == V_INPUT_VERTEX)
                continue;
            VBind       vBind       =   {};
            vBind._slots            =   0;
            for (auto& var: bind.inputs)
            {
                vBind._slots   |=   var.slot;
            }
            /// 找到需要更新属性的槽索引数组
            uints       indexs  =   offfetIndex(bind.inputs);
            /// 一个元素(顶点结构)的大小
            uint        stride  =   0;
            for (auto index : indexs)
            {
                stride  +=  FEInstanceHelper::instanceInputs[index].bytes;
            }
            uint64      length  =   count * stride;
            auto        vbo     =   _device.createVBO();
            vBind._vbos.emplace_back(vbo);
            vbo->create({length,HOST_VISIBLE_BIT});
            uint8*      pDst        =   (uint8*)vbo->lock(length,0);
            uint        instOffset  =   0;
            for (auto& var : _groupNode)
            {
                pDst        =   var->copyFull(indexs,instOffset,pDst,flgBits);
                instOffset  +=  (uint)var->_objects.size();
            }
            /// 只需要执行一次
            /// copyFull 中移除节点的标志
            flgBits =   0;

            vbo->unlock();
            vBind._binding  =   bind.binding;
            vboCPUs.emplace_back(vBind);
        }

        VBinds      vboGPUs(vboCPUs.size());
        for (size_t i = 0; i < vboCPUs.size(); i++)
        {
            vboGPUs[i]._binding =   vboCPUs[i]._binding;
            vboGPUs[i]._slots   =   vboCPUs[i]._slots;
            for (size_t v = 0; v < vboCPUs[i]._vbos.size(); ++v)
            {
                auto    cpu     =   vboCPUs[i]._vbos[v];
                auto    gpu     =   _device.createVBO();
                gpu->create({cpu->cInfo()._length,DEVICE_DEFAULT_BIT});
                vboGPUs[i]._vbos.emplace_back(gpu);
            }
        }
        if (vboGPUs.empty())
            return  {};
        copyVBinds(vboCPUs,vboGPUs);
        return  vboGPUs;
    }
    VBO     FEFactoryRender::buildSphereVBO()
    {
        /// instance数量
        uint32      count   =   0;
        for (auto& var : _groupNode)
        {
            var->setStart(count);
            count   +=  (uint32)var->_objects.size();
        }
        /// 同 buildInstanceVBOs:摘空的工厂不创建 0 字节 VBO
        if (count == 0)
            return  nullptr;
        VBO     vboCPU  =   _device.createVBO();
        VBO     vboGPU  =   _device.createVBO();
        /// 找到需要更新属性的槽索引数组
        uints       indexs  =   offfetIndex(IS_INSTANCE_BOUNDSPHERE);
        /// 一个元素(顶点结构)的大小
        uint        stride  =   0;
        for (auto index : indexs)
        {
            stride  +=  FEInstanceHelper::instanceInputs[index].bytes;
        }
        uint64      length  =   count * stride;
        vboGPU->create({length,DEVICE_DEFAULT_BIT});
        vboCPU->create({length,HOST_VISIBLE_BIT});
        uint8*      pDst        =   (uint8*)vboCPU->lock(length,0);
        uint        instOffset  =   0;
        for (auto& var : _groupNode)
        {
            pDst        =   var->copyFull(indexs,instOffset,pDst,0);
            instOffset  +=  (uint)var->_objects.size();
        }
        vboCPU->unlock();

        submitCopy(vboCPU,vboGPU,length,0,0);
        return  vboGPU;
    }

    bool    FEFactoryRender::calcPendingInstances(uint32& localCnt,uint32& grpCnt,uint32& grpInstCnt)
    {
        localCnt    =   0;
        grpCnt      =   0;
        grpInstCnt  =   0;
        for (auto& var : _groupNode)
        {
            if (!var->flags().containFlag(FENode::InstanceProps))
                continue;
            /// 未超过局部更新上限的组走局部路径,否则整组重写
            if (var->isLocalUpdate())
                localCnt    +=  (uint)var->_updates.size();
            else
            {
                ++grpCnt;
                grpInstCnt  +=  (uint)var->_objects.size();
            }
        }
        return  localCnt != 0 || grpCnt != 0;
    }

    void    FEFactoryRender::fillInstanceUpdates(const uints& indexs,uint stride,uint localCnt,
                                                 uint grpInstCnt,VBO staging,BufferCopys& regions,
                                                 uint removeFlagBits)
    {
        if (staging == nullptr)
            return;
        /// 暂存缓冲可能比本次数据更长(跨帧复用),按实际长度加锁
        uint64      length  =   staging->cInfo()._length;
        uint8*      pStart  =   (uint8*)staging->lock(length,0);
        if (pStart == nullptr)
            return;
        uint8*      pDst    =   pStart;
        if (localCnt != 0)
        {
            for (auto& var : _groupNode)
            {
                if (!var->flags().containFlag(FENode::InstanceProps))
                    continue;
                pDst    =   var->copyPartial(indexs,stride,regions,pStart,pDst);
            }
        }
        if (grpInstCnt != 0)
        {
            /// copyFull 中移除节点的标志,多个绑定只执行一次
            uint    flgBits =   removeFlagBits;
            for (auto& var : _groupNode)
            {
                if (!var->flags().containFlag(FENode::InstanceProps))
                    continue;
                if (var->isLocalUpdate())
                    continue;
                auto        pResult =   var->copyFull(indexs,var->start(),pDst,flgBits);
                BufferCopy  copy;
                copy.srcOffset  =   pDst - pStart;
                pDst            =   pResult;

                copy.dstOffset  =   (var->start() * stride);
                copy.size       =   (uint)(var->_objects.size() * stride);
                regions.emplace_back(copy);
                flgBits         =   0;
            }
        }
        staging->unlock();
    }

    VBO     FEFactoryRender::acquireStaging(uint64 length)
    {
        /// 不复用暂存缓冲:实例更新频率很低,缓存只会长期占用显存。
        /// 每次新建,由调用方在其作用域结束时释放
        VBO     vbo =   _device.createVBO();
        vbo->create({length,HOST_VISIBLE_BIT});
        return  vbo;
    }

    void    FEFactoryRender::updateInstanceLocal(uint slots)
    {
        Material    mat     =   _groupNode.front()->material();
        auto        pl      =   mat->pipeline(_key._primitive)->as<FEGPipeline>();
        auto&       binds   =   pl->cInfo()._binds;
        if (binds.empty())
            return;
        uint32      localCnt    =   0;
        uint32      grpCnt      =   0;
        uint32      grpInstCnt  =   0;
        if (!calcPendingInstances(localCnt,grpCnt,grpInstCnt))
            return;
        /// 局部更新:只写发生变化的那几条实例
        if (localCnt != 0)
        {
            VBinds      vboCPUs;
            vboCPUs.reserve(binds.size());
            for (auto& bind : binds)
            {
                if (bind.inputRate == V_INPUT_VERTEX)
                    continue;
                /// 如果要 bind,inputs 中 不在 slots 中,说明不需要更新
                if (!containSlot(slots,bind.inputs))
                    continue;
                uints       indexs  =   offfetIndex(bind.inputs);
                uint        stride  =   0;
                for (auto index : indexs)
                    stride  +=  FEInstanceHelper::instanceInputs[index].bytes;
                VBO         vbo     =   acquireStaging(localCnt * stride);
                BufferCopys regions;
                regions.reserve(localCnt);
                fillInstanceUpdates(indexs,stride,localCnt,0,vbo,regions,0);
                vboCPUs.emplace_back();
                auto&   vBind       =   vboCPUs.back();
                vBind._binding      =   bind.binding;
                vBind._vbos.emplace_back(vbo);
                vBind._regions.emplace_back(regions);
            }
            copyVBindsRegions(vboCPUs,_vboInstances);
        }
        /// 整组更新:超过局部更新上限的组整体重写
        if (grpInstCnt != 0)
        {
            VBinds      vboCPUs;
            vboCPUs.reserve(binds.size());
            for (auto& bind : binds)
            {
                if (bind.inputRate == V_INPUT_VERTEX)
                    continue;
                if (!containSlot(slots,bind.inputs))
                    continue;
                uints       indexs  =   offfetIndex(bind.inputs);
                uint        stride  =   0;
                for (auto index : indexs)
                    stride  +=  FEInstanceHelper::instanceInputs[index].bytes;
                VBO         vbo     =   acquireStaging(grpInstCnt * stride);
                BufferCopys regions;
                regions.reserve(grpCnt);
                fillInstanceUpdates(indexs,stride,0,grpInstCnt,vbo,regions,0);
                vboCPUs.emplace_back();
                auto&   vBind       =   vboCPUs.back();
                vBind._binding      =   bind.binding;
                vBind._vbos.emplace_back(vbo);
                vBind._regions.emplace_back(regions);
            }
            copyVBindsRegions(vboCPUs,_vboInstances);
        }
    }

    void    FEFactoryRender::updateInstanceBSphere()
    {
        Material    mat     =   _groupNode.front()->material();
        auto        pl      =   mat->pipeline(_key._primitive)->as<FEGPipeline>();
        auto&       binds   =   pl->cInfo()._binds;
        if (binds.empty() || _vboSphere == nullptr)
            return;
        uint32      localCnt    =   0;
        uint32      grpCnt      =   0;
        uint32      grpInstCnt  =   0;
        if (!calcPendingInstances(localCnt,grpCnt,grpInstCnt))
            return;
        uints       indexs  =   offfetIndex(IS_INSTANCE_BOUNDSPHERE);
        uint        stride  =   0;
        for (auto index : indexs)
            stride  +=  FEInstanceHelper::instanceInputs[index].bytes;
        if (localCnt != 0)
        {
            VBO         vbo =   acquireStaging(localCnt * stride);
            BufferCopys regions;
            regions.reserve(localCnt);
            fillInstanceUpdates(indexs,stride,localCnt,0,vbo,regions,0);
            copyBuffer(vbo,_vboSphere,regions);
        }
        if (grpInstCnt != 0)
        {
            VBO         vbo =   acquireStaging(grpInstCnt * stride);
            BufferCopys regions;
            regions.reserve(grpCnt);
            fillInstanceUpdates(indexs,stride,0,grpInstCnt,vbo,regions,0);
            copyBuffer(vbo,_vboSphere,regions);
        }
    }

    ITO     FEFactoryRender::buildIndirect(ITO&  gpuAll,ITO& gpuDraw)
    {
        uint32      cmdOffset   =   0;
        for (auto& var : _groupNode)
        {
            var->setCmdOffset(cmdOffset);
            /// 节点按(材质,节点)有序,命令又按节点顺序连续产生,
            /// 因此每个材质槽占一段连续的命令区间
            uint32  cmdBegin    =   0;
            for (auto& slot : var->materials())
            {
                uint    nCmd    =   0;
                for (uint32 i = 0; i < slot._instCount; ++ i)
                {
                    auto    mesh    =   var->_objects[slot._instBegin + i]->mesh();
                    auto&   pris    =   mesh->primitives();
                    for (auto& pri : pris)
                    {
                        if (pri->primitive() != _key._primitive)
                            continue;
                        else
                            ++nCmd;
                    }
                }
                slot._cmdBegin  =   cmdBegin;
                slot._cmdCount  =   nCmd;
                cmdBegin        +=  nCmd;
            }
            var->setCmdCount(cmdBegin);
            cmdOffset   +=  cmdBegin;
        }
        uint64      length  =   sizeof(FECmdIndex) * cmdOffset;
        /// 工厂被摘空时无间接命令,合法返回空(渲染按 cmdCount==0 跳过)
        if (length == 0)
        {
            _vboCmdLod  =   nullptr;
            for (uint i = 0; i < SHADOW_CULL_COUNT; ++i)
                _indirectClipShadow[i]  =   nullptr;
            return  nullptr;
        }

        ITO         cpuBuf  =   _device.createITO(); 
        ITO         gpuBuf  =   _device.createITO(); 
        ITO         gpuFull =   _device.createITO(); 
        cpuBuf->create({length, HOST_VISIBLE_BIT});
        gpuBuf->create({length, DEVICE_DEFAULT_BIT}); 
        gpuFull->create({length, DEVICE_DEFAULT_BIT}); 
        /// 每级阴影级联一份裁剪命令缓冲:内容完全由裁剪 compute 写入,
        /// 无需从 CPU 拷贝初始命令(未写入的尾部由绘制命令数截断)
        for (uint i = 0; i < SHADOW_CULL_COUNT; ++i)
        {
            _indirectClipShadow[i]  =   _device.createITO();
            _indirectClipShadow[i]->create({length, DEVICE_DEFAULT_BIT});
        }

        auto        pCmdIdx =   (FECmdIndex*)cpuBuf->lock(length,0);
        /// LOD 与图元同级:每条绘制命令对应一个图元的 LOD 起始下标
        std::vector<int>    lodOffsets;
        lodOffsets.reserve(cmdOffset);
        size_t      instId  =   0;
        size_t      cmdIdx  =   0;
        for (auto& var : _groupNode)
        {
            for (auto& node: var->_objects)
            {
                auto    mesh    =   node->mesh();
                auto&   pris    =   mesh->primitives();
                uint    priCnt  =   (uint)pris.size();
                for (uint i = 0 ;i < priCnt; ++ i)
                {
                    if (pris[i]->primitive() != _key._primitive)
                        continue;
                    mesh->drawCmd(pCmdIdx[cmdIdx],i,uint(instId));
                    lodOffsets.emplace_back(pris[i]->lodOffset());
                    ++cmdIdx;
                }
                ++instId;
            }
        }
        cpuBuf->unlock();
        _vboCmdLod  =   buildLodVBO(lodOffsets.data(),uint64(lodOffsets.size()) * sizeof(int));

        /// 两段间接命令上传与其余上传合并为一次提交
        submitCopy(cpuBuf,gpuBuf,length,0,0);
        submitCopy(cpuBuf,gpuFull,length,0,0);

        gpuDraw =   gpuBuf;
        gpuAll  =   gpuFull;
        return  gpuBuf;
    }

    FEFactoryRender::GroupKey    FEFactoryRender::groupKeyOf(Material mat)
    {
        GroupKey    key;
        if (mat == nullptr)
            return  key;
        key._program    =   mat->typeId();
        key._prefix     =   mat->prefix();
        /// 队列段下标:段外的队列值单独归一,不会与本表内任何段混组
        const   uint    queue   =   mat->renderQueue();
        key._segment    =   RENDER_QUEUE_SEGMENT_COUNT;
        for (uint32 i = 0; i < RENDER_QUEUE_SEGMENT_COUNT; ++ i)
        {
            if (queue >= RENDER_QUEUE_SEGMENTS[i]._begin && queue < RENDER_QUEUE_SEGMENTS[i]._end)
            {
                key._segment    =   i;
                break;
            }
        }
        return  key;
    }

    GroupNode*  FEFactoryRender::queryOrCreateGroup(const GroupKey& key)
    {
        auto    itr = std::lower_bound(_groupNode.begin(), _groupNode.end(), key,[](const Group& left,const GroupKey& right)
        {
            return  left->_key < right;
        });
        if (itr != _groupNode.end() && (*itr)->_key == key)
        {
            return  *(itr);
        }  
        Group    group   =   new GroupNode(_ctx);
        group->setKey(key);
        _groupNode.insert(itr, group);
        return  group;
    }

    Material    FEFactoryRender::createCullMaterial(Group grp,MaterialSlot& slot,Camera camera)
    {
        if (grp == nullptr || camera == nullptr)
            return  nullptr;

        FEMaterialCull* pCull       =   new FEMaterialCull(_ctx);
        Material        pMat        =   pCull;
        fillCullParams(pCull,grp,slot,camera,_minVisiblePixels);
        return  pMat;
    }
    void    FEFactoryRender::updateCullMaterial(Group grp,MaterialSlot& slot,Camera camera)
    {
        if (grp == nullptr || slot._cullMat == nullptr || camera == nullptr)
            return;
        FEMaterialCull* pCull       =   slot._cullMat->cast<FEMaterialCull>();
        if (pCull == nullptr)
            return;
        fillCullParams(pCull,grp,slot,camera,_minVisiblePixels);
    }
    Material    FEFactoryRender::createShadowCullMaterial(Group grp,MaterialSlot& slot,uint32 cascade,Camera camera,const float4& lodPos)
    {
        if (grp == nullptr || camera == nullptr || cascade >= SHADOW_CULL_COUNT)
            return  nullptr;

        FEMaterialCull* pCull       =   new FEMaterialCull(_ctx);
        Material        pMat        =   pCull;
        /// 阴影只关心能写进本层级联深度图的投影体:按 1 个纹素剔除,
        /// 小于一个纹素的物件对阴影图没有可分辨贡献
        fillCullParams(pCull,grp,slot,camera,1.0f,_indirectClipShadow[cascade],&lodPos);
        return  pMat;
    }
    void    FEFactoryRender::updateShadowCullMaterial(Group grp,MaterialSlot& slot,uint32 cascade,Camera camera,const float4& lodPos)
    {
        if (grp == nullptr || camera == nullptr || cascade >= SHADOW_CULL_COUNT)
            return;
        if (slot._cullMatShadow[cascade] == nullptr)
            return;
        FEMaterialCull* pCull       =   slot._cullMatShadow[cascade]->cast<FEMaterialCull>();
        if (pCull == nullptr)
            return;
        fillCullParams(pCull,grp,slot,camera,1.0f,_indirectClipShadow[cascade],&lodPos);
    }
    void    FEFactoryRender::fillCullParams(FEMaterialCull* pCull,Group grp,MaterialSlot& slot,Camera camera,
                                            float minVisiblePixels,ITO clip,const float4* viewPos)
    {
        if (pCull == nullptr || grp == nullptr || camera == nullptr)
            return;
        auto&           cullParam   =   pCull->_cullParam._value;
        auto&           cullResult  =   pCull->_cullResult._value;
        auto            rightDir    =   camera->getRight();

        memset(&cullResult,0,sizeof(cullResult));

        /// 裁剪区间限于本材质槽自己的命令段:GPU 把通过裁剪的命令
        /// 从槽起点起紧凑写入裁剪缓冲,绘制时按同一偏移读取
        cullParam._offset           =   grp->cmdOffset() + slot._cmdBegin;
        cullParam._count            =   slot._cmdCount;
        cullParam._minVisiblePixels =   minVisiblePixels;

        cullParam._rightX           =   (float)rightDir.x;
        cullParam._rightY           =   (float)rightDir.y;
        cullParam._rightZ           =   (float)rightDir.z;
        cullParam._viewSizeW        =   camera->viewportWidth<float>();
        cullParam._viewSizeH        =   camera->viewportHeight<float>();
        cullParam._mvp              =   camera->getProject() * camera->getView();
        /// LOD 选级始终按观察位置(主相机)计算:阴影沿用主趟的 LOD,
        /// 同一实例在主趟与阴影趟使用同一级几何,避免两者轮廓不一致
        if (viewPos != nullptr)
        {
            cullParam._cameraPos    =   *viewPos;
        }
        else
        {
            auto    eye             =   camera->getEye();
            cullParam._cameraPos    =   float4(float(eye.x),float(eye.y),float(eye.z),0.0f);
        }
        FrustumR    frustum         =   camera->extract();
        for (size_t i = 0; i < 6; i++)
        {
            cullParam._planes[i].x  =   frustum._planes[i]._normal.x;
            cullParam._planes[i].y  =   frustum._planes[i]._normal.y;
            cullParam._planes[i].z  =   frustum._planes[i]._normal.z;
            cullParam._planes[i].w  =   frustum._planes[i]._distance;
        }
        /// 先上传参数与结果,再绑定缓冲并提交(创建/更新两条路径统一)
        pCull->_cullParam.update();
        pCull->_cullResult.update();

        ITO         clipBuf =   (clip != nullptr) ? clip : _indirectClip;

        pCull->bind(0,0,{_vboSphere.get()}   );
        pCull->bind(0,1,{_indirectFull.get()});
        pCull->bind(0,2,{clipBuf.get()});
        pCull->bind(0,3,{flagBitsVBO().get()});

        pCull->bind(0,4,{pCull->_cullResult._gpu.get()});
        pCull->bind(0,5,{pCull->_cullParam._gpu.get()});
        /// LOD:binding 6 为每图元固定 4 项的 LOD 数据,binding 7 为每绘制命令的 LOD 偏移
        if (_vboLod)
            pCull->bind(0,6,{_vboLod.get()});
        if (_vboCmdLod)
            pCull->bind(0,7,{_vboCmdLod.get()});
        pCull->update();
    }
    VBO     FEFactoryRender::buildBuffer(MeshUSet& meshSet,const FEInputBindDesc& bind)
    {
        if (meshSet.empty() || bind.inputs.empty() || bind.stride == 0)
            return  nullptr;
        /// <summary>
        /// 交错布局按管线声明驱动:
        /// 1. 每条顶点记录按 binding.stride 排布,各属性写在声明的 input.offset 处,
        ///    声明间隙以 0 填充(不能假设属性按声明顺序紧密排列);
        /// 2. 组内各 mesh 属性集合可能不同(如 glTF 部分图元无 TANGENT),按 slot 逐 mesh 匹配,
        ///    缺失的声明属性同样保持 0;
        /// 3. mesh 属性格式与声明格式不一致时,先解码再按目标格式重新打包。
        /// </summary>
        struct  DataSource
        {
            uint8*  source      =   nullptr;
            /// 源每元素步进(未转换时按 mesh 属性格式,转换后为目标格式字节数)
            uint16  srcStride   =   0;
            /// 源/目标格式不一致时的转换结果
            uint8s  converted;
        };
        using   DataSources =   std::vector<DataSource>;
        const auto& inputs  =   bind.inputs;
        /// <summary>
        /// 顶点记录跨度以管线 binding stride 为准,必须覆盖所有声明属性
        /// </summary>
        const uint32    stride  =   bind.stride;
        uints           slots;
        uints           offsets;
        uints           sizes;
        slots.reserve(inputs.size());
        offsets.reserve(inputs.size());
        sizes.reserve(inputs.size());
        for (auto& input : inputs)
        {
            const uint32    size    =   FEFormatHelper::sizeOf(input.format);
            assert(size_t(input.offset) + size <= stride);
            if (size_t(input.offset) + size > stride)
                return  nullptr;
            slots.push_back(input.slot);
            offsets.push_back(input.offset);
            sizes.push_back(size);
        }
       
        size_t      length  =   0;
        for (auto& mesh : meshSet)
            length  +=  size_t(mesh->buffers().front().count()) * stride;
        /// 创建host 缓冲区
        VBO     vboCPU  =   _device.createVBO();
        auto    result  =   vboCPU->create({length,HOST_VISIBLE_BIT});
        assert(result);
        if(!result)
            return  nullptr;
        /// 属性数据拷贝到大缓冲区中
        uint8*  pData   =   (uint8*)vboCPU->lock(length,0);

        DataSources     dataSource(slots.size());
        for (auto& mesh : meshSet)
        {
            auto&       buffers         =   mesh->buffers();
            auto        count           =   buffers.front().count();
            std::fill(dataSource.begin(), dataSource.end(), DataSource());

            for (size_t i = 0 ;i < slots.size(); ++ i)
            {
                auto&   data    =   dataSource[i];
                auto    dstFmt  =   inputs[i].format;
                /// 按 slot 在当前 mesh 中找属性缓冲,找不到则该属性保持 0
                for (auto& buffer : buffers)
                {
                    if (buffer.attr().slot() != slots[i])
                        continue;
                    const   auto    srcFmt  =   buffer.attr().format();
                    if (srcFmt == dstFmt)
                    {
                        data.source     =   (uint8*)buffer.data();
                        data.srcStride  =   uint16(FEFormatHelper::sizeOf(srcFmt));
                    }
                    else
                    {
                        /// 元素数量按源格式计算,转换结果已按目标格式打包
                        const   size_t  elements    =   size_t(buffer.length() / FEFormatHelper::sizeOf(srcFmt));
                        data.converted              =   FEVertexFormat::convert(buffer.data(),elements,srcFmt,dstFmt);
                        assert(!data.converted.empty());
                        if (!data.converted.empty())
                        {
                            data.source     =   data.converted.data();
                            data.srcStride  =   uint16(sizes[i]);
                        }
                    }
                    break;
                }
            }
            /// 整条记录先清零:缺失属性与声明间隙都保持 0,记录跨度与管线 stride 一致
            for (uint c = 0; c < count; ++c)
            {
                memset(pData,0,stride);
                for (size_t i = 0 ;i < slots.size(); ++ i)
                {
                    if (dataSource[i].source == nullptr)
                        continue;
                    memcpy(pData + offsets[i],dataSource[i].source,sizes[i]);
                    dataSource[i].source    +=  dataSource[i].srcStride;
                }
                pData   +=  stride;
            }
        }
        vboCPU->unlock();
        return  vboCPU;
    }

    void    FEFactoryRender::beginCopys()
    {
        _copyBatching   =   true;
        _copyOps.clear();
    }

    void    FEFactoryRender::submitCopy(GPUBuffer src,GPUBuffer dst,uint64 size,uint64 srcOff,uint64 dstOff)
    {
        if (src == nullptr || dst == nullptr || size == 0)
            return;
        /// 批处理中只记录:一次重建的多段上传最终合并为一次队列提交,
        /// 避免每段上传各自 createCmd + fence + 等待(实测一次重建 5~6 次提交约占 5 ms)
        if (_copyBatching)
        {
            CopyOp  op;
            op._src     =   src;
            op._dst     =   dst;
            op._size    =   size;
            op._srcOff  =   srcOff;
            op._dstOff  =   dstOff;
            _copyOps.emplace_back(op);
            return;
        }
        auto    cmdPool =   _device.transferCmdPool();
        assert(cmdPool != nullptr);
        if (cmdPool == nullptr)
            return;
        CMDPtr  cmd =   cmdPool->createCmd();
        cmd->begin(true);
        cmd->copyBuffer(src,dst,size,srcOff,dstOff);
        cmd->end();
        cmd->submit(_device.queueTransfer());
    }

    void    FEFactoryRender::commitCopys()
    {
        _copyBatching   =   false;
        if (_copyOps.empty())
            return;
        auto    cmdPool =   _device.transferCmdPool();
        if (cmdPool != nullptr)
        {
            CMDPtr  cmd =   cmdPool->createCmd();
            cmd->begin(true);
            for (auto& op : _copyOps)
                cmd->copyBuffer(op._src,op._dst,op._size,op._srcOff,op._dstOff);
            cmd->end();
            cmd->submit(_device.queueTransfer());
        }
        _copyOps.clear();
    }

    void    FEFactoryRender::copyVBinds(VBinds& vboCPUs,VBinds& vboGPUs)
    {
        /// 拷贝数据到显卡(批处理中只入队,由 commitCopys 统一提交;
        /// 非批处理时本函数内部自建一次批,避免每个绑定各提交一次)
        const   bool    owner   =   !_copyBatching;
        if (owner)
            beginCopys();
        for (size_t i = 0; i < vboCPUs.size(); i++)
        {
            for (size_t v = 0; v < vboCPUs[i]._vbos.size(); ++ v)
                submitCopy(vboCPUs[i]._vbos[v],vboGPUs[i]._vbos[v],
                           vboCPUs[i]._vbos[v]->cInfo()._length,0,0);
        }
        if (owner)
            commitCopys();
    }

    void    FEFactoryRender::copyVBindsRegions(VBinds& vboCPUs,VBinds& vboGPUs)
    {
        /// 先按 binding 建一次映射,避免每个 CPU 绑定都遍历一遍 GPU 绑定列表
        std::map<uint32,size_t> gpuIndexs;
        for (size_t i = 0; i < vboGPUs.size(); ++ i)
            gpuIndexs.emplace(vboGPUs[i]._binding,i);
        const   bool    owner   =   !_copyBatching;
        if (owner)
            beginCopys();
        for (size_t i = 0; i < vboCPUs.size(); i++)
        {
            auto    itr =   gpuIndexs.find(vboCPUs[i]._binding);
            if (itr == gpuIndexs.end())
                continue;
            auto&   gpu =   vboGPUs[itr->second];
            /// 暂存缓冲/拷贝区域/目标缓冲三者必须一一对应,越界直接跳过
            assert(vboCPUs[i]._regions.size() == vboCPUs[i]._vbos.size());
            assert(gpu._vbos.size() == vboCPUs[i]._vbos.size());
            const   size_t  nVbo    =   (std::min)(vboCPUs[i]._vbos.size(),
                                        (std::min)(vboCPUs[i]._regions.size(),gpu._vbos.size()));
            for (size_t v = 0; v < nVbo; ++ v)
            {
                auto&   regions =   vboCPUs[i]._regions[v];
                if (regions.empty())
                {
                    submitCopy(vboCPUs[i]._vbos[v],gpu._vbos[v],vboCPUs[i]._vbos[v]->cInfo()._length,0,0);
                    continue;
                }
                for (auto& region : regions)
                    submitCopy(vboCPUs[i]._vbos[v],gpu._vbos[v],region.size,region.srcOffset,region.dstOffset);
            }
        }
        if (owner)
            commitCopys();
    }

    void    FEFactoryRender::copyBuffer(VBO src,VBO dst,const BufferCopys& regions)
    {
        /// 拷贝数据到显卡(批处理中只入队)
        const   bool    owner   =   !_copyBatching;
        if (owner)
            beginCopys();
        if (regions.empty())
            submitCopy(src,dst,src->cInfo()._length,0,0);
        else
        {
            for (auto& region : regions)
                submitCopy(src,dst,region.size,region.srcOffset,region.dstOffset);
        }
        if (owner)
            commitCopys();
    }
    
    VBO     FEFactoryRender::boundSphereVBO()const
    {
        return  _vboSphere;
    }
    VBO     FEFactoryRender::flagBitsVBO() const
    {
        for (auto& var : _vboInstances)
        {   
            if (var._slots & IS_INSTANCE_FLAG)
                return  var._vbos.front();
        }
        return  nullptr;
    }

    FEFactoryRender::IndexCounts   FEFactoryRender::indexCount(const MeshUSet& meshSet,EPrimitive srcPri)
    {
        IndexCounts result;
        for (auto var : meshSet)
        {
            for (auto& pri: var->primitives())
            {
                if (pri->primitive() != srcPri)
                    continue;
                switch(pri->type())
                {
                case DRAW_ARRAY         :
                    break;
                case DRAW_ELEMENT_UINT8 :
                    {
                        /// uint8 索引在 buildVertexIBO 中转成 uint16 写入,
                        /// 且每个图元末尾按 4 字节对齐填充,分配必须按"写入布局"逐图元累计
                        uint    cnt =   pri->as<FEDrawElementUint8>()->count();
                        result._indices +=  cnt;
                        result._bytes   +=  FE::alignUp<uint>(cnt * sizeof(uint16),4);
                    }
                    break;
                case DRAW_ELEMENT_UINT16:
                    {
                        uint    cnt =   pri->as<FEDrawElementUint16>()->count();
                        result._indices +=  cnt;
                        result._bytes   +=  FE::alignUp<uint>(cnt * sizeof(uint16),4);
                    }
                    break;
                case DRAW_ELEMENT_UINT32:
                    {
                        uint    cnt =   pri->as<FEDrawElementUint32>()->count();
                        result._indices +=  cnt;
                        result._bytes   +=  cnt * sizeof(uint32);
                    }
                    break;
                }
            }
        }
        return  result;
    }

    uint    FEFactoryRender::countNode(const Node&  node)
    {
        uint    result  =   0;
        Mesh    mesh    =   node->mesh(); 
        if (mesh && node->material())
        {
            ++result;
        }
        auto&   childs  =   node->children();
        /// 子节点元素本身就是 Node(SharedPtr<FENode>),按引用遍历直接递归,避免逐边复制共享指针
        for (const auto& object : childs)
        {
            if (object == nullptr)
                continue;
            /// 检测错误
            assert(object->parent() != nullptr);
            result  +=  countNode(object);
        }

        return  result;
    }

    void    FEFactoryRender::collectNode(const Node&  node,Nodes& nodes)
    {
        Mesh    mesh    =   node->mesh(); 

        if (mesh && node->material())
        {
            nodes.emplace_back(node);
        }
        auto&   childs  =   node->children();
        /// 子节点元素本身就是 Node,按引用遍历直接递归,避免逐边复制共享指针
        for (const auto& object : childs)
        {
            if (object != nullptr)
                collectNode(object,nodes);
        }
    }

    uint    FEFactoryRender::collectMesh(MeshUSet& meshSet,const Groups& grps)
    {
        uint    result  =   0;
        for (auto grp : grps)
        {
            for (auto node : grp->_objects)
            {
                Mesh    mesh    =   node->mesh(); 
                if (mesh == nullptr)
                    continue;
                ++result;
                meshSet.emplace(mesh);
            }
        }
        return  result;
    }

    /// <summary>
    /// 按 key 查找/创建工厂:reuseExisting 时优先复用场景中同 key 的非常驻工厂,
    /// 避免同一 mesh key 重复建厂(VBO/IBO 重复拷贝、绘制批次被拆散)。
    /// 常驻工厂(天空盒/网格/编辑工具)不复用,否则会把普通节点并进常驻工厂。
    /// 这里只创建默认批量工厂;需要专用工厂的调用方通过 DispatchOption::_factorys 指定
    /// </summary>
    static  RFactory    queryOrCreateFactory(FEContext& ctx,FEScene& scene,uint64 key,bool reuseExisting)
    {
        if (scene.device() == nullptr)
            return  nullptr;
        if (reuseExisting)
        {
            auto    exist   =   scene.factoryMgr().findObject(key);
            if (exist != nullptr && !exist->isResident())
                return  exist;
        }
        FactoryRender   factory =   new FEFactoryRender(ctx);
        factory->setKey(key);
        return  factory;
    }
    /// <summary>
    /// 从候选工厂中挑选:key 相同的直接使用,key 为 0 的候选由当前分组认领并设置 key。
    /// 候选由调用方显式指定类型(如点云逐节点工厂),分发器不判断工厂类型
    /// </summary>
    static  RFactory    claimCandidate(const RFactorys& factorys,uint64 key)
    {
        for (auto& cand : factorys)
        {
            if (cand == nullptr)
                continue;
            const   uint64  candKey =   cand->key().value();
            if (candKey != 0 && candKey != key)
                continue;
            RFactory    factory =   cand;
            if (candKey == 0)
                factory->setKey(key);
            return  factory;
        }
        return  nullptr;
    }
    RFactorys   FEFactoryRender::addNodesToFactory(FEScene& scene,const Nodes& nodeList)
    {
        return  addNodesToFactory(scene,nodeList,DispatchOption());
    }
    RFactorys   FEFactoryRender::addNodesToFactory(FEScene& scene,const Nodes& nodeList,const DispatchOption& option)
    {
        /// 1. 排序，按照 pri, drawtype, Attr
        Nodes   nodes;
        /// 一遍收集:不再先递归计数再递归收集(同一棵树扫两遍是大批量加载的主要开销)
        /// vector 的摊还扩容代价远小于一次完整树遍历
        for (auto node : nodeList)
        {
            collectNode(node,nodes);
        }
        if (nodes.empty())
            return  {};
        FactoryRenders  result;
        MeshKeyMap      priGroup;
        /// 蒙皮节点按工厂键(MeshKey,与普通工厂同语义)归并到 FEFactorySkeleton:
        /// 键一致保证顶点布局/管线/材质槽与基类工厂完全一致,仅工厂类型换成蒙皮特化版
        MeshKeyMap      skinGroup;
        /// 一遍遍历按 key 分组:同一节点的图元是连续处理的,
        /// 判断 _nodes 是否已收录本节点只需比较尾部元素,
        /// 无需 keys 缓存做去重,也无需先计数再申请空间
        for (auto& node: nodes)
        {
            auto    mesh    =   node->mesh();
            /// 带蒙皮组件的节点归入蒙皮工厂;渲染路径与基类一致,仅工厂类型不同
            Skin    skin    =   skinOf(node.get());
            const   bool    skinned =   (skin != nullptr && skin->data() != nullptr);
            MeshKeyMap&     groupMap    =   skinned ? skinGroup : priGroup;
            auto&   pris    =   mesh->primitives();
            for (auto& pri : pris)
            {
                auto    key     =   factoryKeyOf(mesh->key(pri),node->material());
                auto&   group   =   groupMap[key];
                group._pris.push_back(pri);
                /// 同一节点在同一个 key 下可能有多个图元,_nodes 只保留一个槽位,
                /// 否则会被 GroupNode::addNodes 重复插入并重复绘制
                if (group._nodes.empty() || group._nodes.back() != node)
                    group._nodes.push_back(node);
            }
        }

        /// 蒙皮组:按 MeshKey 复用/创建 FEFactorySkeleton,并登记实例的骨骼模板归属。
        /// 工厂键必须是合法 MeshKey(与基类工厂同键语义),不能塞模板指纹,
        /// 否则 render/buildVertexVBOs 按 _key 的 drawType/primitive 取管线与索引类型会出错
        for (auto& var : skinGroup)
        {
            const   uint64          key     =   var.first;
            auto&                   group   =   var.second;
            FactorySkeleton       skinFactory;
            /// 复用模式:优先复用调用方候选中的蒙皮工厂,其次场景中同键的非常驻蒙皮工厂
            if (option._reuseExisting)
            {
                for (auto& cand : option._factorys)
                {
                    if (cand == nullptr || cand->cast<FEFactorySkeleton>() == nullptr)
                        continue;
                    RFactory    factory =   cand;
                    const   uint64  candKey =   factory->key().value();
                    if (candKey != 0 && candKey != key)
                        continue;
                    if (candKey == 0)
                        factory->setKey(key);
                    skinFactory =   FactorySkeleton(factory->cast<FEFactorySkeleton>());
                    break;
                }
            }
            if (skinFactory == nullptr && option._reuseExisting)
            {
                auto    exist   =   scene.factoryMgr().findObject(key);
                if (exist != nullptr && !exist->isResident())
                {
                    auto*   pExist  =   exist->cast<FEFactorySkeleton>();
                    if (pExist != nullptr)
                        skinFactory =   FactorySkeleton(pExist);
                    else
                    {
                        /// 同键工厂已存在但不是蒙皮工厂:退回普通分组,避免同键双工厂
                        auto&   normal  =   priGroup[key];
                        normal._nodes   =   std::move(group._nodes);
                        normal._pris    =   std::move(group._pris);
                        continue;
                    }
                }
            }
            if (skinFactory == nullptr)
            {
                skinFactory =   new FEFactorySkeleton(scene.ctx());
                skinFactory->setKey(key);
            }
            /// 图元归属唯一性检查:与基类工厂同一语义(复用模式重定向到占用者)
            Factory     owner   =   nullptr;
            for (auto& pri : group._pris)
            {
                auto    cur =   pri->factory();
                if (cur != nullptr && cur.get() != skinFactory.get())
                {
                    owner   =   cur;
                    break;
                }
            }
            if (owner != nullptr)
            {
                Node    node    =   group._nodes.empty() ? nullptr : group._nodes.front();
                auto    exist   =   scene.factoryMgr().findObject(key);
                if (option._reuseExisting && exist != nullptr && exist.get() == owner.get())
                {
                    /// 重定向到占用者:占用者若是蒙皮工厂仍可登记实例模板归属
                    auto*   pOwner  =   exist->cast<FEFactorySkeleton>();
                    if (pOwner != nullptr)
                    {
                        for (auto& child : group._nodes)
                        {
                            Skin    skin    =   skinOf(child.get());
                            if (skin != nullptr)
                                pOwner->registerInstance(child,skin);
                        }
                    }
                    for (auto& pri : group._pris)
                        pri->setFactory(owner);
                    exist->addNodesFlat(group._nodes.begin(),group._nodes.end());
                    result.emplace_back(exist);
                    continue;
                }
                /// 独立工厂模式无法满足唯一性,记录原因并跳过
                if (option._errors != nullptr)
                    option._errors->push_back({node,owner,key});
                scene.ctx().log().error("FEFactoryRender::addNodesToFactory key %llu already owned by another factory,node dropped",(uint64)key);
                continue;
            }
            /// 登记实例的骨骼模板归属(同模板克隆实例归入同一模板段)
            for (auto& node : group._nodes)
            {
                Skin    skin    =   skinOf(node.get());
                if (skin != nullptr)
                    skinFactory->registerInstance(node,skin);
            }
            for (auto& pri : group._pris)
                pri->setFactory(Factory(skinFactory.get()));
            /// _nodes 已由 collectNode 递归收集完成,这里直接平铺加入
            skinFactory->addNodesFlat(group._nodes.begin(),group._nodes.end());
            result.emplace_back(skinFactory);
        }

        for (auto& var : priGroup)
        {
            /// 复用模式下优先使用调用方指定的候选工厂,其次复用场景中同 key 的非常驻工厂;            
            /// 都没有时创建默认批量工厂
            RFactory    factory;
            if (option._reuseExisting)
                factory =   claimCandidate(option._factorys,var.first);
            if (factory == nullptr)
                factory =   queryOrCreateFactory(scene.ctx(),scene,var.first,option._reuseExisting);
            if (factory == nullptr)
                continue;
            /// 一个 FEPrimitive 只能属于一个工厂:确认目标图元没有被其它工厂占用
            Factory     owner   =   nullptr;
            for (auto& pri : var.second._pris)
            {
                auto    cur =   pri->factory();
                if (cur != nullptr && cur.get() != factory.get())
                {
                    owner   =   cur;
                    break;
                }
            }
            if (owner != nullptr)
            {
                Node    node    =   var.second._nodes.empty() ? nullptr : var.second._nodes.front();
                /// 复用模式:重定向到占用者,保证节点仍能渲染
                auto    exist   =   scene.factoryMgr().findObject(factory->key().value());
                if (option._reuseExisting && exist != nullptr && exist.get() == owner.get())
                {
                    for (auto& pri : var.second._pris)
                        pri->setFactory(owner);
                    exist->addNodesFlat(var.second._nodes.begin(),var.second._nodes.end());
                    result.emplace_back(exist);
                    continue;
                }
                /// 独立工厂模式无法满足唯一性,记录原因并跳过
                if (option._errors != nullptr)
                    option._errors->push_back({node,owner,var.first});
                scene.ctx().log().error("FEFactoryRender::addNodesToFactory key %llu already owned by another factory,node dropped",(uint64)var.first);
                continue;
            }
            for (auto& pri : var.second._pris)
            {
                pri->setFactory(factory.get());
            }
            /// _nodes 已由 collectNode 递归收集完成,这里直接平铺加入,
            factory->addNodesFlat(var.second._nodes.begin(),var.second._nodes.end());
            result.emplace_back(factory);
        }
        return  result;
    }

    size_t  FEFactoryRender::removeNodesFromFactory(FEScene& scene,const Nodes& nodeList)
    {
        /// 与添加对应:添加时按 mesh key 分组找/建工厂;删除无需按 key 分组,
        /// 直接交给各工厂的 removeNodesSorted(内部按材质整组摘除,有移除时标记
        /// FLAG_REMOVE_CHILD 触发缓冲重建)
        Nodes   nodes;
        for (auto node : nodeList)
        {
            if (node == nullptr)
                continue;
            collectNode(node,nodes);
        }
        /// 每个工厂都要求入参按材质有序,这里统一排序一次,
        /// 各工厂直接走 removeNodesSorted,避免逐个工厂复制+重排
        std::sort(nodes.begin(),nodes.end(),[](const Node& left,const Node& right)
        {
            return  left->material().get() < right->material().get();
        });

        size_t  removed =   0;
        for (auto factory : scene.factoryMgr().objects())
        {
            if (factory != nullptr)
                removed  += factory->removeNodesSorted(nodes);
        }
        return  removed;
    }

    size_t  FEFactoryRender::updateNodesToSystem(FEScene& scene,const Nodes& nodeList)
    {
        size_t  updated =   0;
        for (auto node : nodeList)
        {
            if (node == nullptr)
                continue;
            Nodes   nodes;
            /// node 可能是带有层级的节点，需要递归收集所有子节点
            /// 以确保所有图元都被更新;单次遍历收集,不再先统计数量再遍历一遍
            collectNode(node,nodes);
            for (auto child : nodes)
            {
                Mesh    mesh    =   child->mesh();
                if (mesh == nullptr)
                    continue;
                auto&   pris    =   mesh->primitives();
                if (pris.empty())
                    continue;
                /// 一个 mesh 的多个图元可能分属不同 key 的工厂,需逐个确认
                for (auto& pri : pris)
                {
                    auto    factory =   pri->factory();
                    if (factory == nullptr)
                        continue;
                    auto    render  =   factory->as<FEFactoryRender>();
                    /// 非渲染工厂不由本函数管理,重新分派也改不了归属
                    if (render == nullptr)
                        continue;
                    bool    redispatch  =   false;
                    /// 节点已不在本工厂任何组中,归属已失效
                    if (!render->holdsNode(child))
                    {
                        redispatch  =   true;
                    }
                    /// 材质被替换:组按材质划分,必须重新分派
                    else if (child->flags().hasFlag(FENode::FLAG_PROP_MATERIAL))
                    {
                        redispatch  =   true;
                    }
                    /// 网格被替换:key 变化时当前工厂的顶点布局已不适用
                    else if (child->flags().hasFlag(FENode::FLAG_PROP_MESH))
                    {
                        redispatch  =   factoryKeyOf(mesh->key(pri),child->material()) != render->key().value();
                    }
                    if (redispatch)
                    {
                        /// 先摘除,避免多图元节点残留在其它工厂
                        removeNodesFromFactory(scene,{child});
                        /// 清掉图元上的旧归属,否则会因"已被其它工厂占用"被丢弃
                        for (auto& p : pris)
                        {
                            /// primitives() 返回 const 引用,拷贝共享指针后调用非 const 接口
                            Primitive   target  =   p;
                            target->setFactory(nullptr);
                        }
                        DispatchOption  option;
                        option._reuseExisting   =   true;
                        auto    factorys    =   addNodesToFactory(scene,{child},option);
                        for (auto& var : factorys)
                            updated +=  scene.factoryMgr().addObject(var);
                        break;
                    }
                    updated +=  render->nodePropChanged(child);
                }
            }
        }
        return  updated;
    }
}

