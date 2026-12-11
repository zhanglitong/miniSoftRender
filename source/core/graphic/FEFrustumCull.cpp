
#include    "../inc/graphic/FEFrustumCull.h"
#include    "../inc/material/FEMaterialCull.hpp"

namespace   FE
{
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
            {
                auto    cullMat =   var->as<FEMaterialCull>();
                uint    nLength =   cullMat->_cullParam._value._count;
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
                    continue;
                binds.firstSet      =   uint32(firstSet);
                binds.offsetCount   =   0;
                binds.offsets       =   nullptr;
                binds.plBindPoint   =   PL_COMPUTE;
                binds.plLayout      =   pl->nativeLayout();
                cmd->bindDescriptors(binds);
                cmd->dispatch(xGrp,1,1);
            }
        }
        cmd->end();
        cmd->submit(_ctx.device().queueCompute());
    }

}
