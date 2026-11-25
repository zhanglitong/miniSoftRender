#version    450
#include    "FEShaderDefine.h"

layout (location = 0) out   vec4    fragColor;

layout(push_constant) uniform   PushConsts
{
    PointData   _point;
};
/// 天空环境(所有非 UI 材质共用):昼夜门控
layout (binding = SB_Global) uniform SkyBlock
{
    UBOSky  _sky;
};

void main() 
{
    vec4    color       =   unpackUnorm4x8(_point._color);

    float   pointMin    =   float((_point._point >> 16) & 0xFFu);
    float   pointMax    =   float((_point._point >> 8)  & 0xFFu);
    uint    isPoint     =   _point._point & 0xFFU;
    if (isPoint != 0)
    {
        vec2    coord       =   gl_PointCoord - vec2(0.5, 0.5);
        float   dist        =   length(coord);
        if(dist > 0.5)
            discard;
    }
    fragColor           =   color;
    /// LDR 直出:材质颜色按 sRGB 存储,先解码为线性;
    /// 再乘以线性的天空环境门控,由 sRGB 交换链在写入时编码
    fragColor.rgb       =   pow(fragColor.rgb, vec3(2.2)) * skyEnvGain(_sky);
}