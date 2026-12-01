#pragma     once
#include    "FEMaterial.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEMaterialCull,"{2C8750B6-9D4A-4DFE-894E-DD88C182AA07}");
    /// <summary>
    /// 计算剔除材质:使用 computeCull 计算管线完成 GPU 端视锥/遮挡剔除,
    /// 参数与结果分别走主机可见的 UBO/SBO
    /// </summary>
    class   FE_API  FEMaterialCull:public FEMaterial
    {
    public:
        using   CullParamObject     =   TBlock<CullParam,HOST_COHERENT_BIT>;
        using   CullResultObject    =   TStorge<CullResult,HOST_COHERENT_BIT>;
    public:
        IMPLEMENT_CLASS_REFLECT(FEMaterialCull)
    public:
        /// <summary>
        /// 以渲染上下文构造剔除材质并初始化计算管线
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FEMaterialCull(FEContext& ctx)
            :FEMaterial(ctx)
            ,_cullParam(ctx)
            ,_cullResult(ctx)
        {
            /// 管线查询与描述符集分配需与渲染线程互斥
            FEMutex::ScopeLock  lock(ctx.device().gpuMutex());
            Pipeline    result;
            if(_ctx.device().pipelines().query("computeCull/default",result))
            {
                for (size_t i = 0; i < PRI_MAX; i++)
                {
                    _pipelines[i]   =   result;
                }
                _dsets  =   result->createDSets();
            }
            /// <summary>
            /// 自动将系统数据与材质所需数据关联起来
            /// </summary>
            autoAttach();
            /// <summary>
            /// 更新数据
            /// </summary>
            update();
        }
        /// <summary>
        /// 拷贝构造:复制剔除参数并重新建立计算管线与描述符
        /// </summary>
        /// <param name="other">源材质</param>
        FEMaterialCull(const FEMaterialCull& other)
            :FEMaterial(other)
            ,_cullParam(other._ctx)
            ,_cullResult(other._ctx)
        {
            _cullParam._value   =   other._cullParam._value;
            _cullParam.update();
            setup("computeCull/default");
            /// <summary>
            /// 自动将系统数据与材质所需数据关联起来
            /// </summary>
            autoAttach();
            /// <summary>
            /// 更新数据
            /// </summary>
            update();
        }
        /// <summary>
        /// 析构:持锁释放参数与结果的 GPU 缓冲
        /// </summary>
        virtual ~FEMaterialCull()
        {
            /// 成员析构发生在本体之后,先持锁把 GPU 缓冲显式释放掉
            FEMutex::ScopeLock  lock(_ctx.device().gpuMutex());
            _cullParam._gpu     =   nullptr;
            _cullResult._gpu    =   nullptr;
        }
    public:
        /// <summary>
        /// 剔除参数 UBO
        /// </summary>
        CullParamObject     _cullParam;
        /// <summary>
        /// 剔除结果 SBO
        /// </summary>
        CullResultObject    _cullResult;
    };

    using   MaterialCull    =   SharedPtr<FEMaterialCull>;
}
