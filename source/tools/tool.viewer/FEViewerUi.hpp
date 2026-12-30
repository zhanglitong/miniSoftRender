/// <summary>
/// FEViewerUi
/// tool.viewer 的只读 ImGui 界面:模型树(浏览/查找/双击定位)与输入转发。
/// ImGui 上下文、字体图集与 Overlay 渲染工厂生命周期由本类管理,
/// 必须在场景(device)销毁之前 detach。
/// </summary>

#pragma     once

#include    "../../../inc/graphic/FEFactoryRender.hpp"
#include    "../../../inc/graphic/FEImGuiBackend.h"
#include    "../../../inc/FEMessage.hpp"
#include    "../FESceneEditor/FEModelTree.hpp"

#include    <functional>

struct  ImFont;
struct  ImGuiIO;

namespace   FE
{
    class   FEContext;
    class   FEScene;

    /// <summary>
    /// 把 ImGui 的一帧画到场景最后一层(Overlay)
    /// </summary>
    class   FEViewerImGuiFactory:public FEFactoryRender
    {
    public:
        FEViewerImGuiFactory(FEContext& ctx,FEImGuiBackend* backend);
        /// <summary>
        /// 后端即将销毁时断开链接,避免工厂持有悬空指针
        /// </summary>
        void    invalidateBackend()     {   _backend    =   nullptr;    }
        /// <summary>
        /// 每帧构建 UI 的回调(NewFrame 之后、Render 之前)
        /// </summary>
        std::function<void()>           _buildUI;
    public:
        virtual void    update(CMDPtr cmd)  override;
        virtual void    render(CMDPtr cmd,const FERenderPassInfo& pass = FERenderPassInfo())  override;
    protected:
        void    extractDrawData();
    protected:
        FEImGuiBackend*             _backend    =   nullptr;
        FEImGuiDrawData             _drawData;
        std::vector<char>           _vtx;
        std::vector<char>           _idx;
        std::vector<FEImGuiDrawCmd> _cmds;
    };

    /// <summary>
    /// tool.viewer 界面:挂接 ImGui 后端与只读模型树,转发鼠标/键盘消息,
    /// 被 GUI 捕获的输入不再交给场景浏览(FESceneBrowse)与快捷键处理。
    /// </summary>
    class   FEViewerUi
    {
    public:
        FEViewerUi()    =   default;
        ~FEViewerUi()   {   detach();   }
        /// <summary>
        /// 挂接 ImGui 与模型树。后端不支持 ImGui 时返回 false,不创建任何资源
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="scene">场景</param>
        /// <returns>true 挂接成功</returns>
        bool    attach(FEContext& ctx,FEScene* scene);
        /// <summary>
        /// 释放工厂、后端与 ImGui 上下文(必须在场景销毁前调用)
        /// </summary>
        void    detach();
        bool    attached()  const   {   return  _attached;  }
        /// <summary>
        /// 把引擎消息转发给 ImGui;返回 true 表示该消息已被 GUI 消费,
        /// 调用方应跳过场景浏览/视口拾取/快捷键
        /// </summary>
        /// <param name="msg">引擎消息</param>
        /// <returns>是否拦截</returns>
        bool    onMessage(const FEMessage& msg);
        /// <summary>
        /// 只读模型树:双击定位回调由宿主设置
        /// </summary>
        FEModelTree&    modelTree() {   return  _modelTree; }
        /// <summary>
        /// 显示/隐藏左侧模型树停靠面板
        /// </summary>
        void    setDockVisible(bool visible)    {   _dockVisible    =   visible;    }
        bool    dockVisible()   const           {   return  _dockVisible;   }
        void    toggleDock()                    {   _dockVisible    =   !_dockVisible;  }
        /// <summary>
        /// 模型树选中项变化通知(每帧绘制后回调主选中节点,供视口描边同步)
        /// </summary>
        std::function<void(Node)>   _onTreeSelection;
    protected:
        void    setupKeyMap(ImGuiIO& io);
        void    draw();
        void    drawModelTreeDock();
        void    drawDockHandle();
    protected:
        FEContext*              _ctx        =   nullptr;
        FEScene*                _scene      =   nullptr;
        FEImGuiBackend*         _backend    =   nullptr;
        FEViewerImGuiFactory*   _factory    =   nullptr;
        ImFont*                 _iconFont   =   nullptr;
        bool                    _hasContext =   false;
        bool                    _attached   =   false;
        /// <summary>
        /// 左侧模型树停靠面板是否展开;隐藏时仅保留左边缘唤出把手
        /// </summary>
        bool                    _dockVisible=   true;
        float                   _dockWidth  =   280.0f;
        /// <summary>
        /// 按下瞬间 ImGui 是否捕获鼠标:保证整段拖拽归属一致
        /// </summary>
        bool                    _guiDrag[3] =   {   false,false,false   };
        FEModelTree             _modelTree;
    };
}
