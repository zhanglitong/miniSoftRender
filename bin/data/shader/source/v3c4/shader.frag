#version 450

#include "FEShaderDefine.h"

layout (location = 0) in        vec4    inColor;
layout (location = 1) flat  in  uint    inFlagBits;
layout (location = 0) out       vec4    outFragColor;

/// 引擎全局 UBO(所有非 UI 材质共用):
/// EngineState=选中高亮;UBOSky=天空参数与 CPU 算好的昼夜门控
layout (binding = SB_Global) uniform EngineGlobalBlock
{
    UBOSky       _sky;
    EngineState  _engineState;
};

void main()
{
    outFragColor    =   inColor;
    /// 选中高亮:与高亮色混合
    if (isSelected(inFlagBits))
    {
        vec4    hl          =   unpackColor(_engineState.selectColor);
        outFragColor.rgb    =   mix(outFragColor.rgb, hl.rgb, 0.5);
    }
    /// LDR 直出:混合结果仍为 sRGB 值,解码为线性后乘线性天空门控,
    /// 由 sRGB 交换链在写入时完成编码
    outFragColor.rgb    =   pow(outFragColor.rgb, vec3(2.2)) * skyEnvGain(_sky);
}