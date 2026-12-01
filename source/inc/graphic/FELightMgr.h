#pragma     once
#include    "FELight.h"
#include    "FELightPoint.h"
#include    "FELightDir.h"

namespace   FE
{
    /// <summary>
    /// 灯光管理器,按名称索引管理场景中的全部灯光
    /// </summary>
    class   FE_API  FELightMgr
        : public FEObject
        , public FEKeyValues<String,Light>
    {
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FELightMgr(FEContext& ctx)
            :FEObject(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源灯光管理器</param>
        FELightMgr(const FELightMgr& other)
            :FEObject(other)
        {}
        /// <summary>
        /// 获取所有可见灯光对象数量
        /// </summary>
        /// <returns>可见灯光数量</returns>
        size_t  count() const
        {
            size_t  cnt   =   0;
            for (auto& var : data())
            {
                cnt +=  var.second->flags().hasFlag(FLAG_VISIBLE) ? 1 :0;
            }
            return  cnt;
        }
        /// <summary>
        /// 获取灯光数据实际占用的内存大小
        /// </summary>
        /// <returns>字节数</returns>
        size_t  bytes() const
        {
            return  count() * sizeof(LightData);
        }
    };

    /// <summary>
    /// 灯光管理器智能指针别名
    /// </summary>
    using   LightMgr    =   SharedPtr<FELightMgr>;
}
