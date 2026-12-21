#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_ARB_shading_language_420pack : enable

#include "FEShaderDefine.h"

layout(location = 0) in vec3  inPos;
layout(location = 1) in vec4  inNor;
layout(location = 8) in vec2  inUV;
layout(location = 2) in ivec3 intPart;
layout(location = 3) in vec3  trans;
layout(location = 4) in vec3  scale;
layout(location = 5) in vec4  rot;
/// 实例材质下标(matId 作材质参数表的数组下标)
layout(location = 12) in int  matId;

layout(set = 0, binding = 0) uniform CameraBlock {
    CameraData _camera;
};

layout(location = 0) out vec3 outPos;
layout(location = 1) out vec3 outNor;
layout(location = 2) out vec2 outUV;
/// 实例材质下标:片元阶段据此索引材质参数表
layout(location = 3) flat out int outMatId;

vec3 qtransform(vec4 q, vec3 v)
{
    return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v);
}

/// 水面顶点:与 PBR 母版一致的世界空间实例变换
void main()
{
    vec3 tPos        =   qtransform(rot, inPos * scale) + trans + intPart;
    mat3 matLocalN   =   mat3(qtransform(rot, vec3(1.0, 0.0, 0.0)),
                              qtransform(rot, vec3(0.0, 1.0, 0.0)),
                              qtransform(rot, vec3(0.0, 0.0, 1.0)));
    outPos           =   tPos;
    outNor           =   matLocalN * inNor.xyz;
    outUV            =   inUV;
    outMatId         =   matId;
    gl_PointSize     =   1.0;
    gl_Position      =   _camera._vp * vec4(tPos, 1.0);
}
