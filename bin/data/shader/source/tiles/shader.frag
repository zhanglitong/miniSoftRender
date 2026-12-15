#version 450

#include "FEShaderDefine.h"

layout  (location = 0)  in  vec2    inUV;
layout  (location = 0)  out vec4    outColor;

/// combined image sampler 统一绑定到系统槽 SB_Material(4),
/// 与 C++ 侧 FEMaterialTiles::bindTexture(0,SB_Material,...) 保持一致
layout  (binding = SB_Material) uniform sampler2D uTex;
/// 天空环境(所有非 UI 材质共用):昼夜门控
layout  (binding = SB_Global) uniform SkyBlock
{
    UBOSky  _sky;
};

void main()
{
    /// 倾斜摄影纹理已烘焙光照,直接输出贴图颜色
    outColor        =   texture(uTex, inUV);
    /// LDR 直出:贴图为 sRGB 值(UNORM 存储),解码为线性后乘线性天空门控,
    /// 由 sRGB 交换链在写入时完成编码
    outColor.rgb    =   pow(outColor.rgb, vec3(2.2)) * skyEnvGain(_sky);
}
