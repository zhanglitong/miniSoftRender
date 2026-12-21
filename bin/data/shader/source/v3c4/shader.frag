#version 450

#include "FEShaderDefine.h"

layout (location = 0) in        vec4    inColor;
layout (location = 1) flat  in  uint    inFlagBits;
/// 实例材质下标:作材质参数表的数组下标(与 shader.vert 的 outMatId 对应)
layout (location = 2) flat  in  int     inMatId;
layout (location = 0) out       vec4    outFragColor;

/// 材质参数表项:布局必须与 C++ FE::V3C4Params、管线 XML 的 materials 段
/// (block=V3C4ParamBlock,stride=16)逐字节一致
struct  V3C4Param
{
    /// 基础色系数:乘到顶点色/实例色上,白色表示不改色
    vec4    _tint;
};

/// 引擎全局 UBO(所有非 UI 材质共用):
/// EngineState=选中高亮;UBOSky=天空参数与 CPU 算好的昼夜门控
layout (binding = SB_Global) uniform EngineGlobalBlock
{
    UBOSky       _sky;
    EngineState  _engineState;
};

/// 材质参数表:同一着色器程序的材质实例共用一块 storage buffer,
/// 以实例 matId 作数组下标取本实例的这一份(不再为每个材质分配独立 UBO)
layout (std430, set = 0, binding = 11) readonly buffer V3C4ParamBlock
{
    V3C4Param   _v3c4Params[];
};

/// 本实例的基础色系数:matId 无效(-1)或超出参数表长度时退化为白色,
/// 避免越界读取,同时保证未登记材质的实例色不被意外染色
vec4    materialTint()
{
    if (inMatId < 0 || inMatId >= int(_v3c4Params.length()))
        return  vec4(1.0);
    return  _v3c4Params[inMatId]._tint;
}

void main()
{
    outFragColor    =   inColor * materialTint();
    /// 选中高亮由屏幕空间描边合成趟绘制,这里不再整体填充选中色
    /// LDR 直出:混合结果仍为 sRGB 值,解码为线性后乘线性天空门控,
    /// 由 sRGB 交换链在写入时完成编码
    outFragColor.rgb    =   pow(outFragColor.rgb, vec3(2.2)) * skyEnvGain(_sky);
}
