#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_ARB_shading_language_420pack : enable

#include "FEShaderDefine.h"

/// 选中描边遮罩趟:只把选中对象写进遮罩(1.0),其余片元直接丢弃。
/// 顶点接口与 pbr/shader.vert 的 outFlagBits(location = 4, flat)一致
layout(location = 4) flat in uint inFlagBits;

layout(location = 0) out vec4 outMask;

void main()
{
    if (!isSelected(inFlagBits))
        discard;
    outMask = vec4(1.0);
}
