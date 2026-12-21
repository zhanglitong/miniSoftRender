#version 450
#extension GL_ARB_separate_shader_objects : enable
#extension GL_ARB_shading_language_420pack : enable

#include "FEShaderDefine.h"

layout(set = 0, binding = 0) uniform CameraBlock {
    CameraData _camera;
};

/// 引擎全局 UBO(与 PBR 完全一致的前缀 + 末尾反射矩阵)
layout(set = 0, binding = SB_Global) uniform EngineGlobalBlock {
    UBOSky      _sky;
    EngineState _engineState;
    mat4        _shadowVP[3];
    mat4        _shadowVPNow;
    vec4        _shadowSplits;
    vec4        _shadowParams;
    vec4        _shadowParams2;
    mat4        _reflectVP;
    vec4        _reflectParams;
};

/// 材质参数表:同一着色器程序的材质实例共用一块 storage buffer,
/// 以实例 matId 作数组下标取本实例的这一份(不再为每个材质分配独立 UBO);
/// 布局与 C++ WaterData、管线 XML 的 materials 段(stride=48)逐字节一致
layout(std430, set = 0, binding = 11) readonly buffer WaterBlock {
    WaterData   _waterParams[];
};

/// 本实例参数:matId 无效(-1)或超出参数表长度时退化到 0 号槽位,避免越界读取
#define WATER_MAT   _waterParams[(inMatId >= 0 && inMatId < int(_waterParams.length())) ? inMatId : 0]

layout(set = 0, binding = BIND_REFLECT_TEX) uniform sampler2D u_ReflectTex;

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNor;
layout(location = 2) in vec2 inUV;
/// 实例材质下标:作材质参数表的数组下标(与 shader.vert 的 outMatId 对应)
layout(location = 3) flat in int inMatId;

layout(location = 0) out vec4 outColor;

vec3 cameraPosition()
{
    return -transpose(mat3(_camera._v)) * vec3(_camera._v[3]);
}

void main()
{
    vec3 camPos = cameraPosition();
    vec3 V      = normalize(camPos - inPos);
    vec3 N      = normalize(inNor);

    /// 双正弦波扰动法线:不需要法线贴图即可产生起伏的高光
    float t     = WATER_MAT._wave.x * WATER_MAT._wave.y;
    vec2  p     = inPos.xz;
    vec2  g     = vec2(cos(p.x * 0.85 + t * 1.7),
                       cos(p.y * 1.05 + t * 1.3)) * WATER_MAT._wave.z;
    N = normalize(N + vec3(g.x, 0.0, g.y));

    /// 菲涅尔:掠射角反射强、垂直入射透出水色
    float NdotV = clamp(dot(N, V), 0.0, 1.0);
    float fres  = pow(1.0 - NdotV, 4.0);
    fres        = clamp(mix(0.04, 1.0, fres) * WATER_MAT._wave.w, 0.0, 1.0);

    /// 平面反射:用镜像相机 VP 投影水面世界坐标;uvYSign 与阴影一致
    vec4 rp    = _reflectVP * vec4(inPos, 1.0);
    vec2 ruv   = rp.xy / max(abs(rp.w), 1.0e-4) * 0.5 + 0.5;
    ruv.y      = mix(ruv.y, 1.0 - ruv.y, _reflectParams.z);
    /// 轻微 UV 扰动,让反射随波面起伏
    ruv       += g * 0.004;
    vec3 refl  = texture(u_ReflectTex, clamp(ruv, 0.0, 1.0)).rgb;

    vec3 base  = mix(WATER_MAT._deep.rgb, WATER_MAT._shallow.rgb, NdotV);
    vec3 color = mix(base, refl, fres);

    float alpha = clamp(WATER_MAT._shallow.a + fres * 0.25, 0.0, 1.0);
    outColor    = vec4(color, alpha);
}
