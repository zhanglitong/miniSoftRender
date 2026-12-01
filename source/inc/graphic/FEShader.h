#pragma     once
#include    <iostream>
#include    <stdio.h>
#include    <vector>
#include    <memory>

#include    "../FEDefine.h"
#include    "../FELog.hpp"
#include    "../FEObject.h"
#include    "../FEFormat.hpp"
#include    "../FEBuffer.hpp"
#include    "../FEFormatHelper.hpp"

#include    "RSObject.h"
#include    "FEShaderType.hpp"
#include    "FEGraphicEnumsHelper.hpp"

namespace   FE
{

    /// <summary>
    /// 顶点输入步进速率
    /// </summary>
    enum    FEInputRate :uint16_t
    {
        V_INPUT_VERTEX     =   0,       ///< 逐顶点
        V_INPUT_INSTANCE   =   1,       ///< 逐实例
    } ;

    /// <summary>
    /// 单个顶点输入属性描述
    /// </summary>
    struct  FEInputDesc
    {
        uint16_t        binding     =   0;                      ///< 绑定槽位
        uint16_t        location    =   0;                      ///< 着色器 location
        uint32_t        offset      =   0;                      ///< 在顶点结构中的偏移
        FEFormat        format      =   FMT_R32G32B32A32_FLOAT; ///< 数据格式
        FEInputSlot     slot        =   IS_VERTEX_POS;          ///< 对应输入槽语义
    };

    /// <summary>
    /// 顶点输入属性描述列表
    /// </summary>
    using   InputDescs =   std::vector<FEInputDesc>;

    /// <summary>
    /// 顶点输入绑定描述
    /// </summary>
    struct  FEInputBindDesc
    {
        uint16_t        binding     =   0;                  ///< 绑定槽位
        FEInputRate     inputRate   =   V_INPUT_VERTEX;     ///< 步进速率
        uint32_t        stride      =   0;                  ///< 单条数据步长
        InputDescs      inputs;                             ///< 属性描述列表
    };

    /// <summary>
    /// 顶点输入绑定描述列表
    /// </summary>
    using   InputBinds =   std::vector<FEInputBindDesc>;


    /// <summary>
    /// 着色器抽象基类
    /// </summary>
    class   FE_API  FEShader :public RSObject
    {
    public:
        /// <summary>
        /// 着色器创建参数
        /// </summary>
        struct  CreateInfo
        {
            Buffer          _buffer;        ///< 着色器字节码缓冲
            ShaderTypes     _shaderType;    ///< 着色器阶段
        };
    public:
        /// <summary>
        /// 构造函数
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEShader(FEContext& ctx)
            :RSObject(ctx)
        {}

        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">源着色器</param>
        FEShader(const FEShader& other)
            :RSObject(other)
        {
            _cInfo  =   other._cInfo;
        }
        /// <summary>
        /// 获取着色器创建参数
        /// </summary>
        /// <returns>创建参数常量引用</returns>
        const auto& cInfo() const
        {
            return  _cInfo;
        }
        /// <summary>
        /// 创建着色器
        /// </summary>
        /// <param name="info">创建参数</param>
        /// <returns>是否创建成功</returns>
        virtual bool    create(const CreateInfo& info)  =   0;

    protected:
        CreateInfo  _cInfo;     ///< 着色器创建参数
    };


    /// <summary>
    /// 着色器智能指针别名
    /// </summary>
    using   Shader      =   SharedPtr<FEShader>;
    /// <summary>
    /// 着色器智能指针别名
    /// </summary>
    using   ShaderPtr   =   SharedPtr<FEShader>;
    /// <summary>
    /// 着色器指针列表
    /// </summary>
    using   Shaders     =   std::vector<Shader>;
}


