#pragma     once

#include    <type_traits>
#include    <functional>
#include    "../FEObject.h"
#include    "../FEColor.hpp"
#include    "../mesh/FEMeshHelper.hpp"
#include    "../mesh/FEAttributeLibrary.hpp"
#include    "FEGeometry.hpp"

namespace   FE
{

    /// <summary>
    /// 参数化几何体基类: 声明由属性集生成网格的抽象接口
    /// </summary>
    class   FE_API  FEGeometryParam :public FEGeometry
    {
    public:
        /// <summary>
        /// 构造参数化几何体
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEGeometryParam(FEContext& ctx)
            :FEGeometry(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        FEGeometryParam(const FEGeometryParam& other) = default;
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEGeometryParam()
        {}
        /// <summary>
        /// 根据属性集生成网格
        /// </summary>
        /// <param name="inputs">顶点属性集(决定输出位置/法线/UV/颜色等具体属性)</param>
        /// <returns>生成好的网格对象, 失败返回 nullptr</returns>
        virtual Mesh    triangular(const Attrs& inputs)    =   0;
        /// <summary>
        /// 萃取几何体的结构边线(线框): 只取外形轮廓, 不做曲面细分
        /// </summary>
        /// <returns>只含位置属性的线段网格, 无结构边时返回 nullptr</returns>
        virtual Mesh    extractEdge()   =   0;
    };
    /// <summary>
    /// 带参数结构体的几何体模板: 持有具体参数并提供序列化支持
    /// 模板参数 TParam: 几何体参数结构体类型(FEParamXxx)
    /// </summary>
    template<typename   TParam>
    class   TFEGeometryParam :public FEGeometryParam
    {
    public:
        /// <summary>
        /// 构造参数化几何体
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        TFEGeometryParam(FEContext& ctx)
            :FEGeometryParam(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">源几何体</param>
        TFEGeometryParam(const TFEGeometryParam& other) = default;
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~TFEGeometryParam()
        {}
        /// <summary>
        /// 获取参数(可修改)
        /// </summary>
        /// <returns>参数结构体引用</returns>
        inline  auto&   param()
        {
            return  _param;
        }
        /// <summary>
        /// 获取参数(只读)
        /// </summary>
        /// <returns>参数结构体常量引用</returns>
        const   auto&   param() const
        {
            return  _param;
        }
        /// <summary>
        /// 萃取结构边线: 默认返回空, 具备结构边的具体几何体覆盖该接口
        /// </summary>
        /// <returns>无结构边时返回 nullptr</returns>
        virtual Mesh    extractEdge() override
        {
            return  nullptr;
        }
    protected:
        /// <summary>
        /// 子类实现: 序列化自身需要保存的数据
        /// </summary>
        /// <param name="writer">写入器</param>
        /// <param name="chk">数据块信息</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">序列化上下文</param>
        virtual void    serializeTraits(FEWriter& writer,FEChunkInf& chk ,uint version,FESerializeCtx& ctx) const override
        {
            UNUSED(chk,version);
            /// 参数结构体是紧凑 POD: 文本格式整块按 base64 保存,
            /// 二进制仍按原样写原始字节(所有几何体子类共用同一条读写路径)
            writer.write(_param,FEWriter::Tag{ctx._hTag,"param","base64",FEWriter::Tag::DD_ATTR});
        }
        /// <summary>
        /// 子类实现,只关注自己需要读取的数据
        ///
        /// 需要优化属性部分，可以直接用索引号，从系统库中找
        /// </summary>
        /// <param name="reader">读取器</param>
        /// <param name="chk">数据块信息</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">序列化上下文</param>
        virtual void    deserializeTraits(FEReader& reader,const FEChunkInf& chk ,uint version,FESerializeCtx& ctx) override
        {
            UNUSED(chk,version);
            reader.read(_param,FEWriter::Tag{ctx._hTag,"param","base64",FEWriter::Tag::DD_ATTR});
        }
    protected:
        /// <summary>
        /// 几何体具体的参数数据
        /// </summary>
        TParam      _param  =   {};
    };
}

