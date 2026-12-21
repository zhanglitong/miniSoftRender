#pragma     once
#include    "../FEKeyValues.hpp"
#include    "../FEMutex.hpp"
#include    "../graphic/FEPipeline.h"

namespace   FE
{
    class   FEContext;
    class   FEMaterialType;

    /// <summary>
    /// 材质管理系统:按着色器程序懒创建材质类型,集中持有母版管线、
    /// 趟变体管线与趟着色器缓存。材质实例只向这里申请类型,
    /// 同类材质的 GPU 资源由类型共享
    /// </summary>
    class   FE_API  FEMaterialSystem
    {
    public:
        using   TypeMap =   std::map<String,SharedPtr<FEMaterialType>>;
    public:
        /// <summary>
        /// 以渲染上下文构造材质管理系统(不创建任何 GPU 资源)
        /// </summary>
        /// <param name="ctx">渲染上下文</param>
        FEMaterialSystem(FEContext& ctx);
        /// <summary>
        /// 析构:释放全部材质类型(须先于设备销毁)
        /// </summary>
        ~FEMaterialSystem();
        /// <summary>
        /// 取指定程序的材质类型,不存在时创建。
        /// 后台加载线程会并发调用,内部加锁
        /// </summary>
        /// <param name="program">着色器程序名(类型标识)</param>
        /// <returns>材质类型;program 为空时为 nullptr</returns>
        SharedPtr<FEMaterialType>   type(const String& program);
        /// <summary>
        /// 获取已创建的材质类型数量(诊断用)
        /// </summary>
        /// <returns>类型数量</returns>
        size_t      typeCount() const;
    private:
        /// <summary>
        /// 所属渲染上下文
        /// </summary>
        FEContext&  _ctx;
        /// <summary>
        /// 按程序名索引的材质类型
        /// </summary>
        TypeMap     _types  =   {};
        /// <summary>
        /// 类型表的并发保护(后台加载线程与渲染线程同时取类型)
        /// </summary>
        mutable FEMutex _mutex;
        /// <summary>
        /// 类型编号分配游标(单调递增,从 1 开始,0 保留为未分配)
        /// </summary>
        uint32      _nextId     =   0;
    };
}
