#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_ARB_shading_language_420pack : enable

#include "FEShaderDefine.h"

/// 阴影趟消费位置与实例变换;母版其余顶点属性仍由同一 VBO 提供,
/// 未声明即不参与本趟,顶点布局无需另建
layout(location = 0) in vec3  inPos;
layout(location = 8) in vec2  inUV;
layout(location = 2) in ivec3 intPart;
layout(location = 3) in vec3  trans;
layout(location = 4) in vec3  scale;
layout(location = 5) in vec4  rot;
/// 实例材质下标(matId 作材质参数表的数组下标)
layout(location = 12) in int  matId;

/// 基础色贴图 UV:片元阶段据此做 alpha 裁剪(树叶等镂空卡片)
layout(location = 0) out vec2 outUV;
/// 实例材质下标:片元阶段据此索引材质参数表
layout(location = 1) flat out int outMatId;

/// 从引擎全局 UBO(SB_Global)取光源矩阵。
/// EngineState 作为结构体成员在 std140 下按 16 字节对齐,紧随其后即偏移 112,
/// 不能再补 uint 填充,否则整段字段会额外后移 16 字节。
layout(set = 0, binding = SB_Global) uniform EngineGlobalBlock {
    UBOSky      _sky;
    EngineState _engineState;
    mat4        _shadowVP[3];
    mat4        _shadowVPNow;
};

vec3 qtransform(vec4 q, vec3 v)
{
    return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v);
}

void main()
{
    /// 实例变换:与母版顶点着色器保持完全一致(量化整数坐标 + 平移)
    vec3 tPos       =   qtransform(rot, inPos * scale) + trans + intPart;
    gl_Position     =   _shadowVPNow * vec4(tPos, 1.0);
    outUV           =   inUV;
    outMatId        =   matId;
    /// 点图元变体要求显式写 PointSize,否则 Vulkan 校验层报错
    gl_PointSize    =   1.0;
}
