#pragma     once

#include    <unordered_map>
#include    "../node/FENode.hpp"
#include    "FEMaterial.hpp"

namespace   FE
{
    /// <summary>
    /// 材质内容去重:把参数与贴图内容一致的材质合并为共享实例,
    /// 减少材质对象、管线变体与描述符集的重复创建。
    /// 持有实例专属 GPU 状态的材质(如蒙皮材质的骨骼矩阵 SBO)在 fingerprint()
    /// 中返回空键,天然不参与合并
    /// </summary>
    class   FEMaterialOptimizer
    {
    public:
        /// <summary>
        /// 对节点树做材质内容去重(递归处理子节点)
        /// </summary>
        /// <param name="roots">根节点列表</param>
        /// <returns>被合并掉的材质数量</returns>
        static  size_t  dedup(const Nodes& roots)
        {
            MaterialMap     materials;
            size_t          merged  =   0;
            for (auto& node : roots)
            {
                /// 没有节点根时无需去重(如仅读取播放器/材质)
                if (node != nullptr)
                    merged  +=  dedupNode(node,materials);
            }
            return  merged;
        }
    protected:
        /// <summary>
        /// 内容指纹 → 首次出现的材质实例
        /// </summary>
        using   MaterialMap =   std::unordered_map<FEMd5Key,Material>;
        /// <summary>
        /// 递归处理单个节点:命中已有指纹时把节点材质换成首次出现的实例
        /// </summary>
        /// <param name="node">当前节点</param>
        /// <param name="materials">内容指纹 → 首次出现的材质</param>
        /// <returns>本节点被合并掉的材质数量(0 或 1)</returns>
        static  size_t  dedupNode(Node node,MaterialMap& materials)
        {
            size_t      merged  =   0;
            Material    mat     =   node->material();
            if (mat != nullptr)
            {
                const   FEMd5Key    key =   mat->fingerprint();
                /// 指纹为空表示内容不可判定,该材质不参与合并,但继续处理子节点
                if (!key.isNull())
                {
                    auto    itr =   materials.find(key);
                    if (itr != materials.end())
                    {
                        node->setMaterial(itr->second.get());
                        merged  =   1;
                    }
                    else
                    {
                        materials.emplace(key,mat);
                    }
                }
            }
            for (auto& child : node->children())
                merged  +=  dedupNode(child,materials);
            return  merged;
        }
    };
}
