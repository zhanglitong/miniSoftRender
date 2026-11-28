#version 450

/// 选中描边参数:颜色 + (texelSize.xy, 描边宽度像素, 保留)
layout(set = 0, binding = 0) uniform OutlineBlock
{
    vec4    _color;
    vec4    _params;
};

/// 选中遮罩:选中对象处为 1,其余为 0
layout(set = 0, binding = 1) uniform sampler2D uMask;

layout(location = 0) out vec4 outColor;

void main()
{
    ivec2   size    =   textureSize(uMask, 0);
    /// 遮罩与当前渲染目标同为左上原点,gl_FragCoord 可直接作为纹素坐标
    ivec2   p       =   ivec2(gl_FragCoord.xy);
    if (p.x < 0 || p.y < 0 || p.x >= size.x || p.y >= size.y)
        discard;

    float   center  =   texelFetch(uMask, p, 0).a;

    /// 在半径内取邻域最大值:遮罩外扩 r 像素,再把内圈挖掉,
    /// 得到"紧贴轮廓外侧"的一圈描边
    int     radius  =   max(int(_params.z), 1);
    float   around  =   0.0;
    for (int dy = -radius; dy <= radius; ++dy)
    {
        for (int dx = -radius; dx <= radius; ++dx)
        {
            if (dx == 0 && dy == 0)
                continue;
            ivec2   q   =   clamp(p + ivec2(dx, dy), ivec2(0), size - 1);
            around      =   max(around, texelFetch(uMask, q, 0).a);
        }
    }

    float   edge    =   clamp(around - center, 0.0, 1.0);
    if (edge <= 0.0)
        discard;

    outColor        =   vec4(_color.rgb, _color.a * edge);
}
