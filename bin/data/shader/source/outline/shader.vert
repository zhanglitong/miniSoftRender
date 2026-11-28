#version 450

/// 选中描边合成趟:全屏三角形(顶点在 VS 里用 gl_VertexIndex 展开)
void main()
{
    vec2 pos = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    /// 点图元变体(using_defult 会为该管线生成 POINT_LIST):显式写 gl_PointSize,
    /// 否则 Vulkan 校验层报 "PointSize is not written but topology is POINT_LIST"
    gl_PointSize = 1.0;
    gl_Position = vec4(pos * 2.0 - 1.0, 0.0, 1.0);
}
