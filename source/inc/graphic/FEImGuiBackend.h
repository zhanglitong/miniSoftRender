#pragma     once

#include    "RSObject.h"
#include    "../FEFormat.hpp"

namespace   FE
{
    /// <summary>
    /// 单条 ImGui 绘制命令(来自 ImDrawCmd 的扁平化表示)。
    /// 裁剪矩形使用 ImGui 的显示坐标系(左上原点,单位为逻辑像素)。
    /// </summary>
    struct  FEImGuiDrawCmd
    {
        uint32  _indexCount     =   0;      ///< 索引数量
        uint32  _indexOffset    =   0;      ///< 索引起始位置(单位:索引)
        int32   _vertexOffset   =   0;      ///< 顶点基址(会加到每个索引上)
        float   _clipX          =   0.0f;   ///< 裁剪矩形左上角 X
        float   _clipY          =   0.0f;   ///< 裁剪矩形左上角 Y
        float   _clipW          =   0.0f;   ///< 裁剪矩形宽
        float   _clipH          =   0.0f;   ///< 裁剪矩形高
    };
    /// <summary>
    /// 一帧 ImGui 绘制数据。所有指针仅在 render() 调用期间有效。
    /// 顶点为 ImDrawVert(20 字节:pos 2*float, uv 2*float, col 1*uint),
    /// 索引为 16 位(ImDrawIdx 默认 unsigned short)。
    /// </summary>
    struct  FEImGuiDrawData
    {
        const void*             _vertexData     =   nullptr;    ///< 顶点数据首地址
        uint32                  _vertexCount    =   0;          ///< 顶点数量
        const void*             _indexData      =   nullptr;    ///< 索引数据首地址
        uint32                  _indexCount     =   0;          ///< 索引数量
        const FEImGuiDrawCmd*   _cmds           =   nullptr;    ///< 绘制命令数组
        uint32                  _cmdCount       =   0;          ///< 绘制命令数量
        float                   _displayPosX    =   0.0f;       ///< 显示区域左上角 X
        float                   _displayPosY    =   0.0f;       ///< 显示区域左上角 Y
        float                   _displaySizeX   =   0.0f;       ///< 显示区域宽
        float                   _displaySizeY   =   0.0f;       ///< 显示区域高
        float                   _scaleX         =   1.0f;       ///< 横向缩放
        float                   _scaleY         =   1.0f;       ///< 纵向缩放
    };
    /// <summary>
    /// 字体图集纹理数据(RGBA8),由 ImGui 字体烘焙产生。
    /// </summary>
    struct  FEImGuiFontData
    {
        const void*             _pixels         =   nullptr;    ///< RGBA8 像素数据
        uint32                  _width          =   0;          ///< 图集宽
        uint32                  _height         =   0;          ///< 图集高
    };

    class   FECmdBuffer;
    /// <summary>
    /// 调试 GUI(ImGui)渲染后端抽象接口。
    /// 具体实现位于各渲染后端(如 rs.vulkan 的 VKImGuiBackend)。
    /// 接口只使用与后端无关的扁平化数据,因此 core 不依赖 ImGui/Vulkan 头文件。
    /// 注意:本接口全部为内联/纯虚,故不加 FE_API(core 无导出实体,
    /// 加 FE_API 会让实现方产生 dllimport 的未解析符号)。
    /// </summary>
    class   FEImGuiBackend
    {
    public:
        /// <summary>
        /// 析构函数
        /// </summary>
        virtual ~FEImGuiBackend()
        {}
        /// <summary>
        /// 初始化渲染资源(管线/描述符/采样器)。
        /// colorFormat 必须与渲染目标(交换链)颜色格式一致,否则动态渲染校验失败。
        /// samples 必须与渲染目标采样数一致(场景开启 MSAA 时传入场景采样数),
        /// 否则管线与多采样附件不匹配,验证层报错并可能触发设备丢失。
        /// </summary>
        /// <param name="colorFormat">渲染目标颜色格式</param>
        /// <param name="samples">渲染目标采样数</param>
        /// <returns>是否初始化成功</returns>
        virtual bool    init(FEFormat colorFormat,uint samples = 1)  =   0;
        /// <summary>
        /// 上传字体图集纹理(RGBA8)。
        /// </summary>
        /// <param name="font">字体图集数据</param>
        /// <returns>是否上传成功</returns>
        virtual bool    uploadFont(const FEImGuiFontData& font) =   0;
        /// <summary>
        /// 把一帧绘制数据录制到命令缓冲(必须在 beginRender/endRender 之间调用)。
        /// </summary>
        /// <param name="drawData">一帧绘制数据</param>
        /// <param name="cmd">目标命令缓冲</param>
        virtual void    render(const FEImGuiDrawData& drawData,FECmdBuffer* cmd) =   0;
        /// <summary>
        /// 释放所有渲染资源。
        /// </summary>
        virtual void    destroy()   =   0;
    };
}
