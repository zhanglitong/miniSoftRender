#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_ARB_shading_language_420pack : enable

#include "FEShaderDefine.h"

/// 阴影趟只消费位置、蒙皮与实例变换;其余母版顶点属性由同一 VBO 提供
layout(location = 0) in vec3  inPos;
layout(location = 2) in ivec3 intPart;
layout(location = 3) in vec3  trans;
layout(location = 4) in vec3  scale;
layout(location = 5) in vec4  rot;

/// glTF JOINTS_0 / WEIGHTS_0(每顶点 4 骨骼影响)
layout(location = 10) in uvec4 inBoneIndex;
layout(location = 11) in vec4  inBoneWeight;

/// 引擎全局 UBO(SB_Global):EngineState 结构体在 std140 下按 16 字节对齐,
/// 光源矩阵自然落在偏移 112;不能补 uint 填充,否则字段整体后移 16 字节。
layout(set = 0, binding = SB_Global) uniform EngineGlobalBlock {
    UBOSky      _sky;
    EngineState _engineState;
    mat4        _shadowVP[3];
    mat4        _shadowVPNow;
};

/// 蒙皮矩阵(与母版 pbrSkin 顶点着色器共用同一 storage buffer)
layout(set = 0, binding = SB_Skin) readonly buffer SkinBlock {
    mat4 _bones[];
};

vec3 qtransform(vec4 q, vec3 v)
{
    return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v);
}

/// 线性混合蒙皮(LBS);权重和为 0 时退回绑定姿态
void skinVertex(inout vec3 pos)
{
    float   wsum    =   inBoneWeight.x + inBoneWeight.y + inBoneWeight.z + inBoneWeight.w;
    if (wsum <= 0.0)
        return;

    float   invW    =   1.0 / wsum;
    vec4    skinnedPos  =   vec4(0.0);
    for (int i = 0; i < 4; ++i)
    {
        float   w   =   inBoneWeight[i] * invW;
        if (w <= 0.0)
            continue;
        skinnedPos  +=  _bones[inBoneIndex[i]] * vec4(pos, 1.0) * w;
    }
    pos =   skinnedPos.xyz;
}

void main()
{
    vec3    localPos    =   inPos;
    skinVertex(localPos);

    /// 实例变换:与母版顶点着色器保持一致
    vec3 tPos       =   qtransform(rot, localPos * scale) + trans + intPart;
    gl_Position     =   _shadowVPNow * vec4(tPos, 1.0);
    gl_PointSize    =   1.0;
}
