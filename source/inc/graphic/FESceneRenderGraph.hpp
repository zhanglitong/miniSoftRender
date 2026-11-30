#pragma     once

#include    "FERenderingDeviceGraph.hpp"

namespace   FE
{
    class   FEScene;

    /// <summary>
    /// 场景渲染图构建器：把 FEScene 的一帧组装成 RDG 图并执行。
    /// Step 1 只覆盖默认单趟路径（单色/深度附件 + 默认 pass 广播），
    /// OIT 与 transmission 仍走 FEScene 中的旧分支。
    /// </summary>
    class   FE_API  FESceneRenderGraph
    {
    public:
        /// <summary>
        /// 一帧的渲染目标集合，由 FEScene 填写（避免 builder 直接依赖 FEFrame 私有成员）
        /// </summary>
        struct  FrameTargets
        {
            uint32      _width      =   0;          ///< 渲染目标宽
            uint32      _height     =   0;          ///< 渲染目标高
            GImgView    _color      =   nullptr;    ///< MSAA 颜色目标或交换链/离屏颜色目标
            GImgView    _resolve    =   nullptr;    ///< MSAA 解析目标；未开 MSAA 时为空
            GImgView    _depth      =   nullptr;    ///< 深度附件
            float4      _clearColor =   float4(0.0f,0.0f,0.0f,1.0f);    ///< 清屏色
        };
    public:
        /// <summary>
        /// 用当前帧的目标集合构建单趟图（会先重置上一帧的声明）
        /// </summary>
        /// <param name="scene">所属场景，用于广播默认渲染消息</param>
        /// <param name="targets">本帧渲染目标</param>
        void        build(FEScene& scene, const FrameTargets& targets);
        /// <summary>
        /// 编译当前图；失败时记录一次日志（由 failureLogged 控制）
        /// </summary>
        /// <returns>编译成功返回 true</returns>
        bool        compile();
        /// <summary>
        /// 执行当前图：由 RDG 生成 RenderInfo 并包住 pass 回调
        /// </summary>
        /// <param name="cmd">本帧命令缓冲</param>
        /// <returns>执行成功返回 true</returns>
        bool        execute(CMDPtr cmd);
        /// <summary>
        /// 编译错误列表，失败时用于日志输出
        /// </summary>
        inline  const   Strings&    errors()    const   { return  _graph.errors(); }
        /// <summary>
        /// 图的调试文本（pass 顺序、资源版本）
        /// </summary>
        inline  String  dump()  const   { return  _graph.dump(); }
        /// <summary>
        /// 释放图内缓存的 GPU 资源引用。必须在设备销毁前调用:
        /// 若留到 FEScene 析构(设备已销毁)时才释放,视图析构会访问已销毁的设备
        /// </summary>
        void        reset();
    private:
        /// <summary>
        /// 一个渲染层：pass 句柄 + 本趟允许绘制的 ViewerUsage 层
        /// </summary>
        struct  LayerPass
        {
            FERDGPassId _pass;              ///< 该层的 pass 句柄
            uint32      _usages     =   0;  ///< 本趟允许绘制的 ViewerUsage 层
        };
        /// <summary>
        /// 按层广播默认渲染消息：背景 / 场景 / UI / Overlay
        /// </summary>
        /// <param name="cmd">本帧命令缓冲</param>
        /// <param name="usages">本层允许的 ViewerUsage 位</param>
        void        broadcastLayer(CMDPtr cmd, uint32 usages);
        /// <summary>
        /// 由 GImgView 推导 RDG 图像描述；view 为空时返回默认描述
        /// </summary>
        /// <param name="view">图像视图</param>
        /// <returns>推导出的图像描述</returns>
        static  FERDGImageDesc  imageDesc(GImgView view);

        FERenderingDeviceGraph  _graph;                         ///< 底层 RDG 图
        FEScene*                _scene          =   nullptr;    ///< 所属场景
        FrameTargets            _targets;                       ///< 本帧渲染目标
        std::vector<LayerPass>  _layers;                        ///< 各渲染层的 pass
        uint64                  _frameIndex     =   0;          ///< 当前帧序号
    };
}
