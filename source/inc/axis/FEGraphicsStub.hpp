#pragma     once

#include    "../FEMath.hpp"
#include    "../FEUnused.hpp"
#include    <vector>

namespace   FE
{
    /// <summary>
    /// 图元类型
    /// </summary>
    enum    PrimitiveType
    {
        /// <summary>
        /// 点图元
        /// </summary>
        PT_POINTS           =   0,
        /// <summary>
        /// 独立线段
        /// </summary>
        PT_LINES            =   1,
        /// <summary>
        /// 线段条带
        /// </summary>
        PT_LINE_STRIP       =   2,
        /// <summary>
        /// 独立三角形
        /// </summary>
        PT_TRIANGLES        =   3,
        /// <summary>
        /// 三角形条带
        /// </summary>
        PT_TRIANGLE_STRIP   =   4,
        /// <summary>
        /// 三角形扇形
        /// </summary>
        PT_TRIANGLE_FAN     =   5,
    };

    /// <summary>
    /// 裁剪模式
    /// </summary>
    enum    CullMode
    {
        /// <summary>
        /// 不裁剪
        /// </summary>
        CullNone    =   0,
        /// <summary>
        /// 裁剪正面
        /// </summary>
        CullFront   =   1,
        /// <summary>
        /// 裁剪背面
        /// </summary>
        CullBack    =   2,
        /// <summary>
        /// 空值,等同于不裁剪
        /// </summary>
        CM_NULL     =   CullNone,
    };

    /// <summary>
    /// 内存使用方式
    /// </summary>
    enum    MemoryUsage
    {
        /// <summary>
        /// 主机可见且一致(可映射写)
        /// </summary>
        HOST_COHERENT_BIT   =   1,
        /// <summary>
        /// 设备本地显存
        /// </summary>
        DEVICE_LOCAL_BIT    =   2,
    };

    /// <summary>
    /// 索引类型
    /// </summary>
    enum    IndexType
    {
        /// <summary>
        /// 8 位无符号索引
        /// </summary>
        IndexUint8  =   0,
        /// <summary>
        /// 16 位无符号索引
        /// </summary>
        IndexUint16 =   1,
        /// <summary>
        /// 32 位无符号索引
        /// </summary>
        IndexUint32 =   2,
    };

    /// <summary>
    /// 前向面方向
    /// </summary>
    enum    FrontFace
    {
        /// <summary>
        /// 逆时针为正面
        /// </summary>
        FF_CCW  =   0,
        /// <summary>
        /// 顺时针为正面
        /// </summary>
        FF_CW   =   1,
    };

    /// <summary>
    /// 多边形模式
    /// </summary>
    enum    PolygonMode
    {
        /// <summary>
        /// 仅绘制点
        /// </summary>
        PM_POINT    =   0,
        /// <summary>
        /// 仅绘制线框
        /// </summary>
        PM_LINE     =   1,
        /// <summary>
        /// 填充实体
        /// </summary>
        PM_FILL     =   2,
    };

    /// <summary>
    /// 着色器阶段
    /// </summary>
    enum    ShaderObject
    {
        /// <summary>
        /// 顶点着色器
        /// </summary>
        SHADER_VERTEX   =   0,
        /// <summary>
        /// 片元着色器
        /// </summary>
        SHADER_FRAGMENT =   1,
    };

    /// <summary>
    /// 位置+法线顶点结构
    /// </summary>
    struct  V3N3
    {
        /// <summary>
        /// 顶点位置 x 分量
        /// </summary>
        float   x, y, z;
        /// <summary>
        /// 顶点法线 nx 分量
        /// </summary>
        float   nx, ny, nz;
    };

    /// <summary>
    /// float3 数组
    /// </summary>
    using   ArrayFloat3 =   std::vector<float3>;

    /// <summary>
    /// 顶点缓冲区占位类
    /// </summary>
    class   VertexBuffer
    {
    public:
        /// <summary>
        /// 缓冲区是否有效
        /// </summary>
        /// <returns>true 表示缓冲区可用</returns>
        bool    isValid() const { return _valid; }
        /// <summary>
        /// 获取缓冲区字节大小
        /// </summary>
        /// <returns>缓冲区大小(字节)</returns>
        size_t  bufferSize() const { return _size; }
        /// <summary>
        /// 更新缓冲区数据(占位实现,不做任何操作)
        /// </summary>
        /// <param name="offset">写入起始字节偏移</param>
        /// <param name="size">写入字节数</param>
        /// <param name="data">源数据指针</param>
        void    update(size_t offset, size_t size, const void* data) { UNUSED(offset); UNUSED(size); UNUSED(data); }
        /// <summary>
        /// 设置缓冲区有效性
        /// </summary>
        /// <param name="v">true 表示缓冲区可用</param>
        void    setValid(bool v) { _valid = v; }
        /// <summary>
        /// 设置缓冲区字节大小
        /// </summary>
        /// <param name="s">缓冲区大小(字节)</param>
        void    setSize(size_t s) { _size = s; }
    private:
        /// <summary>
        /// 缓冲区是否有效
        /// </summary>
        bool    _valid  =   true;
        /// <summary>
        /// 缓冲区字节大小
        /// </summary>
        size_t  _size   =   0;
    };
    using   VertexBufPtr    =   std::shared_ptr<VertexBuffer>;

    /// <summary>
    /// 索引缓冲区占位类
    /// </summary>
    class   IndexBuffer
    {
    public:
        /// <summary>
        /// 索引缓冲区是否有效
        /// </summary>
        /// <returns>true 表示缓冲区可用</returns>
        bool    isValid() const { return _valid; }
        /// <summary>
        /// 获取索引缓冲区字节大小
        /// </summary>
        /// <returns>缓冲区大小(字节)</returns>
        size_t  bufferSize() const { return _size; }
        /// <summary>
        /// 更新索引数据(占位实现,不做任何操作)
        /// </summary>
        /// <param name="offset">写入起始字节偏移</param>
        /// <param name="size">写入字节数</param>
        /// <param name="data">源数据指针</param>
        void    update(size_t offset, size_t size, const void* data) { UNUSED(offset); UNUSED(size); UNUSED(data); }
        /// <summary>
        /// 设置缓冲区有效性
        /// </summary>
        /// <param name="v">true 表示缓冲区可用</param>
        void    setValid(bool v) { _valid = v; }
        /// <summary>
        /// 设置缓冲区字节大小
        /// </summary>
        /// <param name="s">缓冲区大小(字节)</param>
        void    setSize(size_t s) { _size = s; }
    private:
        /// <summary>
        /// 缓冲区是否有效
        /// </summary>
        bool    _valid  =   true;
        /// <summary>
        /// 缓冲区字节大小
        /// </summary>
        size_t  _size   =   0;
    };
    using   IndexBufPtr =   std::shared_ptr<IndexBuffer>;

    /// <summary>
    /// 材质占位类
    /// </summary>
    class   Material
    {
    public:
    };
    using   MaterialPtr =   std::shared_ptr<Material>;

    /// <summary>
    /// VAO 占位类
    /// </summary>
    class   VertexArrayObject
    {
    public:
        /// <summary>
        /// 更新 VAO 状态(占位实现,不做任何操作)
        /// </summary>
        void    update() {}
    };

    /// <summary>
    /// 图形管线占位类
    /// </summary>
    class   FEGraphicPL
    {
    public:
        /// <summary>
        /// 管线是否有效
        /// </summary>
        /// <returns>占位实现固定返回 false</returns>
        bool    isValid() const { return false; }
        /// <summary>
        /// 获取管线绑定的 VAO
        /// </summary>
        /// <returns>VAO 指针</returns>
        VertexArrayObject*  vao() { return &_vao; }
    private:
        /// <summary>
        /// 管线绑定的 VAO 对象
        /// </summary>
        VertexArrayObject   _vao;
    };
    using   GraphicPLPtr  =   std::shared_ptr<FEGraphicPL>;
}
