#pragma     once
#include    "FEGraphicEnums.h"


namespace   FE
{
    /// <summary>
    /// 管线与材质共用的渲染状态覆盖集。
    /// 所有三态字段采用统一语义:-1 表示沿用管线 XML/后端默认值,
    /// 其余值覆盖默认值;趟(FEPassState)可在其上再做覆盖。
    /// </summary>
    struct  FERenderState
    {
        /// <summary>
        /// 模板状态(24 字节,4 字节对齐,置于首位消除填充)
        /// </summary>
        FEStencilState  _stencil            =   {};
        /// <summary>
        /// 混合常量 RGBA
        /// </summary>
        float           _blendConstants[4]  =   {0.0f,0.0f,0.0f,0.0f};
        /// <summary>
        /// 深度偏移常量项
        /// </summary>
        float           _depthBiasConstant  =   0.0f;
        /// <summary>
        /// 深度偏移斜率因子
        /// </summary>
        float           _depthBiasSlope     =   0.0f;
        /// <summary>
        /// 深度偏移最大值钳制
        /// </summary>
        float           _depthBiasClamp     =   0.0f;
        /// <summary>
        /// 深度边界下限
        /// </summary>
        float           _depthBoundsMin     =   0.0f;
        /// <summary>
        /// 深度边界上限
        /// </summary>
        float           _depthBoundsMax     =   1.0f;
        /// <summary>
        /// 线宽;<=0 表示沿用管线默认值
        /// </summary>
        float           _lineWidth          =   -1.0f;
        /// <summary>
        /// 面剔除模式:0=双面,1=FRONT,2=BACK,3=FRONT_AND_BACK
        /// </summary>
        int8            _cullMode           =   -1;
        /// <summary>
        /// 深度测试开关
        /// </summary>
        int8            _depthTest          =   -1;
        /// <summary>
        /// 深度写入开关
        /// </summary>
        int8            _depthWrite         =   -1;
        /// <summary>
        /// 深度比较函数(FEDepthCompare)
        /// </summary>
        int8            _depthCompare       =   FEDC_INHERIT;
        /// <summary>
        /// 深度偏移开关
        /// </summary>
        int8            _depthBias          =   -1;
        /// <summary>
        /// 深度边界测试开关
        /// </summary>
        int8            _depthBounds        =   -1;
        /// <summary>
        /// 模板测试开关;>=0 时整体应用 _stencil(比较函数/运算/掩码/参考值)
        /// </summary>
        int8            _stencilEnable      =   -1;
        /// <summary>
        /// 颜色混合开关
        /// </summary>
        int8            _blend              =   -1;
        /// <summary>
        /// 是否使用预乘 alpha(源因子取 ONE)
        /// </summary>
        int8            _premultipliedAlpha =   -1;
        /// <summary>
        /// 颜色混合因子/运算;-1 表示按 _premultipliedAlpha 推导
        /// </summary>
        int8            _blendSrcColor      =   -1;
        int8            _blendDstColor      =   -1;
        int8            _blendColorOp       =   -1;
        int8            _blendSrcAlpha      =   -1;
        int8            _blendDstAlpha      =   -1;
        int8            _blendAlphaOp       =   -1;
        /// <summary>
        /// 填充模式(FEFillMode)
        /// </summary>
        int8            _fillMode           =   -1;
        /// <summary>
        /// 正面朝向(FEFrontFace)
        /// </summary>
        int8            _frontFace          =   -1;
        /// <summary>
        /// 颜色写入掩码,按位对应 R/G/B/A;-1 表示沿用管线默认值
        /// </summary>
        int8            _colorWriteMask     =   -1;
        /// <summary>
        /// 逐字段比较两个渲染状态(不比较结构体填充字节,
        /// 浮点按数值比较,避免 -0.0f 与 0.0f 被误判为不同)
        /// </summary>
        /// <param name="rhs">比较对象</param>
        /// <returns>全部字段一致时返回 true</returns>
        bool    operator==(const FERenderState& rhs) const
        {
            return  _cullMode           ==  rhs._cullMode
                &&  _depthTest          ==  rhs._depthTest
                &&  _depthWrite         ==  rhs._depthWrite
                &&  _depthCompare       ==  rhs._depthCompare
                &&  _depthBias          ==  rhs._depthBias
                &&  _depthBiasConstant  ==  rhs._depthBiasConstant
                &&  _depthBiasSlope     ==  rhs._depthBiasSlope
                &&  _depthBiasClamp     ==  rhs._depthBiasClamp
                &&  _depthBounds        ==  rhs._depthBounds
                &&  _depthBoundsMin     ==  rhs._depthBoundsMin
                &&  _depthBoundsMax     ==  rhs._depthBoundsMax
                &&  _stencilEnable      ==  rhs._stencilEnable
                &&  _stencil            ==  rhs._stencil
                &&  _blend              ==  rhs._blend
                &&  _premultipliedAlpha ==  rhs._premultipliedAlpha
                &&  _blendSrcColor      ==  rhs._blendSrcColor
                &&  _blendDstColor      ==  rhs._blendDstColor
                &&  _blendColorOp       ==  rhs._blendColorOp
                &&  _blendSrcAlpha      ==  rhs._blendSrcAlpha
                &&  _blendDstAlpha      ==  rhs._blendDstAlpha
                &&  _blendAlphaOp       ==  rhs._blendAlphaOp
                &&  _blendConstants[0]  ==  rhs._blendConstants[0]
                &&  _blendConstants[1]  ==  rhs._blendConstants[1]
                &&  _blendConstants[2]  ==  rhs._blendConstants[2]
                &&  _blendConstants[3]  ==  rhs._blendConstants[3]
                &&  _fillMode           ==  rhs._fillMode
                &&  _frontFace          ==  rhs._frontFace
                &&  _lineWidth          ==  rhs._lineWidth
                &&  _colorWriteMask     ==  rhs._colorWriteMask;
        }
        /// <summary>
        /// 逐字段字典序比较,用作管线变体缓存键
        /// </summary>
        /// <param name="rhs">比较对象</param>
        /// <returns>本对象严格小于 rhs 时返回 true</returns>
        bool    operator<(const FERenderState& rhs) const
        {
            if (_stencil            !=  rhs._stencil)           return  _stencil < rhs._stencil;
            if (_blendConstants[0]  !=  rhs._blendConstants[0]) return  _blendConstants[0] < rhs._blendConstants[0];
            if (_blendConstants[1]  !=  rhs._blendConstants[1]) return  _blendConstants[1] < rhs._blendConstants[1];
            if (_blendConstants[2]  !=  rhs._blendConstants[2]) return  _blendConstants[2] < rhs._blendConstants[2];
            if (_blendConstants[3]  !=  rhs._blendConstants[3]) return  _blendConstants[3] < rhs._blendConstants[3];
            if (_depthBiasConstant  !=  rhs._depthBiasConstant) return  _depthBiasConstant < rhs._depthBiasConstant;
            if (_depthBiasSlope     !=  rhs._depthBiasSlope)    return  _depthBiasSlope < rhs._depthBiasSlope;
            if (_depthBiasClamp     !=  rhs._depthBiasClamp)    return  _depthBiasClamp < rhs._depthBiasClamp;
            if (_depthBoundsMin     !=  rhs._depthBoundsMin)    return  _depthBoundsMin < rhs._depthBoundsMin;
            if (_depthBoundsMax     !=  rhs._depthBoundsMax)    return  _depthBoundsMax < rhs._depthBoundsMax;
            if (_lineWidth          !=  rhs._lineWidth)         return  _lineWidth < rhs._lineWidth;
            if (_cullMode           !=  rhs._cullMode)          return  _cullMode < rhs._cullMode;
            if (_depthTest          !=  rhs._depthTest)         return  _depthTest < rhs._depthTest;
            if (_depthWrite         !=  rhs._depthWrite)        return  _depthWrite < rhs._depthWrite;
            if (_depthCompare       !=  rhs._depthCompare)      return  _depthCompare < rhs._depthCompare;
            if (_depthBias          !=  rhs._depthBias)         return  _depthBias < rhs._depthBias;
            if (_depthBounds        !=  rhs._depthBounds)       return  _depthBounds < rhs._depthBounds;
            if (_stencilEnable      !=  rhs._stencilEnable)     return  _stencilEnable < rhs._stencilEnable;
            if (_blend              !=  rhs._blend)             return  _blend < rhs._blend;
            if (_premultipliedAlpha !=  rhs._premultipliedAlpha)return  _premultipliedAlpha < rhs._premultipliedAlpha;
            if (_blendSrcColor      !=  rhs._blendSrcColor)     return  _blendSrcColor < rhs._blendSrcColor;
            if (_blendDstColor      !=  rhs._blendDstColor)     return  _blendDstColor < rhs._blendDstColor;
            if (_blendColorOp       !=  rhs._blendColorOp)      return  _blendColorOp < rhs._blendColorOp;
            if (_blendSrcAlpha      !=  rhs._blendSrcAlpha)     return  _blendSrcAlpha < rhs._blendSrcAlpha;
            if (_blendDstAlpha      !=  rhs._blendDstAlpha)     return  _blendDstAlpha < rhs._blendDstAlpha;
            if (_blendAlphaOp       !=  rhs._blendAlphaOp)      return  _blendAlphaOp < rhs._blendAlphaOp;
            if (_fillMode           !=  rhs._fillMode)          return  _fillMode < rhs._fillMode;
            if (_frontFace          !=  rhs._frontFace)         return  _frontFace < rhs._frontFace;
            return  _colorWriteMask <   rhs._colorWriteMask;
        }
        /// <summary>
        /// 是否全部字段都处于"沿用管线默认值"状态
        /// </summary>
        /// <returns>true 表示没有任何覆盖</returns>
        bool    isDefault() const
        {
            return  *this   ==  FERenderState();
        }
        /// <summary>
        /// 恢复为全部继承管线默认值
        /// </summary>
        void    reset()
        {
            *this   =   FERenderState();
        }
    };

    /// <summary>
    /// 把 src 中已设置(非继承)的字段叠加到 dst,未设置字段保持不变。
    /// 用于"管线默认值 → 材质状态 → 趟状态"的逐级覆盖
    /// </summary>
    /// <param name="dst">被覆盖的状态</param>
    /// <param name="src">覆盖来源</param>
    inline  void    mergeRenderState(FERenderState& dst,const FERenderState& src)
    {
        if (src._cullMode >= 0)
            dst._cullMode           =   src._cullMode;
        if (src._depthTest >= 0)
            dst._depthTest          =   src._depthTest;
        if (src._depthWrite >= 0)
            dst._depthWrite         =   src._depthWrite;
        if (src._depthCompare != FEDC_INHERIT)
            dst._depthCompare       =   src._depthCompare;
        if (src._depthBias >= 0)
        {
            dst._depthBias          =   src._depthBias;
            dst._depthBiasConstant  =   src._depthBiasConstant;
            dst._depthBiasSlope     =   src._depthBiasSlope;
            dst._depthBiasClamp     =   src._depthBiasClamp;
        }
        if (src._depthBounds >= 0)
        {
            dst._depthBounds        =   src._depthBounds;
            dst._depthBoundsMin     =   src._depthBoundsMin;
            dst._depthBoundsMax     =   src._depthBoundsMax;
        }
        if (src._stencilEnable >= 0)
        {
            dst._stencil            =   src._stencil;
            dst._stencil._enable    =   src._stencilEnable != 0;
            dst._stencilEnable      =   src._stencilEnable;
        }
        if (src._blend >= 0)
            dst._blend              =   src._blend;
        if (src._premultipliedAlpha >= 0)
            dst._premultipliedAlpha =   src._premultipliedAlpha;
        if (src._blendSrcColor >= 0)
            dst._blendSrcColor      =   src._blendSrcColor;
        if (src._blendDstColor >= 0)
            dst._blendDstColor      =   src._blendDstColor;
        if (src._blendColorOp >= 0)
            dst._blendColorOp       =   src._blendColorOp;
        if (src._blendSrcAlpha >= 0)
            dst._blendSrcAlpha      =   src._blendSrcAlpha;
        if (src._blendDstAlpha >= 0)
            dst._blendDstAlpha      =   src._blendDstAlpha;
        if (src._blendAlphaOp >= 0)
            dst._blendAlphaOp       =   src._blendAlphaOp;
        if (src._fillMode >= 0)
            dst._fillMode           =   src._fillMode;
        if (src._frontFace >= 0)
            dst._frontFace          =   src._frontFace;
        if (src._lineWidth > 0.0f)
            dst._lineWidth          =   src._lineWidth;
        if (src._colorWriteMask >= 0)
            dst._colorWriteMask     =   src._colorWriteMask;
    }

    /// <summary>
    /// 三态渲染状态解析后的实际值:用于后端创建管线时直接读取
    /// </summary>
    struct  FERenderStateValue
    {
        bool            _depthTest          =   true;
        bool            _depthWrite         =   true;
        bool            _blend              =   false;
        bool            _premultipliedAlpha =   false;
        bool            _depthBias          =   false;
        bool            _depthBounds        =   false;
        bool            _stencilEnable      =   false;
        int             _cullMode           =   2;
        int             _depthCompare       =   FEDC_LESS_EQUAL;
        int             _fillMode           =   FEFM_FILL;
        int             _frontFace          =   FEFF_COUNTER_CLOCKWISE;
        int             _colorWriteMask     =   0xF;
        int             _blendSrcColor      =   FEBF_SRC_ALPHA;
        int             _blendDstColor      =   FEBF_ONE_MINUS_SRC_ALPHA;
        int             _blendColorOp       =   FEBO_ADD;
        int             _blendSrcAlpha      =   FEBF_ONE;
        int             _blendDstAlpha      =   FEBF_ONE_MINUS_SRC_ALPHA;
        int             _blendAlphaOp       =   FEBO_ADD;
        float           _depthBiasConstant  =   0.0f;
        float           _depthBiasSlope     =   0.0f;
        float           _depthBiasClamp     =   0.0f;
        float           _depthBoundsMin     =   0.0f;
        float           _depthBoundsMax     =   1.0f;
        float           _lineWidth          =   1.0f;
        FEStencilState  _stencil            =   {};
    };

    /// <summary>
    /// 把三态渲染状态解析为实际值,-1 回落到引擎默认值
    /// </summary>
    /// <param name="state">三态渲染状态</param>
    /// <returns>解析后的实际状态</returns>
    inline  FERenderStateValue resolveRenderState(const FERenderState& state)
    {
        FERenderStateValue  value;
        value._depthTest            =   (state._depthTest < 0) ? true : (state._depthTest != 0);
        value._depthWrite           =   (state._depthWrite < 0) ? true : (state._depthWrite != 0);
        value._blend                =   state._blend > 0;
        value._premultipliedAlpha   =   state._premultipliedAlpha > 0;
        value._depthBias            =   state._depthBias > 0;
        value._depthBounds          =   state._depthBounds > 0;
        value._stencilEnable        =   (state._stencilEnable >= 0)
                                    ?   (state._stencilEnable != 0)
                                    :   state._stencil._enable;
        value._cullMode             =   (state._cullMode >= 0) ? state._cullMode : 2;
        value._depthCompare         =   (state._depthCompare == FEDC_INHERIT)
                                    ?   FEDC_LESS_EQUAL
                                    :   state._depthCompare;
        value._fillMode             =   (state._fillMode >= 0) ? state._fillMode : FEFM_FILL;
        value._frontFace            =   (state._frontFace >= 0) ? state._frontFace : FEFF_COUNTER_CLOCKWISE;
        value._colorWriteMask       =   (state._colorWriteMask >= 0) ? state._colorWriteMask : 0xF;
        value._blendSrcColor        =   (state._blendSrcColor >= 0)
                                    ?   state._blendSrcColor
                                    :   (value._premultipliedAlpha ? FEBF_ONE : FEBF_SRC_ALPHA);
        value._blendDstColor        =   (state._blendDstColor >= 0) ? state._blendDstColor : FEBF_ONE_MINUS_SRC_ALPHA;
        value._blendColorOp         =   (state._blendColorOp >= 0) ? state._blendColorOp : FEBO_ADD;
        value._blendSrcAlpha        =   (state._blendSrcAlpha >= 0) ? state._blendSrcAlpha : FEBF_ONE;
        value._blendDstAlpha        =   (state._blendDstAlpha >= 0) ? state._blendDstAlpha : FEBF_ONE_MINUS_SRC_ALPHA;
        value._blendAlphaOp         =   (state._blendAlphaOp >= 0) ? state._blendAlphaOp : FEBO_ADD;
        value._depthBiasConstant    =   state._depthBiasConstant;
        value._depthBiasSlope       =   state._depthBiasSlope;
        value._depthBiasClamp       =   state._depthBiasClamp;
        value._depthBoundsMin       =   state._depthBoundsMin;
        value._depthBoundsMax       =   state._depthBoundsMax;
        value._lineWidth            =   (state._lineWidth > 0.0f) ? state._lineWidth : 1.0f;
        value._stencil              =   state._stencil;
        value._stencil._enable      =   value._stencilEnable;
        return  value;
    }
    /// <summary>
    /// 材质渲染状态别名:与管线共用同一套三态字段
    /// </summary>
    using   FEMaterialState =   FERenderState;
}
