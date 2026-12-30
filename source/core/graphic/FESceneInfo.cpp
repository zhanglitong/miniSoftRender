#include    "../../inc/graphic/FESceneInfo.hpp"

#include    "../../inc/FEContext.hpp"
#include    "../../inc/FECamera.hpp"
#include    "../../inc/FESystemInfo.hpp"
#include    "../../inc/graphic/FECmdBuffer.h"
#include    "../../inc/graphic/FEScene.h"
#include    "../../inc/font/FEFontMgr.hpp"
#include    "../../inc/material/FEMaterialText.hpp"

#include    <algorithm>
#include    <cmath>
#include    <cstdio>

namespace   FE
{
    namespace
    {
        /// <summary>
        /// real3 -> "[x,y,z]"(一位小数)
        /// </summary>
        String  vecText(const real3& v)
        {
            char    buf[64]   =   {};
            std::snprintf(buf,sizeof(buf),"[%0.1f,%0.1f,%0.1f]",float(v.x),float(v.y),float(v.z));
            return  String(buf);
        }
        /// <summary>
        /// UTF-8 解码:返回当前码点并前移指针(非法字节按单字节处理)
        /// </summary>
        inline  uint32  decodeUTF8(const char*& p,const char* end)
        {
            uint8_t c   =   (uint8_t)(*p++);
            if (c < 0x80)
                return  c;
            uint32  code    =   0;
            int     extra   =   0;
            if ((c & 0xE0) == 0xC0)         { code = c & 0x1F; extra = 1; }
            else if ((c & 0xF0) == 0xE0)    { code = c & 0x0F; extra = 2; }
            else if ((c & 0xF8) == 0xF0)    { code = c & 0x07; extra = 3; }
            else
                return  c;
            for (int i = 0; i < extra && p < end; ++i)
            {
                uint8_t cc  =   (uint8_t)(*p);
                if ((cc & 0xC0) != 0x80)
                    break;
                ++p;
                code    =   (code << 6) | (cc & 0x3F);
            }
            return  code;
        }
    }
    FESceneInfo::FESceneInfo(FEContext& ctx)
        :FEFactoryRender(ctx)
    {
        /// 叠加层:在场景与 UI(ImGui)之后绘制,保证调试信息始终最前
        _usages =   ViewerUsage::USAGE_Overlay;
        /// 更新/绘制都排到最后(注意必须写 _prioritys:priority() 返回的是副本)
        _prioritys[FEFactory::PT_Update].setPriority(EP_Last);
        _prioritys[FEFactory::PT_Update].setOrder(MaxInt16);
        _prioritys[FEFactory::PT_Render].setPriority(EP_Last);
        /// 背景框排在 Overlay 最前(文本工厂为 MaxInt16,后绘制盖在背景上)
        _prioritys[FEFactory::PT_Render].setOrder(-MaxInt16);
        /// 常驻:节点树清空时不被连带清理
        setResident(true);
    }
    FESceneInfo::~FESceneInfo()
    {
        /// 不做 removeNodesFromFactory:场景销毁时其工厂表可能已先于本对象清空
        _lineNodes.clear();
        _textFactorys.clear();
    }
    void    FESceneInfo::setGpuName(const String& name)
    {
        _gpuName    =   name;
        _cachedText.clear();
    }
    void    FESceneInfo::setVisible(bool show)
    {
        _visible    =   show;
    }
    bool    FESceneInfo::visible() const
    {
        return  _visible;
    }
    void    FESceneInfo::setTextSize(float size)
    {
        _textSize       =   std::clamp(size,8.0f,64.0f);
        _cachedText.clear();
    }
    float   FESceneInfo::textSize() const
    {
        return  _textSize;
    }
    void    FESceneInfo::setBackgroundColor(const float4& color)
    {
        _background =   color;
    }
    const   float4&   FESceneInfo::backgroundColor() const
    {
        return  _background;
    }
    void    FESceneInfo::setBorderColor(const float4& color)
    {
        _borderColor  =   color;
    }
    const   float4&   FESceneInfo::borderColor() const
    {
        return  _borderColor;
    }
    void    FESceneInfo::setBorderWidth(float width)
    {
        _borderWidth  =   (std::max)(width,0.0f);
    }
    float   FESceneInfo::borderWidth() const
    {
        return  _borderWidth;
    }
    void    FESceneInfo::setCornerRadius(float radius)
    {
        _cornerRadius =   (std::max)(radius,0.0f);
    }
    float   FESceneInfo::cornerRadius() const
    {
        return  _cornerRadius;
    }
    bool    FESceneInfo::ensureFont()
    {
        if (_font != nullptr && _font->isValid())
            return  true;
        /// 默认字体由管理器统一加载(全引擎共享一份,带资源/系统字体回退链);
        /// 字体含中文字形时才使用中文标签
        FEFontMgr&  fonts   =   FEFontMgr::instance();
        _font   =   fonts.defaultFont(_ctx);
        _hasCjk =   fonts.defaultCjk();
        return  _font != nullptr && _font->isValid();
    }
    Strings FESceneInfo::buildLines()
    {
        Strings     lines;
        FEScene*    scene   =   _ctx.scene();
        /// 帧率:最近一个统计窗口的平均值(见 update 中的窗口统计),
        /// 不用单帧 deltaTime 直接换算,避免显示数字来回跳
        char    fpsBuf[32]  =   {};
        std::snprintf(fpsBuf,sizeof(fpsBuf),"%dfps",int(_fps + 0.5f));
        const   String  fpsText =   fpsBuf;
        if (_full)
        {
            /// CPU(<0 表示首次采样/平台不支持,显示 "--")
            const   float   cpu     =   FESystemInfo::cpuUsage();
            char    cpuBuf[32]  =   {};
            if (cpu >= 0.0f)
                std::snprintf(cpuBuf,sizeof(cpuBuf),"%d%%",int(cpu + 0.5f));
            const   String  cpuText =   cpu >= 0.0f ? String(cpuBuf) : String("--");
            /// 节点数:直接读全局资源统计(节点构造/析构实时维护),
            /// 不再递归扫描整棵节点树,查询是 O(1)
            char    nodeBuf[32] =   {};
            std::snprintf(nodeBuf,sizeof(nodeBuf),"%lld",(long long)FE::UUIDTraits<FENode>::property().count());
            const   String  nodeText  =   nodeBuf;
            /// 锚点/相机位置
            const   Camera  camera    =   scene != nullptr ? scene->camera() : nullptr;
            const   String  anchor    =   camera != nullptr ? vecText(camera->getTarget()) : String("--");
            const   String  eye       =   camera != nullptr ? vecText(camera->getEye()) : String("--");
            const   String  gpu       =   _gpuName.empty() ? String("--") : _gpuName;
            if (_hasCjk)
            {
                lines.push_back("帧      率:" + fpsText);
                lines.push_back("显      卡:" + gpu);
                lines.push_back("CPU       :" + cpuText);
                lines.push_back("节      点:" + nodeText + "个");
                lines.push_back("锚      点:" + anchor);
                lines.push_back("相机位置  :" + eye);
            }
            else
            {
                lines.push_back("FPS    : " + fpsText);
                lines.push_back("GPU    : " + gpu);
                lines.push_back("CPU    : " + cpuText);
                lines.push_back("NODES  : " + nodeText);
                lines.push_back("ANCHOR : " + anchor);
                lines.push_back("CAMERA : " + eye);
            }
        }
        else
            lines.push_back(_hasCjk ? "帧      率：" + fpsText : "FPS: " + fpsText);
        return  lines;
    }
    void    FESceneInfo::releaseText()
    {
        FEScene*    scene   =   _ctx.scene();
        if (scene != nullptr)
        {
            if (!_lineNodes.empty())
                FEFactoryRender::removeNodesFromFactory(*scene,_lineNodes);
            /// 文本工厂创建时标了常驻,节点移除后工厂仍留在管理器里,
            /// 每次重建(0.5s)都会累积一批空工厂,必须在这里显式移除
            for (auto& factory : _textFactorys)
            {
                if (factory != nullptr)
                    scene->factoryMgr().removeObject(factory);
            }
        }
        _lineNodes.clear();
        _textFactorys.clear();
    }
    void    FESceneInfo::rebuildText(CMDPtr cmd,uint2 size,const std::vector<String>& lines)
    {
        FEScene*    scene   =   _ctx.scene();
        if (scene == nullptr)
            return;
        releaseText();
        if (!ensureFont())
            return;
        /// 显示字号换算:以字体实际烘焙尺寸为基准,烘焙分辨率(pixelSize)
        /// 只影响距离场精度,不再决定界面文字大小
        const   real    scale   =   _textSize / real(_font->pixelSize());
        /// 字体排版行高(烘焙像素 × scale):单行文本块的实际高度
        const   float   glyphLineH  =   (std::max)(_font->lineHeight() * float(scale),_textSize);
        /// 行距:行间留半个字高 => 基线间距 = 字高 + 字高/2。
        /// 直接取行高的一半会让字形互相重叠(截图中已可见);
        /// 同时不小于字体排版行高,避免特殊字体下行与行叠在一起
        const   float   lineH   =   (std::max)(_textSize * 1.5f,glyphLineH * 1.2f);
        /// 文本材质所有行共用一份
        FEMaterialText* mat =   new FEMaterialText(_ctx);
        mat->setFont(_font);
        /// 屏幕叠加模式:离屏渲染必须显式告知渲染目标尺寸(窗口尺寸不可用)
        mat->setScreenSize(size.x,size.y);
        /// 文本不进 OIT 透明层:本面板在 OIT 合成之后由 renderUi() 统一绘制
        /// (背景在前、文本在后),若走透明层会被后画的背景压在下面发灰
        mat->setSkipOit(true);
        /// 不加描边:SDF 描边带会覆盖字形 padding 矩形,形成黑底
        /// 文本统一白色(节点颜色即 text 着色器的 inColor,不做额外染色)
        const   Rgba8   textColor   =   Rgba8(255,255,255,255);
        /// 左右内边距:基础 4px 再加半个字号,中文标签与框缘保持呼吸感
        const   float   sidePad =   4.0f + _textSize * 0.5f;
        /// 全部行字形的联合墨迹盒,相对文本 origin 的偏移(像素)。
        /// 字形四边形含 SDF padding,四边透明带宽度一致;按联合盒四边
        /// 统一外扩 sidePad,墨迹的视觉留白四边相等。
        /// 不用 advance 总宽/排版行高估算:字形侧 bearing 与行高 leading
        /// 会让左右与上下的实际留白对不上
        float   inkLOff     =   0.0f;
        float   inkROff     =   0.0f;
        float   inkTop      =   0.0f;
        float   inkBot      =   0.0f;
        bool    hasInk      =   false;
        const   float   scaleF      =   float(scale);
        const   float   ascentPx    =   _font->ascent() * scaleF;
        for (size_t i = 0; i < lines.size(); ++i)
        {
            float   penX            =   0.0f;
            const   float   rowBaseY    =   _pos.y + float(i) * lineH + ascentPx;
            const   char*   p           =   lines[i].c_str();
            const   char*   end         =   p + lines[i].size();
            while (p < end)
            {
                const   uint32          code    =   decodeUTF8(p,end);
                const   FEFontGlyph&    g       =   _font->glyph(code);
                if (g._valid && g._size.x > 0.0f && g._size.y > 0.0f)
                {
                    const   float   l   =   penX + g._offset.x * scaleF;
                    const   float   r   =   l + g._size.x * scaleF;
                    const   float   t   =   rowBaseY + g._offset.y * scaleF;
                    const   float   b   =   t + g._size.y * scaleF;
                    if (!hasInk)
                    {
                        inkLOff =   l;  inkROff =   r;
                        inkTop  =   t;  inkBot  =   b;
                        hasInk  =   true;
                    }
                    else
                    {
                        inkLOff =   (std::min)(inkLOff,l);
                        inkROff =   (std::max)(inkROff,r);
                        inkTop  =   (std::min)(inkTop,t);
                        inkBot  =   (std::max)(inkBot,b);
                    }
                }
                penX    +=  g._advance * scaleF;
            }
        }
        if (!hasInk)
        {
            inkLOff =   0.0f;
            inkROff =   _textSize;
            inkTop  =   _pos.y;
            inkBot  =   inkTop + _textSize;
        }
        /// 右侧停靠:按墨迹盒宽度重新贴右,窗口尺寸或折叠状态变化时保持右边缘固定,
        /// 矩形右缘 = _pos.x + inkROff + sidePad = size.x - _dockMargin
        if (_dockRight)
            _pos.x  =   (std::max)(0.0f,float(size.x) - _dockMargin - inkROff - sidePad);
        _rect   =   float4(_pos.x + inkLOff - sidePad,
                           inkTop - sidePad,
                           (inkROff - inkLOff) + sidePad * 2.0f,
                           (inkBot - inkTop) + sidePad * 2.0f);
        for (size_t i = 0; i < lines.size(); ++i)
        {
            const   float2  origin  =   float2(_pos.x,_pos.y + float(i) * lineH);
            Mesh    mesh    =   _font->createTextMesh(lines[i],origin,float(scale));
            if (mesh == nullptr)
                continue;
            Node    node    =   new FENode(_ctx);
            node->setMesh(mesh);
            node->setMaterial(mat);
            node->setColor(textColor);
            node->makeDirty();
            node->update();
            _lineNodes.push_back(node);
        }
        DispatchResult  dr;
        scene->dispatchNodesToSystem(_lineNodes,&dr);
        for (auto& factory : dr.rFactorys)
        {
            /// 常驻 + 关闭 GPU 剔除:文本节点不在节点树里,每帧位置由本类驱动
            factory->setResident(true);
            factory->setGPUCull(false);
            /// 文本与背景框同属 Overlay 层,排在最后绘制以盖在背景框之上
            factory->usages() =   ViewerUsage::USAGE_Overlay;
            factory->riority(FEFactory::PT_Render).setPriority(EP_Last).setOrder(MaxInt16);
            /// 工厂是在本帧工厂更新循环之后新建的,其"新增节点"标记会在
            /// 帧末被统一清除,导致下一帧不构建 VBO;这里立即构建一次
            if (cmd != nullptr)
                factory->update(cmd);
        }
        _textFactorys   =   dr.rFactorys;
    }
    void    FESceneInfo::update(CMDPtr cmd)
    {
        if (!_visible)
        {
            /// 隐藏时文本节点是独立工厂(常驻),不会随本对象停止绘制,
            /// 必须显式移除,否则信息会一直残留在屏幕上
            if (!_lineNodes.empty())
                releaseText();
            return;
        }
        FEScene*    scene   =   _ctx.scene();
        if (scene == nullptr)
            return;
        const   uint2   size    =   scene->renderSize();
        if (size.x == 0 || size.y == 0)
            return;
        const   real    dt      =   _ctx.deltaTime();
        /// 帧率窗口统计:累计帧数与帧时间,采样时用 帧数/累计时间 得到平均帧率。
        /// dt 超过 0.5s 说明是外部停顿(最小化后恢复/断点/休眠),丢弃并重开窗口,
        /// 否则这一帧会把整段平均帧率直接拉到接近 0
        if (dt > real(0.5))
        {
            _fpsFrames  =   0;
            _fpsSeconds =   0.0;
        }
        else if (dt > real(0))
        {
            ++_fpsFrames;
            _fpsSeconds +=  double(dt);
        }
        _elapsed    +=  double(dt);
        /// 布局(位置/模式/视口)变化立即重建;文本内容 0.5s 节流采样
        const   bool    layoutChanged   =   _pos != _cachedPos
                                        ||  _full != _cachedFull
                                        ||  _dockRight != _cachedDockRight
                                        ||  size != _cachedSize;
        const   bool    sampleDue       =   _lastSample < 0.0
                                        ||  _elapsed - _lastSample >= 0.5;
        if (!layoutChanged && !sampleDue && !_cachedText.empty())
            return;
        /// 只在真正到采样点时结算并重开帧率窗口:
        /// 拖动等布局变化会逐帧重建文本,若同时清零窗口,显示的就会是
        /// 一两帧的瞬时帧率,反而更跳
        if (sampleDue)
        {
            if (_fpsSeconds > 0.0)
                _fps    =   float(double(_fpsFrames) / _fpsSeconds);
            _fpsFrames  =   0;
            _fpsSeconds =   0.0;
            _lastSample =   _elapsed;
        }
        Strings lines   =   buildLines();
        String  joined;
        for (const String& line : lines)
            joined    +=  line + "\n";
        if (!layoutChanged && joined == _cachedText)
            return;
        _cachedText     =   joined;
        _cachedFull     =   _full;
        _cachedDockRight=   _dockRight;
        _cachedSize     =   size;
        rebuildText(cmd,size,lines);
        /// rebuildText 在停靠模式下会重算 _pos.x,故在其后再缓存位置
        _cachedPos      =   _pos;
    }
    void    FESceneInfo::render(CMDPtr cmd,const FERenderPassInfo& pass)
    {
        /// 背景框/边框:复用 progress 管线(_progress=0 只画背景与边框);
        /// 文本由每行的 SDF 文本节点工厂在 UI 层最后绘制,盖在背景之上
        /// OIT 场景:场景会在合成趟之后单独回调本函数,主趟不再绘制,
        /// 否则背景会被 OIT 合成(点云/玻璃等透明片元)整体盖住
        if (_deferToUiPass)
            return;
        if (!_visible || cmd == nullptr || !pass._drawUi || _lineNodes.empty())
            return;
        FEScene*    scene   =   _ctx.scene();
        if (scene == nullptr)
            return;
        const   uint2   size    =   scene->renderSize();
        if (size.x == 0 || size.y == 0)
            return;
        Pipeline    pl;
        if (!_ctx.device().pipelines().query("progress/TRIANGLES",pl) || pl == nullptr)
            return;
        const   float4  r   =   _rect;
        /// 像素 -> NDC,x 向右 y 向上;y0 为矩形上边
        const   real    ndcX0   =   (r.x / real(size.x)) * 2.0f - 1.0f;
        const   real    ndcX1   =   ((r.x + r.z) / real(size.x)) * 2.0f - 1.0f;
        const   real    ndcY0   =   1.0f - (r.y / real(size.y)) * 2.0f;
        const   real    ndcY1   =   1.0f - ((r.y + r.w) / real(size.y)) * 2.0f;
        PushData    push    =   {};
        push._rect          =   float4(ndcX0,ndcY0,ndcX1,ndcY1);
        push._background    =   _background;
        push._fill          =   _background;
        push._border        =   _borderColor;
        push._progress      =   0.0f;
        push._borderWidth   =   (std::max)(_borderWidth,0.0f);
        push._size          =   float2(r.z,r.w);
        push._radius        =   (std::max)(_cornerRadius,0.0f);
        /// 剔除/深度测试在 Vulkan 侧是动态状态(管线静态值会被覆盖),
        /// 上一次材质绘制把剔除设为 BACK;本矩形顶点为屏幕空间展开,
        /// 不显式关闭会被背面剔除,导致面板背景完全不显示
        if (cmd->bindPipeline(pl) != FEResult::ER_SUCCESS)
            return;
        cmd->setCullMode(CullMode::CM_NULL);
        cmd->setDepthTest(false);
        cmd->pushConstants(pl,pl->cInfo()._pushConstantStage.data(),0,sizeof(push),&push);
        cmd->draw(0,6,0,1);
    }
    void    FESceneInfo::renderUi(CMDPtr cmd)
    {
        /// OIT 合成之后的 UI 趟:先画背景框/边框,再画文本。
        /// 文本材质已关闭 OIT 变体(不写透明层),这里必须由本函数补画,
        /// 否则文本完全不显示
        FERenderPassInfo    uiPass;
        uiPass._drawUi  =   true;
        render(cmd,uiPass);
        if (cmd == nullptr || _lineNodes.empty())
            return;
        /// 只画混合段(文本),并且本趟有颜色附件
        FERenderPassInfo    textPass;
        textPass._queueMin              =   RenderQueue::RQ_BLEND_BEGIN;
        textPass._queueMax              =   RenderQueue::RQ_BLEND_END;
        textPass._colorAttachmentCount  =   1;
        for (auto& factory : _textFactorys)
        {
            if (factory != nullptr)
                factory->render(cmd,textPass);
        }
    }
    bool    FESceneInfo::hitTest(const int2& mouse) const
    {
        return  _visible
            &&  !_lineNodes.empty()
            &&  float(mouse.x) >= _rect.x && float(mouse.x) < _rect.x + _rect.z
            &&  float(mouse.y) >= _rect.y && float(mouse.y) < _rect.y + _rect.w;
    }
    bool    FESceneInfo::handleMessage(const FEMessage& msg)
    {
        if (!_visible)
            return  false;
        switch  (msg.msgId())
        {
        case MSG_LBUTTON_DOWN:
            {
                const   int2    mouse   =   static_cast<const MsgLButtonDown&>(msg)._info._mouse;
                if (!hitTest(mouse))
                    return  false;
                /// 窗口类未启用 CS_DBLCLKS,引擎不派发 MSG_LBUTTON_DBCLICK,
                /// 故在面板内按 350ms / 6px 阈值识别双击切换折叠与展开
                const   auto    now     =   std::chrono::steady_clock::now();
                const   long long dx    =   long long(mouse.x) - _lastClickPos.x;
                const   long long dy    =   long long(mouse.y) - _lastClickPos.y;
                const   bool    dbl     =   now - _lastClickTime < std::chrono::milliseconds(350)
                                        &&  dx * dx + dy * dy <= 36;
                if (dbl)
                {
                    _full           =   !_full;
                    _lastClickTime  =   std::chrono::steady_clock::time_point();
                    _dragging       =   false;
                }
                else
                {
                    _lastClickTime  =   now;
                    _lastClickPos   =   mouse;
                    /// 停靠态不进入拖动,保持贴右
                    if (!_dockRight)
                    {
                        _dragging   =   true;
                        _dragOffset =   mouse - int2(int(_pos.x),int(_pos.y));
                    }
                }
                return  true;
            }
        case MSG_MOUSE_MOVE:
            {
                if (!_dragging)
                    return  false;
                const   int2    mouse   =   static_cast<const MsgMouseMove&>(msg)._info._mouse;
                float2  pos             =   float2(float(mouse.x - _dragOffset.x),
                                                   float(mouse.y - _dragOffset.y));
                /// 钳制在屏幕内
                FEScene*    scene   =   _ctx.scene();
                if (scene != nullptr)
                {
                    const   uint2   size    =   scene->renderSize();
                    const   float   maxX    =   (std::max)(0.0f,float(size.x) - 16.0f);
                    const   float   maxY    =   (std::max)(0.0f,float(size.y) - 16.0f);
                    pos.x   =   std::clamp(pos.x,0.0f,maxX);
                    pos.y   =   std::clamp(pos.y,0.0f,maxY);
                }
                _pos    =   pos;
                return  true;
            }
        case MSG_LBUTTON_UP:
            {
                if (!_dragging)
                    return  false;
                _dragging   =   false;
                return  true;
            }
        case MSG_LBUTTON_DBCLICK:
            {
                const   int2    mouse   =   static_cast<const MsgLButtonDbClick&>(msg)._info._mouse;
                if (!hitTest(mouse))
                    return  false;
                _full   =   !_full;
                return  true;
            }
        default:
            break;
        }
        return  false;
    }
}
