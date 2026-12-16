#include    "HtmlStatsWriter.h"

#include    <algorithm>
#include    <fstream>
#include    <sstream>

namespace
{
    /// <summary>
    /// HTML 转义
    /// </summary>
    /// <param name="text">原始文本</param>
    /// <returns>转义后的文本</returns>
    STATS::Text escapeHtml(const STATS::Text& text)
    {
        STATS::Text result;
        result.reserve(text.size());
        for (char ch : text)
        {
            switch (ch)
            {
            case '&':   result += "&amp;";  break;
            case '<':   result += "&lt;";   break;
            case '>':   result += "&gt;";   break;
            case '"':   result += "&quot;"; break;
            case '\'':  result += "&#39;";  break;
            default:    result += ch;       break;
            }
        }
        return result;
    }

    /// <summary>
    /// 取路径中的文件名部分
    /// </summary>
    /// <param name="path">完整路径</param>
    /// <returns>文件名</returns>
    STATS::Text baseName(const STATS::Text& path)
    {
        const   size_t  pos =   path.find_last_of("\\/");
        if (pos == STATS::Text::npos)
            return  path;
        return  path.substr(pos + 1);
    }

    /// <summary>
    /// 生成报告样式表
    /// </summary>
    /// <returns>CSS 文本</returns>
    STATS::Text styleSheet()
    {
        return  R"(
:root{--bg:#f3f5f9;--panel:#ffffff;--ink:#1c2434;--sub:#66708a;--line:#e2e7f0;
--accent:#3b6ef6;--accent2:#7c5cff;--ok:#12a37f;--warn:#c47b12;--err:#cf3b4d;
--shadow:0 10px 30px rgba(24,42,80,.08)}
*{box-sizing:border-box}
body{margin:0;background:linear-gradient(180deg,#eef2f9 0,#f7f9fc 320px,#f7f9fc 100%);
color:var(--ink);font-family:"Segoe UI","Microsoft YaHei",system-ui,-apple-system,sans-serif;font-size:14px}
.page{max-width:1180px;margin:0 auto;padding:28px 20px 56px}
.hero{display:flex;justify-content:space-between;gap:24px;background:linear-gradient(120deg,#1b2a4a,#22355f 55%,#2d3f70);
color:#fff;border-radius:18px;padding:26px 30px;box-shadow:var(--shadow)}
.eyebrow{font-size:11px;letter-spacing:.22em;color:#9db4e6;margin-bottom:10px}
.hero h1{margin:0 0 8px;font-size:26px;font-weight:650;word-break:break-all}
.path{color:#b9c8e8;font-size:12px;word-break:break-all;line-height:1.6}
.tags{display:flex;flex-wrap:wrap;gap:8px;margin-top:14px}
.tag{font-size:11px;padding:4px 10px;border-radius:999px;background:rgba(255,255,255,.12);
border:1px solid rgba(255,255,255,.18);color:#e4ecff}
.hero-side{min-width:210px;text-align:right;border-left:1px solid rgba(255,255,255,.16);padding-left:24px}
.hero-side .big{font-size:30px;font-weight:700;line-height:1.2}
.hero-side .small{color:#aebfe4;font-size:12px;margin-top:6px;line-height:1.7}
.notice{margin:18px 0;padding:12px 16px;border-radius:12px;font-size:13px;line-height:1.7}
.notice.warn{background:#fff7e8;border:1px solid #f2dcae;color:#8a5c10}
.notice.err{background:#fdeef0;border:1px solid #f3c6cc;color:#9c2333}
.cards{display:grid;grid-template-columns:repeat(auto-fit,minmax(150px,1fr));gap:14px;margin:20px 0}
.card{background:var(--panel);border:1px solid var(--line);border-radius:14px;padding:16px 18px;box-shadow:0 4px 14px rgba(24,42,80,.04)}
.card .k{font-size:12px;color:var(--sub);margin-bottom:8px}
.card .v{font-size:22px;font-weight:650;font-variant-numeric:tabular-nums}
.card .h{font-size:11px;color:#93a0b8;margin-top:6px}
.panel{background:var(--panel);border:1px solid var(--line);border-radius:16px;padding:20px 22px;margin:18px 0;
box-shadow:0 6px 20px rgba(24,42,80,.05)}
.panel h2{margin:0 0 4px;font-size:16px;font-weight:650}
.panel .sub{color:var(--sub);font-size:12px;margin-bottom:14px;line-height:1.7}
.grid2{display:grid;grid-template-columns:1fr 1fr;gap:18px}
@media (max-width:900px){.grid2{grid-template-columns:1fr}.hero{flex-direction:column}.hero-side{text-align:left;border-left:0;border-top:1px solid rgba(255,255,255,.16);padding:16px 0 0}}
table{width:100%;border-collapse:collapse}
th,td{text-align:left;padding:9px 10px;border-bottom:1px solid var(--line);vertical-align:middle}
th{font-size:11px;letter-spacing:.06em;color:var(--sub);text-transform:uppercase;font-weight:600}
td{font-size:13px}
td.num,th.num{text-align:right;font-variant-numeric:tabular-nums;white-space:nowrap}
tr:last-child td{border-bottom:none}
tbody tr:hover{background:#f8faff}
.bar{height:6px;border-radius:999px;background:#e8edf7;overflow:hidden;min-width:70px}
.bar>i{display:block;height:100%;border-radius:999px;background:linear-gradient(90deg,var(--accent),var(--accent2))}
.chip{display:inline-block;font-size:11px;padding:2px 8px;border-radius:999px;background:#eef2ff;color:#4656b8;margin-left:6px}
.chip.gray{background:#eef1f6;color:#6a768f}
.metrics{display:grid;grid-template-columns:repeat(auto-fit,minmax(130px,1fr));gap:12px;margin-bottom:16px}
.metric{border:1px solid var(--line);border-radius:12px;padding:12px 14px;background:#fbfcff}
.metric .k{font-size:11px;color:var(--sub)}
.metric .v{font-size:19px;font-weight:650;margin-top:4px;font-variant-numeric:tabular-nums}
.mono{font-family:Consolas,"Cascadia Mono",monospace;font-size:12px;color:#44506b;word-break:break-all}
.scroll{max-height:420px;overflow:auto;border:1px solid var(--line);border-radius:12px}
.scroll table{margin:0}
.scroll thead th{position:sticky;top:0;background:#f7f9fd;z-index:1}
.empty{color:#98a3b8;font-size:13px;padding:14px 0}
.muted{color:var(--sub)}
.total-row td{font-weight:650;background:#f7f9fd}
.foot{color:#93a0b8;font-size:12px;text-align:center;margin-top:28px;line-height:1.8}
details.file{border:1px solid var(--line);border-radius:12px;margin:10px 0;background:#fbfcff;overflow:hidden}
details.file>summary{cursor:pointer;list-style:none;padding:12px 16px;display:flex;align-items:center;gap:12px;flex-wrap:wrap}
details.file>summary::-webkit-details-marker{display:none}
details.file>summary .twisty{flex:none;width:0;height:0;border-left:7px solid #5b6b8c;
border-top:5px solid transparent;border-bottom:5px solid transparent;transition:transform .15s ease}
details.file[open]>summary .twisty{transform:rotate(90deg)}
details.file>summary .name{font-weight:600;min-width:220px;word-break:break-all}
details.file>summary .pill{font-size:11px;color:#5b6b8c;background:#eef2fa;border-radius:999px;padding:3px 9px}
details.file[open]>summary{border-bottom:1px solid var(--line);background:#f2f6ff}
.file-body{padding:16px 18px 20px}
.mini{display:grid;grid-template-columns:repeat(auto-fit,minmax(120px,1fr));gap:10px;margin-bottom:14px}
.mini div{border:1px solid var(--line);border-radius:10px;padding:9px 11px;background:#fff}
.mini .k{font-size:11px;color:var(--sub)}
.mini .v{font-size:16px;font-weight:600;margin-top:2px;font-variant-numeric:tabular-nums}
details.file .panel{margin:12px 0;box-shadow:none}
)";
    }

    /// <summary>
    /// 生成报告头部的公共 style 与 body 起始
    /// </summary>
    /// <param name="title">页面标题</param>
    /// <param name="out">输出流</param>
    void    beginDocument(const STATS::Text& title,std::ostringstream& out)
    {
        out << "<!DOCTYPE html>\n<html lang=\"zh-CN\">\n<head>\n<meta charset=\"utf-8\">\n"
            << "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
            << "<title>" << escapeHtml(title) << "</title>\n<style>" << styleSheet()
            << "</style>\n</head>\n<body>\n<div class=\"page\">\n";
    }

    /// <summary>
    /// 生成指标卡片
    /// </summary>
    /// <param name="label">指标名称</param>
    /// <param name="value">指标数值文本</param>
    /// <param name="hint">补充说明</param>
    /// <returns>卡片 HTML</returns>
    STATS::Text metricCard(const STATS::Text& label,const STATS::Text& value,const STATS::Text& hint)
    {
        std::ostringstream  out;
        out << "<div class=\"card\"><div class=\"k\">" << escapeHtml(label)
            << "</div><div class=\"v\">" << escapeHtml(value) << "</div>";
        if (!hint.empty())
            out << "<div class=\"h\">" << escapeHtml(hint) << "</div>";
        out << "</div>";
        return  out.str();
    }

    /// <summary>
    /// 生成带占比条的数值单元格
    /// </summary>
    /// <param name="count">当前数值</param>
    /// <param name="maxCount">用于计算占比的最大数值</param>
    /// <returns>表格单元格 HTML</returns>
    STATS::Text barCell(uint64_t count,uint64_t maxCount)
    {
        const   double  ratio   =   (maxCount > 0) ? double(count) / double(maxCount) : 0.0;
        std::ostringstream  out;
        out << "<td style=\"width:38%\"><div class=\"bar\"><i style=\"width:"
            << int(ratio * 100.0 + 0.5) << "%\"></i></div></td>";
        return  out.str();
    }

    /// <summary>
    /// 生成几何体类型与顶点格式两个面板
    /// </summary>
    /// <param name="result">统计结果</param>
    /// <param name="out">输出流</param>
    void    appendMeshPanels(const STATS::ProjectStatsResult& result,std::ostringstream& out)
    {
        uint64_t    maxGeometry   =   0;
        uint64_t    maxFormat     =   0;
        for (auto& record : result._geometryTypes)
            maxGeometry =   std::max(maxGeometry, record._count);
        for (auto& record : result._vertexFormats)
            maxFormat   =   std::max(maxFormat, record._count);

        out << "<div class=\"grid2\">\n<div class=\"panel\"><h2>几何体类型分布</h2>"
            << "<div class=\"sub\">按网格实际挂接的几何体类型统计,参数化几何体取引擎类名</div>";
        if (result._geometryTypes.empty())
            out << "<div class=\"empty\">没有几何体数据</div>";
        else
        {
            out << "<table><thead><tr><th>类型</th><th class=\"num\">数量</th><th>占比</th></tr></thead><tbody>";
            for (auto& record : result._geometryTypes)
            {
                out << "<tr><td>" << escapeHtml(record._name);
                if (record._parametric)
                    out << "<span class=\"chip\">参数化</span>";
                else
                    out << "<span class=\"chip gray\">网格</span>";
                if (!record._alias.empty() && record._alias != record._name)
                    out << "<div class=\"muted\" style=\"font-size:11px\">" << escapeHtml(record._alias) << "</div>";
                out << "</td><td class=\"num\">" << STATS::formatNumber(record._count) << "</td>"
                    << barCell(record._count, maxGeometry) << "</tr>";
            }
            out << "</tbody></table>";
        }
        out << "</div>\n<div class=\"panel\"><h2>顶点格式分布</h2>"
            << "<div class=\"sub\">按网格顶点缓冲的槽位、像素格式与步长聚合</div>";
        if (result._vertexFormats.empty())
            out << "<div class=\"empty\">没有顶点格式数据</div>";
        else
        {
            out << "<table><thead><tr><th>布局</th><th class=\"num\">步长</th><th class=\"num\">网格数</th>"
                << "<th>占比</th></tr></thead><tbody>";
            for (auto& record : result._vertexFormats)
            {
                out << "<tr><td class=\"mono\">" << escapeHtml(record._layout) << "</td>"
                    << "<td class=\"num\">" << record._stride << " B</td>"
                    << "<td class=\"num\">" << STATS::formatNumber(record._count) << "</td>"
                    << barCell(record._count, maxFormat) << "</tr>";
            }
            out << "</tbody></table>";
        }
        out << "</div>\n</div>\n";
    }

    /// <summary>
    /// 生成面数区间分布与异常网格明细面板
    /// </summary>
    /// <param name="result">统计结果</param>
    /// <param name="out">输出流</param>
    void    appendMeshQualityPanels(const STATS::ProjectStatsResult& result,std::ostringstream& out)
    {
        uint64_t    maxCount    =   0;
        uint64_t    totalCount  =   0;
        for (auto& range : result._faceRanges)
        {
            maxCount    =   std::max(maxCount, range._nonParametric + range._parametric);
            totalCount  +=  range._nonParametric + range._parametric;
        }

        out << "<div class=\"panel\"><h2>面数区间分布</h2>"
            << "<div class=\"sub\">按去重网格的三角面数量归档,左闭右开;\"5000以上\"包含 5000 面。"
            << "参数化几何体按其展开后的图元数量计入。合计 "
            << STATS::formatNumber(totalCount) << " 个网格</div>";
        if (result._faceRanges.empty())
        {
            out << "<div class=\"empty\">没有网格数据</div></div>\n";
        }
        else
        {
            out << "<table><thead><tr><th>三角面区间</th><th class=\"num\">非参数化</th>"
                << "<th class=\"num\">参数化</th><th class=\"num\">合计</th><th>占比</th></tr></thead><tbody>";
            for (auto& range : result._faceRanges)
            {
                const   uint64_t    count   =   range._nonParametric + range._parametric;
                out << "<tr><td>" << escapeHtml(range._label) << "</td>"
                    << "<td class=\"num\">" << STATS::formatNumber(range._nonParametric) << "</td>"
                    << "<td class=\"num\">" << STATS::formatNumber(range._parametric) << "</td>"
                    << "<td class=\"num\">" << STATS::formatNumber(count) << "</td>"
                    << barCell(count, maxCount) << "</tr>";
            }
            out << "<tr class=\"total-row\"><td>合计</td><td class=\"num\">"
                << STATS::formatNumber(result._nonParametricCount) << "</td><td class=\"num\">"
                << STATS::formatNumber(result._parametricCount) << "</td><td class=\"num\">"
                << STATS::formatNumber(totalCount) << "</td><td></td></tr>";
            out << "</tbody></table></div>\n";
        }

        out << "<div class=\"panel\"><h2>异常几何体明细<span class=\"chip gray\">阈值 &gt; "
            << STATS::formatNumber(STATS::kLargeMeshThreshold) << "</span></h2>"
            << "<div class=\"sub\">仅统计非参数化几何体:三角面数或顶点数任一大于 "
            << STATS::formatNumber(STATS::kLargeMeshThreshold)
            << " 的网格单独列出,并给出全部引用节点的完整路径(从根节点到引用节点)</div>";
        if (result._largeMeshes.empty())
        {
            out << "<div class=\"empty\">没有面数或顶点数超过阈值的非参数化几何体</div></div>\n";
            return;
        }

        out << "<div class=\"scroll\"><table><thead><tr><th>网格(对象 ID)</th>"
            << "<th class=\"num\">三角面</th><th class=\"num\">顶点</th>"
            << "<th class=\"num\">引用节点</th><th>节点完整路径</th></tr></thead><tbody>";
        for (auto& mesh : result._largeMeshes)
        {
            out << "<tr><td class=\"mono\">" << escapeHtml(mesh._name) << "</td>"
                << "<td class=\"num\">" << STATS::formatNumber(mesh._faces) << "</td>"
                << "<td class=\"num\">" << STATS::formatNumber(mesh._vertices) << "</td>"
                << "<td class=\"num\">" << STATS::formatNumber(mesh._nodePaths.size()) << "</td><td>";
            for (auto& path : mesh._nodePaths)
                out << "<div class=\"mono\" style=\"margin:2px 0\">" << escapeHtml(path) << "</div>";
            out << "</td></tr>";
        }
        out << "</tbody></table></div></div>\n";
    }

    /// <summary>
    /// 生成组件类型分布面板
    /// </summary>
    /// <param name="result">统计结果</param>
    /// <param name="out">输出流</param>
    void    appendComponentPanel(const STATS::ProjectStatsResult& result,std::ostringstream& out)
    {
        uint64_t    maxCount    =   0;
        for (auto& record : result._componentTypes)
            maxCount =   std::max(maxCount, record._count);

        out << "<div class=\"panel\"><h2>组件类型分布</h2>"
            << "<div class=\"sub\">按节点上继承 FEComponent 的组件类名统计,类型名称由 className() 动态获取,动画组件也计入</div>"
            << "<div class=\"metrics\">"
            << "<div class=\"metric\"><div class=\"k\">组件总数</div><div class=\"v\">"
            << STATS::formatNumber(result._componentCount) << "</div></div>"
            << "<div class=\"metric\"><div class=\"k\">组件类型</div><div class=\"v\">"
            << STATS::formatNumber(result._componentTypes.size()) << "</div></div>"
            << "<div class=\"metric\"><div class=\"k\">节点总数</div><div class=\"v\">"
            << STATS::formatNumber(result._nodeCount) << "</div></div>"
            << "</div>";
        if (result._componentTypes.empty())
        {
            out << "<div class=\"empty\">节点上没有组件</div></div>\n";
            return;
        }
        out << "<table><thead><tr><th>组件类型</th><th class=\"num\">数量</th><th>占比</th></tr></thead><tbody>";
        for (auto& record : result._componentTypes)
        {
            out << "<tr><td class=\"mono\">" << escapeHtml(record._name) << "</td>"
                << "<td class=\"num\">" << STATS::formatNumber(record._count) << "</td>"
                << barCell(record._count, maxCount) << "</tr>";
        }
        out << "</tbody></table></div>\n";
    }

    /// <summary>
    /// 生成动画统计面板
    /// </summary>
    /// <param name="result">统计结果</param>
    /// <param name="out">输出流</param>
    void    appendAnimationPanel(const STATS::ProjectStatsResult& result,std::ostringstream& out)
    {
        const   STATS::AnimationSummary&    animation   =   result._animation;
        const   double  duration    =   animation._end - animation._start;

        out << "<div class=\"panel\"><h2>动画统计</h2>"
            << "<div class=\"sub\">统计节点上的动画组件、轨道与关键帧,时间统一为秒</div>"
            << "<div class=\"metrics\">"
            << "<div class=\"metric\"><div class=\"k\">动画组件</div><div class=\"v\">"
            << STATS::formatNumber(animation._animationCount) << "</div></div>"
            << "<div class=\"metric\"><div class=\"k\">动画剪辑(去重)</div><div class=\"v\">"
            << STATS::formatNumber(animation._clipCount) << "</div></div>"
            << "<div class=\"metric\"><div class=\"k\">动画节点</div><div class=\"v\">"
            << STATS::formatNumber(animation._animatedNodes) << "</div></div>"
            << "<div class=\"metric\"><div class=\"k\">轨道总数</div><div class=\"v\">"
            << STATS::formatNumber(animation._trackCount) << "</div></div>"
            << "<div class=\"metric\"><div class=\"k\">关键帧总数</div><div class=\"v\">"
            << STATS::formatNumber(animation._keyframeCount) << "</div></div>"
            << "<div class=\"metric\"><div class=\"k\">动画时长</div><div class=\"v\">"
            << STATS::formatSeconds(duration) << "</div></div>"
            << "<div class=\"metric\"><div class=\"k\">关键帧存储</div><div class=\"v\">"
            << STATS::formatBytes(animation._bytes) << "</div></div>"
            << "<div class=\"metric\"><div class=\"k\">空动画 / 禁用</div><div class=\"v\">"
            << STATS::formatNumber(animation._emptyAnimationCount) << " / "
            << STATS::formatNumber(animation._disabledAnimationCount) << "</div></div>"
            << "</div>";

        if (animation._animationCount == 0)
        {
            out << "<div class=\"empty\">文件中没有动画数据</div></div>\n";
            return;
        }

        out << "<h2 style=\"font-size:14px;margin:18px 0 2px\">轨道属性分布</h2>"
            << "<div class=\"sub\">按驱动属性与关键帧值类型聚合,关键帧数量降序</div>";
        if (animation._trackTypes.empty())
            out << "<div class=\"empty\">动画中没有轨道</div>";
        else
        {
            uint64_t    maxKeys =   0;
            for (auto& record : animation._trackTypes)
                maxKeys =   std::max(maxKeys, record._keys);
            out << "<div class=\"scroll\"><table><thead><tr><th>属性</th><th>值类型</th>"
                << "<th class=\"num\">轨道数</th><th class=\"num\">关键帧</th><th>关键帧占比</th></tr></thead><tbody>";
            for (auto& record : animation._trackTypes)
            {
                out << "<tr><td class=\"mono\">" << escapeHtml(record._property) << "</td>"
                    << "<td class=\"mono\">" << escapeHtml(record._valueType) << "</td>"
                    << "<td class=\"num\">" << STATS::formatNumber(record._tracks) << "</td>"
                    << "<td class=\"num\">" << STATS::formatNumber(record._keys) << "</td>"
                    << barCell(record._keys, maxKeys) << "</tr>";
            }
            out << "</tbody></table></div>";
        }

        out << "<h2 style=\"font-size:14px;margin:20px 0 2px\">动画明细</h2>"
            << "<div class=\"sub\">按关键帧数量降序,最多显示 200 条</div>"
            << "<div class=\"scroll\"><table><thead><tr><th>节点</th><th>动画名称</th>"
            << "<th class=\"num\">轨道</th><th class=\"num\">关键帧</th><th class=\"num\">区间(s)</th>"
            << "<th>状态</th></tr></thead><tbody>";
        for (auto& record : animation._animations)
        {
            out << "<tr><td>" << escapeHtml(record._node) << "</td>"
                << "<td>" << escapeHtml(record._name) << "</td>"
                << "<td class=\"num\">" << STATS::formatNumber(record._tracks) << "</td>"
                << "<td class=\"num\">" << STATS::formatNumber(record._keys) << "</td>"
                << "<td class=\"num\">" << STATS::formatSeconds(record._start) << " ~ "
                << STATS::formatSeconds(record._end) << "</td>"
                << "<td>" << (record._enabled ? "<span class=\"chip\">启用</span>"
                                              : "<span class=\"chip gray\">禁用</span>")
                << "</td></tr>";
        }
        out << "</tbody></table></div></div>\n";
    }

    /// <summary>
    /// 生成纹理清单面板
    /// </summary>
    /// <param name="result">统计结果</param>
    /// <param name="out">输出流</param>
    void    appendTexturePanel(const STATS::ProjectStatsResult& result,std::ostringstream& out)
    {
        out << "<div class=\"panel\"><h2>纹理清单</h2>"
            << "<div class=\"sub\">仅统计材质实际绑定且带来源数据的纹理,设备默认纹理不计入</div>";
        if (result._textures.empty())
        {
            out << "<div class=\"empty\">没有工程纹理</div></div>\n";
            return;
        }
        out << "<div class=\"scroll\"><table><thead><tr><th>名称</th><th>类型</th>"
            << "<th class=\"num\">尺寸</th><th>格式</th><th class=\"num\">Mip</th></tr></thead><tbody>";
        for (auto& texture : result._textures)
        {
            out << "<tr><td class=\"mono\">" << escapeHtml(texture._name) << "</td>"
                << "<td>" << escapeHtml(texture._type) << "</td>"
                << "<td class=\"num\">" << texture._width << " × " << texture._height << "</td>"
                << "<td class=\"mono\">" << escapeHtml(texture._format) << "</td>"
                << "<td class=\"num\">" << texture._mipmaps << "</td></tr>";
        }
        out << "</tbody></table></div></div>\n";
    }

    /// <summary>
    /// 生成运行时资源占用估算面板
    /// </summary>
    /// <param name="result">统计结果</param>
    /// <param name="out">输出流</param>
    void    appendRuntimePanel(const STATS::ProjectStatsResult& result,std::ostringstream& out)
    {
        const   STATS::RuntimeEstimate& estimate    =   result._runtime;
        auto    row =   [&out](const char* name,uint64_t video,uint64_t memory,const char* desc)
        {
            out << "<tr><td>" << name << "</td><td class=\"num\">" << STATS::formatBytes(video)
                << "</td><td class=\"num\">" << STATS::formatBytes(memory)
                << "</td><td class=\"muted\" style=\"font-size:12px\">" << desc << "</td></tr>";
        };

        out << "<div class=\"panel\"><h2>运行时资源占用估算</h2>"
            << "<div class=\"sub\">" << escapeHtml(estimate._note) << "</div>"
            << "<table><thead><tr><th>分项</th><th class=\"num\">显存</th><th class=\"num\">内存</th>"
            << "<th>说明</th></tr></thead><tbody>";
        row("顶点池", estimate._vertexBytes, estimate._vertexBytes, "去重顶点 × 顶点步长");
        row("索引池", estimate._indexBytes, 0, "按文件内索引位宽统计");
        row("实例与绘制命令", estimate._instanceBytes, 0, "带几何体节点 × 实例缓冲");
        row("纹理", estimate._textureBytes, estimate._textureBytes, "含 mip 与立方体面");
        row("面数据", 0, estimate._faceDataBytes, "CPU 侧三角面索引");
        row("对象结构", 0, estimate._objectBytes, "节点 / 几何体 / 材质对象开销");
        row("动画关键帧", 0, estimate._animationBytes, "时间数组 + 值数组");
        out << "<tr class=\"total-row\"><td>合计</td><td class=\"num\">"
            << STATS::formatBytes(estimate._videoMemoryBytes) << "</td><td class=\"num\">"
            << STATS::formatBytes(estimate._memoryBytes) << "</td><td class=\"muted\" style=\"font-size:12px\">"
            << "估算值,用于横向对比</td></tr>";
        out << "</tbody></table></div>\n";
    }

    /// <summary>
    /// 生成附加信息面板
    /// </summary>
    /// <param name="result">统计结果</param>
    /// <param name="out">输出流</param>
    void    appendExtraPanel(const STATS::ProjectStatsResult& result,std::ostringstream& out)
    {
        auto    item    =   [&out](const char* key,const STATS::Text& value)
        {
            out << "<div><div class=\"k\">" << key << "</div><div class=\"v\">"
                << escapeHtml(value) << "</div></div>";
        };
        out << "<div class=\"panel\"><h2>附加信息</h2>"
            << "<div class=\"sub\">文件与解析过程的辅助数据</div><div class=\"mini\">";
        item("入口对象", STATS::formatNumber(result._rootCount));
        item("对象表条目", STATS::formatNumber(result._objectCount));
        item("网格引用", STATS::formatNumber(result._meshRefCount));
        item("材质引用", STATS::formatNumber(result._materialRefCount));
        item("三角图元", STATS::formatNumber(result._trianglePrimitiveCount));
        item("线图元", STATS::formatNumber(result._linePrimitiveCount));
        item("点图元", STATS::formatNumber(result._pointPrimitiveCount));
        item("索引数据", STATS::formatBytes(result._indexBytesActual));
        item("解析耗时", STATS::formatSeconds(result._parseSeconds));
        item("文件修改时间", result._fileTime.empty() ? "未知" : result._fileTime);
        item("文件格式", result._fileFormat);
        out << "</div></div>\n";
    }

    /// <summary>
    /// 生成除页头外的所有统计区块,供单文件报告与文件夹详情复用
    /// </summary>
    /// <param name="result">统计结果</param>
    /// <returns>区块 HTML</returns>
    STATS::Text renderSections(const STATS::ProjectStatsResult& result)
    {
        std::ostringstream  out;
        appendMeshPanels(result, out);
        appendMeshQualityPanels(result, out);
        appendComponentPanel(result, out);
        appendAnimationPanel(result, out);
        appendTexturePanel(result, out);
        appendRuntimePanel(result, out);
        appendExtraPanel(result, out);
        return  out.str();
    }

    /// <summary>
    /// 文件夹统计的合计值
    /// </summary>
    struct  FolderTotals
    {
        /// <summary>
        /// 文件数量
        /// </summary>
        uint64_t    _files          =   0;
        /// <summary>
        /// 文件总字节数
        /// </summary>
        uint64_t    _fileBytes      =   0;
        /// <summary>
        /// 节点总数
        /// </summary>
        uint64_t    _nodes          =   0;
        /// <summary>
        /// 网格总数
        /// </summary>
        uint64_t    _meshes         =   0;
        /// <summary>
        /// 几何体总数
        /// </summary>
        uint64_t    _geometries     =   0;
        /// <summary>
        /// 材质总数
        /// </summary>
        uint64_t    _materials      =   0;
        /// <summary>
        /// 组件总数
        /// </summary>
        uint64_t    _components     =   0;
        /// <summary>
        /// 顶点总数
        /// </summary>
        uint64_t    _vertices       =   0;
        /// <summary>
        /// 三角面总数
        /// </summary>
        uint64_t    _faces          =   0;
        /// <summary>
        /// 动画总数
        /// </summary>
        uint64_t    _animations     =   0;
        /// <summary>
        /// 轨道总数
        /// </summary>
        uint64_t    _tracks         =   0;
        /// <summary>
        /// 关键帧总数
        /// </summary>
        uint64_t    _keyframes      =   0;
        /// <summary>
        /// 纹理总数
        /// </summary>
        uint64_t    _textures       =   0;
        /// <summary>
        /// 估算显存合计
        /// </summary>
        uint64_t    _videoMemory    =   0;
        /// <summary>
        /// 估算内存合计
        /// </summary>
        uint64_t    _memory         =   0;
        /// <summary>
        /// 最长动画时长
        /// </summary>
        double      _duration       =   0.0;
    };

    /// <summary>
    /// 累加一个文件的统计值
    /// </summary>
    /// <param name="totals">合计值</param>
    /// <param name="result">文件统计结果</param>
    void    accumulate(FolderTotals& totals,const STATS::ProjectStatsResult& result)
    {
        totals._files       +=  1;
        totals._fileBytes   +=  result._fileSize;
        totals._nodes       +=  result._nodeCount;
        totals._meshes      +=  result._meshCount;
        totals._geometries  +=  result.geometryCount();
        totals._materials   +=  result._materialCount;
        totals._components  +=  result._componentCount;
        totals._vertices    +=  result._vertexCount;
        totals._faces       +=  result._faceCount;
        totals._animations  +=  result._animation._animationCount;
        totals._tracks      +=  result._animation._trackCount;
        totals._keyframes   +=  result._animation._keyframeCount;
        totals._textures    +=  result.textureCount();
        totals._videoMemory +=  result._runtime._videoMemoryBytes;
        totals._memory      +=  result._runtime._memoryBytes;
        totals._duration    =   std::max(totals._duration, result._animation._end - result._animation._start);
    }

    /// <summary>
    /// 生成报告页脚
    /// </summary>
    /// <param name="out">输出流</param>
    void    endDocument(std::ostringstream& out)
    {
        out << "<div class=\"foot\">由 tool.project.stats 生成 · 统计数据来源于工程文件中的对象数据<br>"
            << "估算值为参考口径,请结合引擎实际运行情况判断</div>\n</div>\n</body>\n</html>\n";
    }
}

namespace   STATS
{
    bool    writeHtmlReport(const ProjectStatsResult& result,const Text& outputFile)
    {
        std::ostringstream  out;
        beginDocument(baseName(result._filePath) + " · 工程统计报告", out);

        const   AnimationSummary&   animation   =   result._animation;
        const   double              duration    =   animation._end - animation._start;

        out << "<header class=\"hero\"><div class=\"hero-main\">"
            << "<div class=\"eyebrow\">MINISOFT RENDER · PROJECT STATS</div>"
            << "<h1>" << escapeHtml(baseName(result._filePath)) << "</h1>"
            << "<div class=\"path\">" << escapeHtml(result._filePath) << "</div>"
            << "<div class=\"tags\"><span class=\"tag\">fepj</span>"
            << "<span class=\"tag\">版本 " << escapeHtml(result._fileVersion) << "</span>"
            << "<span class=\"tag\">" << escapeHtml(result._fileFormat) << "</span>"
            << "<span class=\"tag\">解析 " << STATS::formatSeconds(result._parseSeconds) << "</span>"
            << "</div></div>"
            << "<div class=\"hero-side\"><div class=\"big\">" << STATS::formatBytes(result._fileSize) << "</div>"
            << "<div class=\"small\">文件大小<br>"
            << escapeHtml(result._fileTime.empty() ? "修改时间未知" : result._fileTime)
            << "<br>估算显存 " << STATS::formatBytes(result._runtime._videoMemoryBytes)
            << "</div></div></header>\n";

        if (!result._warning.empty())
            out << "<div class=\"notice warn\">" << escapeHtml(result._warning) << "</div>\n";

        out << "<section class=\"cards\">"
            << metricCard("节点", STATS::formatNumber(result._nodeCount),
                          "入口 " + STATS::formatNumber(result._rootCount))
            << metricCard("网格(去重)", STATS::formatNumber(result._meshCount),
                          "引用 " + STATS::formatNumber(result._meshRefCount))
            << metricCard("几何体", STATS::formatNumber(result.geometryCount()),
                          "参数化 " + STATS::formatNumber(result._parametricCount))
            << metricCard("材质", STATS::formatNumber(result._materialCount),
                          "引用 " + STATS::formatNumber(result._materialRefCount))
            << metricCard("组件", STATS::formatNumber(result._componentCount),
                          STATS::formatNumber(result._componentTypes.size()) + " 种类型")
            << metricCard("三角面", STATS::formatNumber(result._faceCount), "去重网格合计")
            << metricCard("顶点", STATS::formatNumber(result._vertexCount), "去重网格合计")
            << metricCard("纹理", STATS::formatNumber(result.textureCount()),
                          STATS::formatBytes(result._runtime._textureBytes))
            << metricCard("动画 / 关键帧", STATS::formatNumber(animation._animationCount),
                          STATS::formatNumber(animation._keyframeCount) + " 个关键帧")
            << metricCard("动画时长", STATS::formatSeconds(duration),
                          STATS::formatNumber(animation._trackCount) + " 条轨道")
            << "</section>\n";

        out << renderSections(result);
        endDocument(out);

        std::ofstream   file(outputFile, std::ios::binary);
        if (!file.is_open())
            return  false;
        const   Text    html    =   out.str();
        file.write(html.data(), (std::streamsize)html.size());
        return  file.good();
    }

    bool    writeFolderReport(const ProjectStatsResults& results,
                              const Text& folderPath,const Text& outputFile)
    {
        FolderTotals    totals;
        for (auto& result : results)
            accumulate(totals, result);

        std::ostringstream  out;
        beginDocument(baseName(folderPath) + " · 文件夹统计报告", out);

        out << "<header class=\"hero\"><div class=\"hero-main\">"
            << "<div class=\"eyebrow\">MINISOFT RENDER · FOLDER STATS</div>"
            << "<h1>" << escapeHtml(baseName(folderPath)) << "</h1>"
            << "<div class=\"path\">" << escapeHtml(folderPath) << "</div>"
            << "<div class=\"tags\"><span class=\"tag\">" << totals._files << " 个文件</span>"
            << "<span class=\"tag\">合计 " << STATS::formatBytes(totals._fileBytes) << "</span>"
            << "<span class=\"tag\">动画 " << STATS::formatNumber(totals._animations) << "</span>"
            << "<span class=\"tag\">关键帧 " << STATS::formatNumber(totals._keyframes) << "</span>"
            << "</div></div>"
            << "<div class=\"hero-side\"><div class=\"big\">"
            << STATS::formatBytes(totals._videoMemory) << "</div>"
            << "<div class=\"small\">估算显存合计<br>估算内存 "
            << STATS::formatBytes(totals._memory) << "<br>最长动画 "
            << STATS::formatSeconds(totals._duration) << "</div></div></header>\n";

        out << "<section class=\"cards\">"
            << metricCard("文件", STATS::formatNumber(totals._files),
                          STATS::formatBytes(totals._fileBytes))
            << metricCard("节点", STATS::formatNumber(totals._nodes), "全部文件合计")
            << metricCard("网格(去重)", STATS::formatNumber(totals._meshes),
                          "几何体 " + STATS::formatNumber(totals._geometries))
            << metricCard("材质", STATS::formatNumber(totals._materials),
                          "纹理 " + STATS::formatNumber(totals._textures))
            << metricCard("组件", STATS::formatNumber(totals._components),
                          "含动画组件")
            << metricCard("三角面", STATS::formatNumber(totals._faces), "全部文件合计")
            << metricCard("顶点", STATS::formatNumber(totals._vertices), "全部文件合计")
            << metricCard("动画", STATS::formatNumber(totals._animations),
                          STATS::formatNumber(totals._tracks) + " 条轨道")
            << metricCard("关键帧", STATS::formatNumber(totals._keyframes),
                          STATS::formatBytes(totals._memory))
            << "</section>\n";

        out << "<div class=\"panel\"><h2>文件对比</h2>"
            << "<div class=\"sub\">点击文件行展开该文件的完整统计(几何体、顶点格式、动画、纹理与资源估算)</div>";
        if (results.empty())
        {
            out << "<div class=\"empty\">文件夹内没有可统计的 fepj 文件</div></div>\n";
        }
        else
        {
            out << "<div class=\"scroll\" style=\"max-height:none;border:0\">";
            for (size_t index = 0; index < results.size(); ++index)
            {
                const   ProjectStatsResult& result  =   results[index];
                const   AnimationSummary&   animation   =   result._animation;
                const   double              duration    =   animation._end - animation._start;
                const   bool                failed      =   !result._ok;

                std::ostringstream  summary;
                summary << "<summary><span class=\"twisty\"></span>"
                        << "<span class=\"name\">" << escapeHtml(baseName(result._filePath)) << "</span>"
                        << "<span class=\"pill\">" << STATS::formatBytes(result._fileSize) << "</span>"
                        << "<span class=\"pill\">节点 " << STATS::formatNumber(result._nodeCount) << "</span>"
                        << "<span class=\"pill\">网格 " << STATS::formatNumber(result._meshCount) << "</span>"
                        << "<span class=\"pill\">组件 " << STATS::formatNumber(result._componentCount) << "</span>"
                        << "<span class=\"pill\">三角面 " << STATS::formatNumber(result._faceCount) << "</span>"
                        << "<span class=\"pill\">动画 " << STATS::formatNumber(animation._animationCount) << "</span>"
                        << "<span class=\"pill\">关键帧 " << STATS::formatNumber(animation._keyframeCount) << "</span>"
                        << "<span class=\"pill\">显存 " << STATS::formatBytes(result._runtime._videoMemoryBytes) << "</span>";
                if (!failed)
                    summary << "<span class=\"pill\">时长 " << STATS::formatSeconds(duration) << "</span>";
                summary << "</summary>";

                out << "<details class=\"file\">" << summary.str()
                    << "<div class=\"file-body\">";
                if (failed)
                {
                    out << "<div class=\"notice err\">" << escapeHtml(result._error.empty() ? "解析失败" : result._error)
                        << "</div>";
                    out << "<div class=\"mono\">" << escapeHtml(result._filePath) << "</div>";
                }
                else
                {
                    if (!result._warning.empty())
                        out << "<div class=\"notice warn\">" << escapeHtml(result._warning) << "</div>";
                    out << "<div class=\"mini\">"
                        << "<div><div class=\"k\">几何体</div><div class=\"v\">"
                        << STATS::formatNumber(result.geometryCount()) << "</div></div>"
                        << "<div><div class=\"k\">材质</div><div class=\"v\">"
                        << STATS::formatNumber(result._materialCount) << "</div></div>"
                        << "<div><div class=\"k\">顶点</div><div class=\"v\">"
                        << STATS::formatNumber(result._vertexCount) << "</div></div>"
                        << "<div><div class=\"k\">纹理</div><div class=\"v\">"
                        << STATS::formatNumber(result.textureCount()) << "</div></div>"
                        << "<div><div class=\"k\">轨道</div><div class=\"v\">"
                        << STATS::formatNumber(animation._trackCount) << "</div></div>"
                        << "<div><div class=\"k\">估算内存</div><div class=\"v\">"
                        << STATS::formatBytes(result._runtime._memoryBytes) << "</div></div>"
                        << "<div><div class=\"k\">解析耗时</div><div class=\"v\">"
                        << STATS::formatSeconds(result._parseSeconds) << "</div></div>"
                        << "</div>";
                    out << renderSections(result);
                }
                out << "</div></details>\n";
            }
            out << "</div></div>\n";
        }

        endDocument(out);

        std::ofstream   file(outputFile, std::ios::binary);
        if (!file.is_open())
            return  false;
        const   Text    html    =   out.str();
        file.write(html.data(), (std::streamsize)html.size());
        return  file.good();
    }
}
