#pragma     once

#include    <type_traits>
#include    <functional>
#include    "../FEObject.h"
#include    "../FEUserObject.hpp"
#include    "../FEMeshLibrary.hpp"
#include    "../FEWriterHelper.hpp"
#include    "../FEReaderHelper.hpp"
#include    "../mesh/FEAttributeLibrary.hpp"
namespace   FE
{
    DEFINE_CLASS_UUID(FEGeometry,"{13D495E7-5B19-4B4D-9A71-8AD7AC8033B2}");

    /// <summary>
    /// 几何体基类: 所有具体几何体对象的共同父类, 由上下文创建并管理
    /// </summary>
    class   FE_API  FEGeometry :public FEObject,public FECountGuard<FEGeometry>
    {
        IMPLEMENT_CLASS_REFLECT(FEGeometry)
    public:
        /// <summary>
        /// 构造几何体
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometry(FEContext& ctx)
            :FEObject(ctx)
        {}

        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometry(const FEGeometry& other)
            :FEObject(other)
        {}
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometry()
        {}
    };
    /// <summary>
    /// 几何体对象的共享指针别名
    /// </summary>
    using   Geometry    =   SharedPtr<FEGeometry>;
    /// <summary>
    /// 几何体对象列表别名
    /// </summary>
    using   Geometrys   =   std::vector<Geometry>;
}

