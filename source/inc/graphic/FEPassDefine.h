#pragma     once

/// <summary>
/// 多趟渲染编译开关:0 = 冻结多趟,整帧只保留单 base 趟。
/// 材质纯数据化/分组重构期间用它排除阴影、OIT、选中描边、折射等额外趟的干扰,
/// 相关代码全部保留,重构完成后改回 1 即可恢复
/// </summary>
#define     FE_MULTI_PASS_ENABLED   0

#include    "FEDSetLayout.h"
#include    "FEGraphicEnums.h"

namespace   FE
{
    class   FEMaterial;
    /// <summary>
    /// 趟标识:各 feature 用 FE_PASS_ID("shadow") 之类的常量注册,
    /// 避免 draw 时比较字符串
    /// </summary>
    using   FEPassId    =   uint32;

    /// <summary>
    /// 编译期趟哈希(FNV-1a)
    /// </summary>
    /// <param name="name">趟名</param>
    /// <returns>稳定的 32 位趟标识</returns>
    constexpr   FEPassId    FE_PASS_ID(const char* name)
    {
        uint32  h   =   2166136261u;
        while (*name)
        {
            h   ^=  (uint8)*name++;
            h   *=  16777619u;
        }
        return  h;
    }

    /// <summary>
    /// 一趟的帧缓冲/光栅状态:只回答"这一趟怎么光栅化",
    /// 不包含任何具体效果语义
    /// </summary>
    struct  FE_API  FEPassState
    {
        bool        _depthTest          =   true;
        bool        _depthWrite         =   true;
        bool        _blend              =   false;
        int         _cullMode           =   -1;                     ///< -1=程序默认
        String      _shaderPass         =   "base";                 ///< "base"/"shadow"/"oit"...
        uint        _colorAttachmentCount   =   1;                  ///< 本趟颜色附件数,0 表示无颜色输出
        uint        _sampleCount        =   0;                      ///< 0=沿用母版管线采样数
        /// <summary>
        /// 可选趟管线模板名;非空时该趟使用模板的顶点/着色器布局,
        /// 并要求其 binds 是母版布局的子集
        /// </summary>
        String      _pipeline;
        /// <summary>
        /// 颜色附件格式覆盖;FMT_NONE 表示沿用母版
        /// </summary>
        FEFormat    _colorFormat        =   FMT_NONE;
        /// <summary>
        /// 深度附件格式覆盖;FMT_NONE 表示沿用母版(D32S8)。
        /// 渲染到自定义深度格式的目标(如阴影 D32 深度图)时必须声明,
        /// 动态渲染要求管线深度格式与实际附件一致
        /// </summary>
        FEFormat    _depthFormat        =   FMT_NONE;
        /// <summary>
        /// 深度比较;FEDC_INHERIT 表示沿用母版
        /// </summary>
        int         _depthCompare       =   FEDC_INHERIT;
        bool        _depthBias          =   false;
        float       _depthBiasConstant  =   0.0f;
        float       _depthBiasSlope     =   0.0f;
        float       _depthBiasClamp     =   0.0f;
        bool        _premultipliedAlpha =   false;
        FEStencilState  _stencil;
        /// <summary>
        /// 追加在材质描述符集之后的趟级全局布局(如 OIT 透明层的 set 1),
        /// 按顺序紧跟母版布局,由建趟方保证 set 号连续
        /// </summary>
        DSetLayouts _extraLayouts;
    };

    /// <summary>
    /// 趟描述:标识 + 状态 + 可选的材质覆盖
    /// </summary>
    struct  FE_API  FEPassDesc
    {
        FEPassId    _id     =   0;
        FEPassState _state;
        /// <summary>
        /// 本趟用于绘制的材质(如选中描边材质):
        /// 非空时工厂不再使用节点自身材质,而是直接用它;
        /// 生命周期由建趟方保证,必须覆盖本趟渲染
        /// </summary>
        FEMaterial* _material   =   nullptr;
    };
}
