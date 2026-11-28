#version 450

#include "FEShaderDefine.h"

/// 选中描边遮罩趟:只把选中对象写进遮罩(1.0),其余片元直接丢弃。
/// 顶点接口与 v3c4/shader.vert 的 flagBits(location = 1, flat)一致
layout(location = 1) flat in uint inFlagBits;

layout(location = 0) out vec4 outMask;

void main()
{
    if (!isSelected(inFlagBits))
        discard;
    outMask = vec4(1.0);
}
