
#include    "../../inc/graphic/FEFrustumCull.h"
#include    "../../inc/material/FEMaterialCull.hpp"

namespace   FE
{
    namespace
    {
        /// <summary>
        /// 绑定单个裁剪材质的描述符集并派发一次:
        /// 一次 dispatch 只覆盖该材质所在组在命令缓冲中的区间
        /// </summary>
        /// <param name="cmd">计算命令缓冲</param>
        /// <param name="var">裁剪材质</param>
        /// <param name="pl">计算管线</param>
        void    dispatchGroup(CMDPtr cmd,Material var,const Pipeline& pl)
        {
            auto    cullMat =   var->as<FEMaterialCull>();
            if (cullMat == nullptr)
                return;
            uint    nLength =   cullMat->_cullParam._value._count;
            if (nLength == 0)
                return;
            uint    xGrp    =   nLength/uint(CULL_GROUP_X);
            if ( nLength % uint(CULL_GROUP_X))
                xGrp    +=  1;

            FECmdBuffer::DSetBind   binds   =   {};
            /// 描述符集数组按 set 号排列,push 集(NULL)跳过
            const   DSets&  matDsets    =   var->dsets();
            size_t          firstSet    =   0;
            while (firstSet < matDsets.size() && matDsets[firstSet] == nullptr)
                ++firstSet;
            for (size_t i = firstSet; i < matDsets.size(); ++i)
            {
                if (matDsets[i] != nullptr)
                    binds.dSets.push_back(matDsets[i]);
            }
            if (binds.dSets.empty())
                return;
            binds.firstSet      =   uint32(firstSet);
            binds.offsetCount   =   0;
            binds.offsets       =   nullptr;
            binds.plBindPoint   =   PL_COMPUTE;
            binds.plLayout      =   pl->nativeLayout();
            cmd->bindDescriptors(binds);
            cmd->dispatch(xGrp,1,1);
        }
    }

    void    FEFrustumCull::compute(Camera camera,const RFactorys& factorys)
    {
        Materials   mats;
        for (auto  var : factorys)
        {
            if (!var->supportGPUCull())
                continue;
            auto    result  =   var->getOrCreateCullMaterials(camera);
            if (result.empty()) 
                continue;
            mats.insert(mats.end(),result.begin(),result.end());
        }
        if (mats.empty())
            return;
        Material    mat     =   mats.front();
        auto        pl      =   mat->pipeline(PRI_POINTS);
        /// 当后端未实现 compute pipeline(例如 WebGPU)时,
        /// computeCull/default 管线不会被加载,pl 为 nullptr,直接跳过 GPU 裁剪。
        if (pl == nullptr)
        {
            _ctx.log().error("FEFrustumCull::compute pipeline(computeCull/default) not available,skip GPU cull");
            return;
        }
        auto    cmdPool =   _ctx.device().computeCmdPool();
        CMDPtr      cmd     =   cmdPool->createCmd();
        cmd->begin(true);
        {
            cmd->bindPipeline(pl);
            for (auto& var: mats)
                dispatchGroup(cmd,var,pl);
        }
        cmd->end();
        cmd->submit(_ctx.device().queueCompute());
    }

    void    FEFrustumCull::computeShadow(Camera lights[],uint count,const float4& lodPos,const RFactorys& factorys)
    {
        if (lights == nullptr || count == 0)
            return;
        /// 逐级联收集裁剪材质:级联视锥不同,每级都要独立裁剪
        std::vector<Materials>  lists(count);
        for (auto  var : factorys)
        {
            if (!var->supportGPUCull())
                continue;
            for (uint c = 0; c < count; ++c)
            {
                auto    result  =   var->getOrCreateShadowCullMaterials(c,lights[c],lodPos);
                if (result.empty())
                    continue;
                lists[c].insert(lists[c].end(),result.begin(),result.end());
            }
        }
        Pipeline    pl;
        for (uint c = 0; c < count && pl == nullptr; ++c)
        {
            if (!lists[c].empty())
                pl  =   lists[c].front()->pipeline(PRI_POINTS);
        }
        if (pl == nullptr)
            return;
        /// 一个命令缓冲内绑定一次管线,逐级逐组绑定描述符并派发,最后一次提交
        auto    cmdPool =   _ctx.device().computeCmdPool();
        CMDPtr  cmd     =   cmdPool->createCmd();
        cmd->begin(true);
        cmd->bindPipeline(pl);
        for (uint c = 0; c < count; ++c)
        {
            for (auto& var : lists[c])
                dispatchGroup(cmd,var,pl);
        }
        cmd->end();
        cmd->submit(_ctx.device().queueCompute());
    }

}
