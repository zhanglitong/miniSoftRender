#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_ARB_shading_language_420pack : enable
/// 按参数表里的描述符索引从纹理描述符数组取样(索引逐实例非一致)
#extension GL_EXT_nonuniform_qualifier : require

#include "FEShaderDefine.h"

/// 深度-only 阴影趟:无颜色附件,片元阶段不产生任何输出。
/// 但植物/镂空卡片需要按基础色贴图的 alpha 裁剪,否则叶片所在整张卡片
/// 会被投成实心方片阴影

layout(location = 0) in vec2 inUV;
/// 实例材质下标(顶点阶段透传),用于索引材质参数表
layout(location = 1) flat in int matId;

/// 基础色贴图与 shader.frag 一致,取自全局纹理描述符数组(descriptor index)
layout(set = BINDLESS_TEX_SET, binding = BINDLESS_TEX_BINDING)
    uniform sampler2D u_Tex[BINDLESS_TEX_CAPACITY];

/// 与 shader.frag 完全一致:PBR 参数块按实例 matId 索引同一块 storage buffer。
/// 裁剪阈值存放在尾部 _pbrVolume[1].y(PBRParams::_volume[5]),<=0 表示关闭
struct  PBRParam
{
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
    /// 纹理描述符索引表(与 shader.frag 一致):下标指向全局纹理描述符数组
    uint    _texHandle[6];
    /// 对齐填充:std430 下每个实例步长必须是 16 的倍数
    uint    _texPad[2];
    /// 基础 PBR 因子(与 shader.frag / C++ PBRParams 逐字节一致,
    /// 阴影片元不读取,但数组元素步长必须相同才能按 matId 正确定位)
    vec4    _diffuse;
    vec4    _emissive;
    vec4    _spacular;
    float   _roughness;
    float   _metallic;
    vec2    _pbrPad;
};

layout(std430, set = 0, binding = 11) readonly buffer PBRParamBlock
{
    PBRParam _pbrParams[];
};

/// 本实例参数块:matId 无效或越界时退化到 0 号槽位
#define PBR_MAT     _pbrParams[(matId >= 0 && matId < int(_pbrParams.length())) ? matId : 0]
#define _pbrTexFlags    PBR_MAT._pbrTexFlags
#define _pbrUvTr        PBR_MAT._pbrUvTr
#define _pbrVolume      PBR_MAT._pbrVolume
#define _texHandle      PBR_MAT._texHandle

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
    if (texture(u_Tex[nonuniformEXT(_texHandle[0])], applyUvTr(0, inUV)).a < cutoff)
        discard;
}
