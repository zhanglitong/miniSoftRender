#include    "../../inc/graphic/FEFactoryTiles.hpp"
#include    "../../inc/graphic/FEGPUBuffer.h"
#include    "../../inc/graphic/FECmdBuffer.h"
#include    "../../inc/graphic/FEInstance.h"
#include    "../../inc/graphic/FEPassBindings.h"
#include    "../../inc/graphic/FEScene.h"
#include    "../../inc/math/FEFrustum.hpp"
#include    "../../inc/FEContext.hpp"

#include    <algorithm>
#include    <chrono>
#include    <cstring>
#include    <unordered_set>

namespace   FE
{
    namespace
    {
        constexpr   uint    instTransSlots  =   IS_INSTANCE_ITRANSLATE | IS_INSTANCE_TRANSLATE
                                            |   IS_INSTANCE_SCALE | IS_INSTANCE_ROTATE;
        constexpr   uint    instStateSlots  =   IS_INSTANCE_FLAG;
        constexpr   uint    instColorSlots  =   IS_INSTANCE_COLOR;
        constexpr   uint    instInputCount  =   uint(sizeof(FEInstanceHelper::instanceInputs)
                                            /   sizeof(FEInstanceHelper::instanceInputs[0]));
        /// <summary>
        /// 共享暂存缓冲的段对齐(字节),满足缓冲拷贝偏移的对齐要求
        /// </summary>
        constexpr   uint64  stageAlign      =   16;
        /// <summary>
        /// 将绘制类型映射为索引类型
        /// 8 位索引在构建 IBO 时已展开为 16 位,渲染阶段统一按 16 位解析
        /// </summary>
        FEIndexType indexTypeOf(EDrawType type)
        {
            switch (type)
            {
            case EDrawType::DRAW_ELEMENT_UINT8:     return  FEIndexType::INDEX_UINT16;
            case EDrawType::DRAW_ELEMENT_UINT16:    return  FEIndexType::INDEX_UINT16;
            case EDrawType::DRAW_ELEMENT_UINT32:    return  FEIndexType::INDEX_UINT32;
            default:                                return  FEIndexType::INDEX_UINT32;
            }
        }
        /// <summary>
        /// 找出管线绑定中属于 FEInstance 的输入槽索引
        /// </summary>
        template<typename Inputs>
        uints   offsetIndexes(const Inputs& inputs)
        {
            uints   indexs;
            for (auto& input : inputs)
            {
                for (uint i = 0; i < instInputCount; ++i)
                {
                    if (input.slot == FEInstanceHelper::instanceInputs[i].slot)
                        indexs.push_back(i);
                }
            }
            return  indexs;
        }
        /// <summary>
        /// 计算一组实例输入的字节步长
        /// </summary>
        uint    instanceStride(const uints& indexs)
        {
            uint    stride  =   0;
            for (auto index : indexs)
                stride  +=  FEInstanceHelper::instanceInputs[index].bytes;
            return  stride;
        }
        /// <summary>
        /// 按槽位列表把单个实例序列化到目标地址
        /// </summary>
        void    writeInstance(const FEInstance& inst,const uints& indexs,uint8* pDst)
        {
            const   uint8*  pSrc    =   (const uint8*)&inst;
            for (auto index : indexs)
            {
                auto    nByte   =   FEInstanceHelper::instanceInputs[index].bytes;
                memcpy(pDst,pSrc + FEInstanceHelper::offsets[index],nByte);
                pDst    +=  nByte;
            }
        }
        /// <summary>
        /// 从节点当前状态填充实例数据
        /// </summary>
        void    fillInstance(FEInstance& inst,Node node,uint32 instId)
        {
            inst._color         =   node->color();
            inst._renderBits    =   node->renderBits().data();
            inst.setTransform(node->globalFETransform());
            inst.setAabb(node->globalAabb());
            inst.setInstance(instId);
        }
        /// <summary>
        /// 把字节数按暂存缓冲段对齐向上取整
        /// </summary>
        uint64  alignStage(uint64 bytes)
        {
            const   uint64  align   =   stageAlign;
            return  (bytes + align - 1) / align * align;
        }
        /// <summary>
        /// 实例数据写入段:一个实例绑定对应一段
        /// </summary>
        struct  StageSegment
        {
            /// <summary>
            /// 目标实例缓冲
            /// </summary>
            VBO     _dst    =   nullptr;
            /// <summary>
            /// 参与序列化的实例属性槽索引
            /// </summary>
            uints   _indexs;
            /// <summary>
            /// 单实例字节数
            /// </summary>
            uint    _stride =   0;
            /// <summary>
            /// 写入位置(共享暂存缓冲内)
            /// </summary>
            uint64  _offset =   0;
        };
        using   StageSegments   =   std::vector<StageSegment>;
        /// <summary>
        /// 在一个锁定区间内把各段实例数据写入暂存缓冲
        /// </summary>
        /// <param name="stage">共享暂存缓冲</param>
        /// <param name="base">本次写入区间起始偏移</param>
        /// <param name="segs">写入段列表</param>
        /// <param name="inst">实例数据</param>
        /// <returns>是否写入成功</returns>
        bool    writeSegments(VBO stage,uint64 base,StageSegments& segs,const FEInstance& inst)
        {
            uint64  total   =   0;
            for (auto& seg : segs)
                total   +=  alignStage(seg._stride);
            uint8*  pStage  =   (uint8*)stage->lock(total,base);
            if (pStage == nullptr)
                return  false;
            uint64  cursor  =   0;
            for (auto& seg : segs)
            {
                writeInstance(inst,seg._indexs,pStage + cursor);
                seg._offset =   base + cursor;
                cursor      +=  alignStage(seg._stride);
            }
            stage->unlock();
            return  true;
        }
    }

    FEFactoryTiles::FEFactoryTiles(FEContext& ctx)
        :FEFactoryRender(ctx)
    {
        /// 逐节点绑定时无法使用"组内紧凑命令 + 每命令一次间接绘制"的 GPU 裁剪
        /// (裁剪后命令顺序未知,绑定的顶点缓冲无法对应),直接关闭
        setGPUCull(false);
    }

    FEFactoryTiles::~FEFactoryTiles()
    {}

    void    FEFactoryTiles::onDestroy()
    {
        _meshes.clear();
        _nodes.clear();
        _meshPool.clear();
        _nodePool.clear();
        _stageCopys.clear();
        _stageOffset    =   0;
        _instStage      =   nullptr;
    }

    void    FEFactoryTiles::syncMeshes()
    {
        if (_groupNode.empty())
            return;

        const   auto    tScan   =   std::chrono::high_resolution_clock::now();
        /// 1. 统计仍被引用的 mesh 及其所属材质,释放不再被引用的缓冲
        MeshUSet                            alive;
        std::unordered_map<Mesh,Material>   owners;
        for (auto& grp : _groupNode)
        {
            for (auto& node : grp->_objects)
            {
                auto    mesh    =   node->mesh();
                if (mesh == nullptr)
                    continue;
                alive.emplace(mesh);
                if (owners.find(mesh) == owners.end())
                    owners.emplace(mesh,node->material());
            }
        }
        const   auto    tErase0 =   std::chrono::high_resolution_clock::now();
        for (auto itr = _meshes.begin(); itr != _meshes.end(); )
        {
            if (alive.find(itr->first) == alive.end())
            {
                /// 卸载不是销毁:缓冲转入暂存池,瓦片回访(缓存命中)时直接复用,
                /// 避免每帧重建整块顶点/索引缓冲(实测占一次同步的 60% 以上)
                if (_meshPool.size() >= kMaxMeshPool)
                    _meshPool.clear();
                _meshPool.emplace(itr->first,std::move(itr->second));
                itr =   _meshes.erase(itr);
            }
            else
                ++itr;
        }
        const   auto    tCreate0=   std::chrono::high_resolution_clock::now();

        /// 2. 为新增 mesh 建立独立顶点/索引缓冲(按所属材质组的管线布局构建)
        for (auto& mesh : alive)
        {
            if (_meshes.find(mesh) != _meshes.end())
                continue;
            auto    owner   =   owners.find(mesh);
            if (owner == owners.end() || owner->second == nullptr)
                continue;
            auto    pl      =   owner->second->pipeline(_key._primitive);
            auto    gpl     =   (pl != nullptr) ? pl->as<FEGPipeline>() : nullptr;
            if (gpl == nullptr)
                continue;
            auto&   binds   =   gpl->cInfo()._binds;

            /// 暂存池命中:材质一致(顶点布局一致)则直接恢复,不做任何重建
            auto    pit     =   _meshPool.find(mesh);
            if (pit != _meshPool.end() && pit->second._mat == owner->second)
            {
                _meshes.emplace(mesh,std::move(pit->second));
                _meshPool.erase(pit);
                continue;
            }

            MeshUSet    one;
            one.emplace(mesh);

            GpuMesh     gpuMesh;
            gpuMesh._mat    =   owner->second;
            for (auto& bind : binds)
            {
                if (bind.inputRate != V_INPUT_VERTEX)
                    continue;
                VBO     cpuVBO  =   buildBuffer(one,bind);
                if (cpuVBO == nullptr)
                    continue;
                VBO     gpuVBO  =   _device.createVBO();
                if (gpuVBO == nullptr)
                    continue;
                gpuVBO->create({cpuVBO->cInfo()._length,DEVICE_DEFAULT_BIT});

                VBind   vBind;
                vBind._binding  =   bind.binding;
                vBind._vbos.emplace_back(gpuVBO);
                gpuMesh._vbinds.emplace_back(vBind);

                VBinds  cpus(1);
                VBinds  gpus(1);
                cpus[0]._binding            =   bind.binding;
                cpus[0]._vbos.emplace_back(cpuVBO);
                gpus[0]._binding            =   bind.binding;
                gpus[0]._vbos.emplace_back(gpuVBO);
                copyVBinds(cpus,gpus);
            }
            /// 非索引绘制没有索引表;索引绘制为该 mesh 单独建 IBO(偏移从 0 开始)
            if (_key._drawType != DRAW_ARRAY)
                gpuMesh._ibo    =   buildVertexIBO(one);
            _meshes.emplace(mesh,gpuMesh);
        }
        /// 同步内部耗时分解:扫描/释放/新建 各自占比
        static  double  sScan =   0.0,sErase =   0.0,sCreate =   0.0;
        static  uint    sN    =   0;
        const   auto    tEnd  =   std::chrono::high_resolution_clock::now();
        const   auto    ms    =   [](std::chrono::high_resolution_clock::time_point a,
                                     std::chrono::high_resolution_clock::time_point b)
        {
            return  std::chrono::duration<double,std::milli>(b - a).count();
        };
        sScan   +=  ms(tScan,tErase0);
        sErase  +=  ms(tErase0,tCreate0);
        sCreate +=  ms(tCreate0,tEnd);
        if ((++sN % 600) == 0)
        {
            LOG_INF("syncMeshes detail: scan %.2f erase %.2f create %.2f ms",
                    sScan / sN,sErase / sN,sCreate / sN);
            sScan   =   0.0;
            sErase  =   0.0;
            sCreate =   0.0;
            sN      =   0;
        }
    }

    bool    FEFactoryTiles::createNodeInstance(GpuNode& gpu,Node node,Material mat)
    {
        if (node == nullptr || mat == nullptr)
            return  false;
        auto    pl  =   mat->pipeline(_key._primitive);
        auto    gpl =   (pl != nullptr) ? pl->as<FEGPipeline>() : nullptr;
        if (gpl == nullptr)
            return  false;

        FEInstance  inst    =   {};
        fillInstance(inst,node,gpu._instId);

        /// 1. 为每条实例绑定建立 GPU 缓冲,并记录需要写入的数据段
        StageSegments   segs;
        VBinds          gpus;
        for (auto& bind : gpl->cInfo()._binds)
        {
            if (bind.inputRate == V_INPUT_VERTEX)
                continue;
            uints   indexs  =   offsetIndexes(bind.inputs);
            uint    stride  =   instanceStride(indexs);
            if (stride == 0)
                continue;
            VBO     gpuVBO  =   _device.createVBO();
            if (gpuVBO == nullptr)
                continue;
            gpuVBO->create({stride,DEVICE_DEFAULT_BIT});

            VBind   gBind;
            gBind._binding  =   bind.binding;
            gBind._vbos.emplace_back(gpuVBO);
            gpus.emplace_back(std::move(gBind));

            StageSegment    seg;
            seg._dst    =   gpuVBO;
            seg._indexs =   std::move(indexs);
            seg._stride =   stride;
            segs.emplace_back(std::move(seg));
        }
        if (gpus.empty())
            return  false;
        /// 2. 实例数据写入共享暂存缓冲,拷贝合并到帧末一次性提交
        uint64  base    =   0;
        uint64  total   =   0;
        for (auto& seg : segs)
            total   +=  alignStage(seg._stride);
        if (!stageReserve(total,base))
            return  false;
        if (!writeSegments(_instStage,base,segs,inst))
            return  false;
        for (auto& seg : segs)
        {
            StageCopy   copy;
            copy._dst   =   seg._dst;
            copy._src   =   seg._offset;
            copy._bytes =   seg._stride;
            _stageCopys.emplace_back(copy);
        }
        gpu._vbinds =   std::move(gpus);
        return  true;
    }

    void    FEFactoryTiles::syncNodes()
    {
        /// 1. 收集当前仍被引用的节点,释放已卸载瓦片的节点缓冲
        std::unordered_set<const FENode*>   alive;
        for (auto& grp : _groupNode)
        {
            for (auto& node : grp->_objects)
                alive.emplace(node.get());
        }
        for (auto itr = _nodes.begin(); itr != _nodes.end(); )
        {
            if (alive.find(itr->first) == alive.end())
            {
                /// 与 mesh 同理:节点缓冲转入暂存池,瓦片回访时复用
                if (_nodePool.size() >= kMaxNodePool)
                    _nodePool.clear();
                _nodePool.emplace(itr->first,std::move(itr->second));
                itr =   _nodes.erase(itr);
            }
            else
                ++itr;
        }

        /// 2. 只为新增节点建立实例缓冲,已有瓦片不做任何重建
        for (auto& grp : _groupNode)
        {
            for (auto& node : grp->_objects)
            {
                /// 逐节点材质:同一组可含多个材质槽,实例缓冲按节点自身材质布局
                auto    mat =   node->material();
                if (mat == nullptr)
                    continue;
                if (_nodes.find(node.get()) != _nodes.end())
                    continue;
                /// 暂存池命中:布局一致则复用缓冲,并刷新实例数据(卸载期间变换可能变化)
                auto    pit =   _nodePool.find(node.get());
                if (pit != _nodePool.end() && pit->second._mat == mat)
                {
                    GpuNode gpu =   std::move(pit->second);
                    _nodePool.erase(pit);
                    updateNodeInstance(gpu,node,mat,instTransSlots | instColorSlots | instStateSlots);
                    _nodes.emplace(node.get(),std::move(gpu));
                    continue;
                }
                GpuNode gpu;
                gpu._instId =   _nextInstId;
                gpu._mat    =   mat;
                if (createNodeInstance(gpu,node,mat))
                {
                    _nodes.emplace(node.get(),std::move(gpu));
                    ++_nextInstId;
                }
            }
        }
    }

    void    FEFactoryTiles::updateNodeInstance(GpuNode& gpu,Node node,Material mat,uint slots)
    {
        if (node == nullptr || mat == nullptr || gpu._vbinds.empty())
            return;
        auto    pl  =   mat->pipeline(_key._primitive);
        auto    gpl =   (pl != nullptr) ? pl->as<FEGPipeline>() : nullptr;
        if (gpl == nullptr)
            return;

        FEInstance  inst    =   {};
        fillInstance(inst,node,gpu._instId);

        /// 只有包含本次变化槽位的绑定才需要重写;目标缓冲按 binding 从节点现有实例绑定中取
        StageSegments   segs;
        uint64          total   =   0;
        for (auto& bind : gpl->cInfo()._binds)
        {
            if (bind.inputRate == V_INPUT_VERTEX)
                continue;
            bool    need    =   false;
            for (auto& input : bind.inputs)
            {
                if (input.slot & slots)
                {
                    need    =   true;
                    break;
                }
            }
            if (!need)
                continue;
            uints   indexs  =   offsetIndexes(bind.inputs);
            uint    stride  =   instanceStride(indexs);
            if (stride == 0)
                continue;
            VBO     dst     =   nullptr;
            for (auto& vb : gpu._vbinds)
            {
                if (vb._binding == bind.binding && !vb._vbos.empty())
                {
                    dst =   vb._vbos.front();
                    break;
                }
            }
            if (dst == nullptr)
                continue;
            StageSegment    seg;
            seg._dst    =   dst;
            seg._indexs =   std::move(indexs);
            seg._stride =   stride;
            segs.emplace_back(std::move(seg));
            total   +=  alignStage(stride);
        }
        if (segs.empty())
            return;
        /// 全部绑定写入同一块暂存缓冲(只锁一次),拷贝在帧末与其它节点合并提交
        uint64  base    =   0;
        if (!stageReserve(total,base))
            return;
        if (!writeSegments(_instStage,base,segs,inst))
            return;
        for (auto& seg : segs)
        {
            StageCopy   copy;
            copy._dst   =   seg._dst;
            copy._src   =   seg._offset;
            copy._bytes =   seg._stride;
            _stageCopys.emplace_back(copy);
        }
    }

    bool    FEFactoryTiles::stageReserve(uint64 bytes,uint64& offset)
    {
        uint64  begin   =   alignStage(_stageOffset);
        uint64  need    =   begin + bytes;
        uint64  cap     =   (_instStage != nullptr) ? _instStage->cInfo()._length : 0;
        if (cap < need)
        {
            /// 扩容会换掉缓冲:先把已排布的拷贝提交掉(提交内部等待完成),
            /// 否则旧偏移会指向新缓冲的未初始化区域
            flushStage();
            begin   =   0;
            need    =   bytes;
            cap     =   (cap == 0) ? uint64(4096) : cap;
            while (cap < need)
                cap *=  2;
            VBO     stage   =   _device.createVBO();
            if (stage == nullptr)
                return  false;
            stage->create({cap,HOST_VISIBLE_BIT});
            _instStage  =   stage;
        }
        offset          =   begin;
        _stageOffset    =   begin + bytes;
        return  true;
    }

    void    FEFactoryTiles::flushStage()
    {
        if (!_stageCopys.empty() && _instStage != nullptr)
        {
            auto    cmdPool =   _device.transferCmdPool();
            if (cmdPool != nullptr)
            {
                CMDPtr  cmd =   cmdPool->createCmd();
                cmd->begin(true);
                for (auto& copy : _stageCopys)
                    cmd->copyBuffer(_instStage,copy._dst,copy._bytes,copy._src,0);
                cmd->end();
                cmd->submit(_device.queueTransfer());
            }
        }
        _stageCopys.clear();
        _stageOffset    =   0;
    }

    void    FEFactoryTiles::update(CMDPtr cmd)
    {
        UNUSED(cmd);
        if (!flags().hasFlag(FLAG_VISIBLE))
            return;
        if (_groupNode.empty())
            return;

        bool    needUpdateVBO   =   false;
        bool    needUpdateInst  =   false;
        uint    slots           =   0;
        for (auto& var : _groupNode)
        {
            var->invalidateCullCount();
            auto&   flg =   var->flags();
            needUpdateVBO   |=  flg.hasFlag(FENode::FLAG_ADD_CHILD)
                            ||  flg.hasFlag(FENode::FLAG_REMOVE_CHILD)
                            ||  flg.hasFlag(FENode::FLAG_PROP_MESH)
                            ||  flg.hasFlag(FENode::FLAG_PROP_MATERIAL);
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
        if (flags().hasFlag(FLAG_LOD_CHANGED))
        {
            flags().removeFlag(FLAG_LOD_CHANGED);
            needUpdateVBO   =   true;
        }
        if (needUpdateVBO)
        {
            const   auto    syncBegin   =   std::chrono::high_resolution_clock::now();
            /// 顶点按 mesh 增量维护,实例按节点增量维护,都不做全量重建
            syncMeshes();
            syncNodes();
            /// 同步耗时剖析:每 600 次输出一次均值,用于定位卸载策略对帧耗时的传导
            static  double  sSyncMs =   0.0;
            static  uint    sSyncN  =   0;
            sSyncMs +=  std::chrono::duration<double,std::milli>(
                            std::chrono::high_resolution_clock::now() - syncBegin).count();
            if ((++sSyncN % 600) == 0)
            {
                LOG_INF("tiles factory sync: avg %.2f ms over %u syncs (%u groups,%u meshes)",
                        sSyncMs / double(sSyncN),sSyncN,
                        uint(_groupNode.size()),uint(_meshes.size()));
                sSyncMs =   0.0;
                sSyncN  =   0;
            }
            /// 瓦片卸载后组里会留下空组:空组仍会参与每帧的管线/描述符绑定,
            /// 不清掉的话组数只增不减,绘制开销会随加载过的瓦片数持续上涨。
            /// 空组意味着该材质已无实例,同时把它占用的 SSBO/纹理段交回
            for (auto& grp : _groupNode)
            {
                if (grp == nullptr || !grp->_objects.empty())
                    continue;
                for (auto& slot : grp->materials())
                {
                    if (slot._mat != nullptr)
                        slot._mat->releaseByGroup(grp.get());
                }
            }
            _groupNode.erase(std::remove_if(_groupNode.begin(),_groupNode.end(),
                [](const Group& grp)
                {
                    return  grp == nullptr || grp->_objects.empty();
                }),_groupNode.end());
        }
        if (needUpdateInst)
        {
            /// 只重写发生变化的那几个瓦片自己的 1 个实例
            for (auto& grp : _groupNode)
            {
                for (auto& update : grp->_updates)
                {
                    auto    itr =   _nodes.find(update.node.get());
                    if (itr != _nodes.end())
                        updateNodeInstance(itr->second,update.node,update.node->material(),slots);
                }
            }
        }
        /// 本帧累积的实例数据拷贝统一提交一次(共享暂存缓冲 → 各节点实例缓冲)
        flushStage();
    }

    void    FEFactoryTiles::render(CMDPtr cmd,const FERenderPassInfo& pass)
    {
        if (cmd == nullptr)
            return;
        /// 材质解析趟(选中描边遮罩/OIT 收集)需要逐材质筛选选中状态,
        /// 逐节点管线无法参与,直接跳过本趟
        if (pass._materialDesc != nullptr)
            return;
        if (!flags().hasFlag(FLAG_VISIBLE))
            return;
        if (_groupNode.empty())
            return;

        const   FEPipelineKey   plKey   =   pass.pipelineKey();
        const   bool            isArray =   _key._drawType == EDrawType::DRAW_ARRAY;
        /// 节点级视锥剔除:瓦片整体在视野内,不代表瓦片内每个网格都在屏幕内
        FrustumR                frustum;
        bool                    hasFrustum  =   false;
        if (auto scenePtr = _ctx.scene(); scenePtr != nullptr)
        {
            auto    camera  =   scenePtr->camera();
            if (camera != nullptr)
            {
                frustum     =   camera->extract();
                hasFrustum  =   true;
            }
        }

        auto    drawGroups  =   [&](uint queueBegin,uint queueEnd)
        {
            if (queueBegin >= queueEnd)
                return;
            /// 全工厂共用同一套管线(同图元/Primitive),只需在切换时绑定
            FEPipeline* lastPl  =   nullptr;
            for (auto& grp : _groupNode)
            {
                /// 逐材质槽绘制:同一组内的材质各占一段连续节点区间
                for (auto& slot : grp->materials())
                {
                    auto    grpMat  =   slot._mat;
                    if (grpMat == nullptr)
                        continue;
                    if (slot._instCount == 0)
                        continue;
                    const   uint    queue   =   grpMat->renderQueue();
                    if (queue < queueBegin || queue >= queueEnd)
                        continue;
                    /// 管线变体由趟的变体键决定(如 OIT 写出变体),工厂不区分具体效果
                    auto    grpPl   =   grpMat->pipeline(_key._primitive,plKey);
                    auto    gpl     =   (grpPl != nullptr) ? grpPl->as<FEGPipeline>() : nullptr;
                    if (gpl == nullptr)
                        continue;
                    /// 管线相同则跳过重复绑定(上千个瓦片材质共用一个管线)
                    if (lastPl != grpPl.get())
                    {
                        cmd->bindPipeline(gpl);
                        lastPl  =   grpPl.get();
                    }
                    grpMat->appDynamicState(cmd,_key._primitive);

                    /// 描述符集由材质自己绑定:push 集直接推送 CPU 绑定表,
                    /// 其余 set 与趟级全局集正常绑定
                    grpMat->bind(cmd,pass._bindings,gpl);

                    const   FEMesh* lastMesh    =   nullptr;
                    for (uint32 n = 0; n < slot._instCount; ++ n)
                    {
                        auto&   node    =   grp->_objects[slot._instBegin + n];
                        /// 已隐藏的瓦片不做任何绑定和绘制
                        if (!node->flags().hasFlag(FLAG_VISIBLE))
                            continue;
                        /// 节点世界包围盒不在视锥内则跳过该节点
                        if (hasFrustum)
                        {
                            const   aabb3dr box =   node->globalAabb();
                            if (!box.isNull() && !frustum.boxInFrustum(box._minimum,box._maximum))
                                continue;
                        }
                        auto    mesh    =   node->mesh();
                        if (mesh == nullptr)
                            continue;
                        auto    nodeItr =   _nodes.find(node.get());
                        auto    meshItr =   _meshes.find(mesh);
                        if (nodeItr == _nodes.end() || nodeItr->second._vbinds.empty())
                            continue;
                        if (meshItr == _meshes.end() || meshItr->second._vbinds.empty())
                            continue;
                        /// 该瓦片自己的实例缓冲(只含 1 个实例)
                        for (auto& vb : nodeItr->second._vbinds)
                            cmd->bindVBO(vb._binding,uint(vb._vbos.size()),vb._vbos,{});
                        /// 该瓦片自己的顶点/索引缓冲
                        auto&   gpuMesh =   meshItr->second;
                        if (lastMesh != mesh.get())
                        {
                            lastMesh    =   mesh.get();
                            for (auto& vb : gpuMesh._vbinds)
                                cmd->bindVBO(vb._binding,uint(vb._vbos.size()),vb._vbos,{});
                            if (!isArray && gpuMesh._ibo != nullptr)
                                cmd->bindIBO(gpuMesh._ibo,0,indexTypeOf(_key._drawType));
                        }

                        auto&   pris    =   mesh->primitives();
                        for (uint i = 0; i < (uint)pris.size(); ++ i)
                        {
                            if (pris[i]->primitive() != _key._primitive)
                                continue;
                            FECmdIndex  ci  =   {};
                            /// 实例缓冲只有 1 个实例,起始实例固定为 0
                            mesh->drawCmd(ci,i,0);
                            if (isArray)
                                cmd->draw(ci.firstIndex,ci.count,0,1);
                            else
                                cmd->drawIndex(ci.firstIndex,ci.count,ci.baseVertex,0,1);
                        }
                    }
                }
            }
        };
        /// 按段表逐段绘制:段内保持 _groupNode 顺序,段间保证不透明→透射→混合
        for (uint32 i = 0; i < RENDER_QUEUE_SEGMENT_COUNT; ++i)
        {
            const   uint    begin   =   RENDER_QUEUE_SEGMENTS[i]._begin > pass._queueMin ?   RENDER_QUEUE_SEGMENTS[i]._begin : pass._queueMin;
            const   uint    end     =   RENDER_QUEUE_SEGMENTS[i]._end < pass._queueMax   ?   RENDER_QUEUE_SEGMENTS[i]._end   : pass._queueMax;
            drawGroups(begin,end);
        }
    }
}
