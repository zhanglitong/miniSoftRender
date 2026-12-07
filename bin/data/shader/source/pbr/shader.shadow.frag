#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_ARB_shading_language_420pack : enable

#include "FEShaderDefine.h"

/// 深度-only 阴影趟:无颜色附件,片元阶段不产生任何输出。
/// 但植物/镂空卡片需要按基础色贴图的 alpha 裁剪,否则叶片所在整张卡片
/// 会被投成实心方片阴影

layout(location = 0) in vec2 inUV;

/// 基础色贴图(与 shader.frag 一致,绑定 6)
layout(set = 0, binding = 6) uniform sampler2D u_BaseColorTex;

/// 与 shader.frag 中的 PBRTexBlock 逐字节一致:
/// 裁剪阈值存放在尾部 _pbrVolume[1].y(PBRTexParams::_volume[5]),<=0 表示关闭
layout(set = 0, binding = 11) uniform PBRTexBlock {
    uint    _pbrTexFlags;
    float   _pbrNormalScale;
    float   _pbrOcclusionStrength;
    float   _pbrEmissiveStrength;
    float   _pbrTransmissionFactor;
    float   _pbrClearcoatStrength;
    float   _pbrClearcoatRoughness;
    float   _pbrIriFactor;
    float   _pbrIriIor;
    float   _pbrIriTmin;
    float   _pbrIriTmax;
    float   _pbrAoTexCoord;
    /// KHR_texture_transform:每槽 2 个 vec4(2x2 矩阵 + 平移)
    vec4    _pbrUvTr[12];
    /// KHR_materials_volume:[0]=(thickness,rgb),[1]=(attenuationDistance,-,-,-)
    vec4    _pbrVolume[2];
};

/// 按贴图槽位(0~5)变换 UV,与 shader.frag 的 applyUvTr 一致
vec2 applyUvTr(int slot, vec2 uv)
{
    vec4 m = _pbrUvTr[slot * 2];
    vec4 t = _pbrUvTr[slot * 2 + 1];
    return vec2(m.x * uv.x + m.y * uv.y + t.x,
                m.z * uv.x + m.w * uv.y + t.y);
}

void main()
{
    float cutoff = _pbrVolume[1].y;
    /// 未开启裁剪(普通不透明材质)直接通过
    if (cutoff <= 0.0)
        return;
    /// 只有绑定了基础色贴图时才可能镂空;默认白色贴图 alpha=1 不会被裁掉
    if ((_pbrTexFlags & 0x00000001u) == 0u)
        return;
    if (texture(u_BaseColorTex, applyUvTr(0, inUV)).a < cutoff)
        discard;
}
