#include    <algorithm>
#include    <cctype>
#include    <cstdio>
#include    <cstdlib>
#include    <ctime>
#include    <filesystem>
#include    <fstream>
#include    <string>
#include    <vector>

#include    "FEModelOptimizer.hpp"

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/fileFormat/model/fepj/FEFormatFepjReader.hpp"
#include    "../../../inc/fileFormat/model/fepj/FEFormatFepjWriter.hpp"
#include    "../../../inc/graphic/FEScene.h"

/// 材质/纹理对象在构造时需要渲染设备,注册 Vulkan 后端供工具模式使用
USING_PLUGIN(rs_vulkan);

namespace
{
    /// <summary>
    /// 静默的 fepj 读取器:工具模式不需要打印进度
    /// </summary>
    class   FESilentFepjReader : public FE::FEFormatFepjReader
    {
    public:
        using   FEFormatFepjReader::FEFormatFepjReader;

        virtual void    onProgress(FE::real) override
        {}
    };

    /// <summary>
    /// 静默的 fepj 写入器
    /// </summary>
    class   FESilentFepjWriter : public FE::FEFormatFepjWriter
    {
    public:
        using   FEFormatFepjWriter::FEFormatFepjWriter;

        virtual void    onProgress(FE::real) override
        {}
    };

    /// <summary>
    /// 命令行参数
    /// </summary>
    struct  CommandLine
    {
        std::filesystem::path   _input;
        std::filesystem::path   _output;
        std::filesystem::path   _report;
        FE::OptimizeOption      _option;
        /// <summary>是否生成 HTML 报告</summary>
        bool                    _reportEnabled  =   true;
        /// <summary>是否通过 --report 显式指定路径</summary>
        bool                    _reportExplicit =   false;
        /// <summary>是否只显示帮助</summary>
        bool                    _help   =   false;
    };

    void    printUsage()
    {
        std::printf(
            "tool.optimize - fepj 模型优化工具\n"
            "\n"
            "用法:\n"
            "  tool.optimize <input.fepj> [-o <output.fepj>] [选项]\n"
            "\n"
            "选项:\n"
            "  -o, --output <file>     输出路径,默认 <input>.opt.fepj;与输入相同则原地覆盖\n"
            "      --param             开启参数化(默认开启)\n"
            "      --no-param          关闭参数化\n"
            "      --dedup             开启去重(网格/材质/纹理,默认开启)\n"
            "      --no-dedup          关闭网格/材质/纹理去重\n"
            "      --remove-empty-leaves[=true|false]\n"
            "                          递归删除无有效 Mesh 的空叶子及级联变空的父节点\n"
            "                          默认 true;可用 --remove-empty-leaves=false 关闭\n"
            "      --no-remove-empty-leaves\n"
            "                          关闭空叶子清理(等价于 --remove-empty-leaves=false)\n"
            "      --dedup-transform   去重时识别顶点已烘焙平移/缩放/旋转的副本\n"
            "      --types <list>      限定参数化类型,逗号分隔:\n"
            "                          box,plane,sphere,cylinder,torus,prcn,prpy,prdh,prcp,prrt\n"
            "      --tolerance <v>     参数化等价判定容差,相对包围盒对角线(默认 1e-4)\n"
            "      --dry-run           只统计,不写文件\n"
            "      --report <file>     输出 HTML 优化报告;默认 <output>.optimize.html\n"
            "      --no-report         不生成 HTML 优化报告\n"
            "  -h, --help              显示帮助\n");
    }

    /// <summary>
    /// 解析逗号分隔的类型列表
    /// </summary>
    FE::Strings parseTypes(const std::string& text)
    {
        FE::Strings result;
        size_t      begin   =   0;
        while (begin <= text.size())
        {
            const   size_t  end =   text.find(',',begin);
            std::string     item    =   text.substr(begin,end == std::string::npos ? std::string::npos : end - begin);
            item.erase(std::remove_if(item.begin(),item.end(),[](unsigned char ch){ return  std::isspace(ch) != 0; }),item.end());
            if (!item.empty())
                result.push_back(item);
            if (end == std::string::npos)
                break;
            begin   =   end + 1;
        }
        return  result;
    }

    /// <summary>
    /// 解析布尔开关值:支持 true/false、1/0、yes/no、on/off
    /// </summary>
    /// <param name="text">等号后的原始文本,允许为空(视为 true)</param>
    /// <param name="value">解析结果输出</param>
    /// <returns>true 表示文本是受支持的布尔值</returns>
    bool    parseBoolValue(const std::string& text,bool& value)
    {
        if (text.empty() || text == "1" || text == "true" || text == "on" || text == "yes")
        {
            value   =   true;
            return  true;
        }
        if (text == "0" || text == "false" || text == "off" || text == "no")
        {
            value   =   false;
            return  true;
        }
        return  false;
    }

    bool    parseCommandLine(int argc,char** argv,CommandLine& out)
    {
        for (int i = 1; i < argc; ++i)
        {
            const   std::string arg =   argv[i];
            if (arg == "-h" || arg == "--help")
            {
                out._help   =   true;
                return  true;
            }
            if (arg == "-o" || arg == "--output")
            {
                if (++i >= argc)
                    return  false;
                out._output =   argv[i];
            }
            else if (arg == "--param")
            {
                out._option._param  =   true;
            }
            else if (arg == "--no-param")
            {
                out._option._param  =   false;
            }
            else if (arg == "--dedup")
            {
                out._option._dedup  =   true;
            }
            else if (arg == "--no-dedup")
            {
                out._option._dedup  =   false;
            }
            else if (arg == "--remove-empty-leaves" || arg.rfind("--remove-empty-leaves=",0) == 0)
            {
                const   size_t  equal   =   arg.find('=');
                const   std::string text    =   equal == std::string::npos ? std::string() : arg.substr(equal + 1);
                bool    value   =   true;
                if (!parseBoolValue(text,value))
                {
                    std::printf("无效布尔值: %s(支持 true/false、1/0、yes/no、on/off)\n",arg.c_str());
                    return  false;
                }
                out._option._removeEmptyLeaves  =   value;
            }
            else if (arg == "--no-remove-empty-leaves")
            {
                out._option._removeEmptyLeaves  =   false;
            }
            else if (arg == "--dedup-transform")
            {
                out._option._dedupTransform =   true;
            }
            else if (arg == "--types")
            {
                if (++i >= argc)
                    return  false;
                out._option._types  =   parseTypes(argv[i]);
            }
            else if (arg == "--tolerance")
            {
                if (++i >= argc)
                    return  false;
                char*   stop    =   nullptr;
                const   double  value   =   std::strtod(argv[i],&stop);
                if (stop == argv[i] || value <= 0.0)
                    return  false;
                out._option._tolerance  =   FE::real(value);
            }
            else if (arg == "--dry-run")
            {
                out._option._dryRun =   true;
            }
            else if (arg == "--report")
            {
                if (++i >= argc)
                    return  false;
                out._report =   argv[i];
                out._reportEnabled  =   true;
                out._reportExplicit =   true;
            }
            else if (arg == "--no-report")
            {
                out._report.clear();
                out._reportEnabled  =   false;
            }
            else if (!arg.empty() && arg[0] == '-')
            {
                std::printf("未知选项: %s\n",arg.c_str());
                return  false;
            }
            else if (out._input.empty())
            {
                out._input  =   arg;
            }
            else
            {
                std::printf("多余的位置参数: %s\n",arg.c_str());
                return  false;
            }
        }
        return  !out._input.empty();
    }

    /// <summary>
    /// 无头场景守卫:析构时先释放场景再销毁上下文,
    /// 保证渲染设备在 DLL 卸载前销毁
    /// </summary>
    struct  EngineGuard
    {
        /// <summary>
        /// 无头渲染场景
        /// </summary>
        FE::Scene       _scene;
        /// <summary>
        /// 引擎上下文
        /// </summary>
        FE::FEContext&  _ctx;
        /// <summary>
        /// 先放弃本地引用,再由上下文销毁场景与设备
        /// </summary>
        ~EngineGuard()
        {
            _scene  =   nullptr;
            _ctx.destroy();
        }
    };

    FE::uint64 fileSize(const std::filesystem::path& path)
    {
        std::error_code code;
        const   auto    size    =   std::filesystem::file_size(path,code);
        return  code ? 0 : FE::uint64(size);
    }

    void    printStats(const FE::OptimizeStats& stats,FE::uint64 inputBytes,FE::uint64 outputBytes,bool dryRun)
    {
        std::printf("\n===== 优化统计 =====\n");
        std::printf("节点: %u -> %u (空节点清理删除 %u)\n",
                    stats._nodes,stats._nodesAfter,stats._emptyNodesRemoved);
        std::printf("唯一网格: %u -> %u (随空节点移除 %u,解除引用 %u)\n",
                    stats._meshes,stats._meshesAfter,stats._removedMeshes,stats._removedMeshRefs);
        std::printf("唯一几何体: %u\n",stats._geometries);

        std::printf("\n--- 网格去重 ---\n");
        std::printf("带网格的节点引用: %u\n",stats._dedup._meshRefs);
        std::printf("去重后唯一网格: %u\n",stats._dedup._uniqueMeshes);
        std::printf("合并节点引用: %u\n",stats._dedup._mergedRefs);
        std::printf("  平移匹配: %u\n",stats._dedup._translatedMerged);
        std::printf("  缩放匹配: %u\n",stats._dedup._scaledMerged);
        std::printf("  旋转匹配: %u\n",stats._dedup._rotatedMerged);
        std::printf("  相似变换匹配: %u\n",stats._dedup._similarityMerged);
        std::printf("跳过(蒙皮/骨骼/LOD/参数化/动画): %u\n",stats._dedup._skipped);
        std::printf("去重节省字节: %llu\n",(unsigned long long)stats._dedup._bytesSaved);

        std::printf("\n--- 参数化 ---\n");
        std::printf("参与判定网格: %u\n",stats._paramCandidates);
        std::printf("成功参数化: %u\n",stats._paramConverted);
        std::printf("跳过/未匹配: %u\n",stats._paramSkipped);
        std::vector<std::pair<std::string,FE::uint32>> byType(stats._paramByType.begin(),stats._paramByType.end());
        std::sort(byType.begin(),byType.end(),[](const auto& left,const auto& right){ return  left.first < right.first; });
        for (const auto& item : byType)
            std::printf("  %-9s: %u\n",item.first.c_str(),item.second);
        std::printf("几何对象共享: %u\n",stats._geometryShared);
        std::printf("参数化网格合并: %u\n",stats._paramMeshMerged);

        std::printf("\n--- 材质/纹理去重 ---\n");
        std::printf("去重后唯一材质: %u\n",stats._materials);
        std::printf("材质合并: %u\n",stats._materialMerged);
        std::printf("去重后唯一纹理: %u\n",stats._textures);
        std::printf("纹理合并: %u\n",stats._textureMerged);

        std::printf("\n--- 文件 ---\n");
        std::printf("输入字节: %llu\n",(unsigned long long)inputBytes);
        if (dryRun)
        {
            std::printf("已跳过写文件(--dry-run)\n");
        }
        else
        {
            std::printf("输出字节: %llu\n",(unsigned long long)outputBytes);
            if (inputBytes > outputBytes)
                std::printf("体积减少: %llu\n",(unsigned long long)(inputBytes - outputBytes));
            else
                std::printf("体积增加: %llu\n",(unsigned long long)(outputBytes - inputBytes));
        }
    }

    /// <summary>
    /// 转义写入 HTML 的文本,避免路径或名称中的特殊字符破坏文档结构
    /// </summary>
    /// <param name="text">原始 UTF-8 文本</param>
    /// <returns>转义后的 HTML 安全文本</returns>
    std::string htmlEscape(const std::string& text)
    {
        std::string result;
        result.reserve(text.size() + 16);
        for (char ch : text)
        {
            switch (ch)
            {
            case '&':   result +=  "&amp;";     break;
            case '<':   result +=  "&lt;";      break;
            case '>':   result +=  "&gt;";      break;
            case '"':   result +=  "&quot;";    break;
            case '\'':  result +=  "&#39;";     break;
            default:    result.push_back(ch);   break;
            }
        }
        return  result;
    }

    /// <summary>
    /// 生成带千位分隔符的整数文本,便于阅读大场景统计
    /// </summary>
    /// <param name="value">待格式化的非负整数</param>
    /// <returns>本地化无关的逗号分组文本</returns>
    std::string formatCount(FE::uint64 value)
    {
        const   std::string digits  =   std::to_string(value);
        std::string result;
        const   size_t  first   =   digits.size() % 3;
        for (size_t i = 0; i < digits.size(); ++i)
        {
            if (i != 0 && i % 3 == first)
                result.push_back(',');
            result.push_back(digits[i]);
        }
        return  result;
    }

    /// <summary>
    /// 写入单文件 HTML 优化报告;样式内联,不依赖网络或外部资源
    /// </summary>
    /// <param name="reportPath">报告输出路径</param>
    /// <param name="inputPath">输入 fepj 路径</param>
    /// <param name="outputPath">优化输出 fepj 路径</param>
    /// <param name="option">本次优化选项</param>
    /// <param name="stats">优化统计</param>
    /// <param name="inputBytes">输入文件字节数</param>
    /// <param name="outputBytes">输出文件字节数,dry-run 时为 0</param>
    /// <param name="dryRun">是否为只统计模式</param>
    /// <returns>true 表示报告写入成功</returns>
    bool    writeHtmlReport(const std::filesystem::path& reportPath,
                             const std::filesystem::path& inputPath,
                             const std::filesystem::path& outputPath,
                             const FE::OptimizeOption& option,
                             const FE::OptimizeStats& stats,
                             FE::uint64 inputBytes,
                             FE::uint64 outputBytes,
                             bool dryRun)
    {
        std::error_code code;
        const   auto    parent  =   reportPath.parent_path();
        if (!parent.empty())
            std::filesystem::create_directories(parent,code);

        std::ofstream   file(reportPath,std::ios::binary | std::ios::trunc);
        if (!file.is_open())
            return  false;

        std::time_t now =   std::time(nullptr);
        std::tm     local{};
#if defined(_WIN32)
        localtime_s(&local,&now);
#else
        localtime_r(&now,&local);
#endif
        char    timeText[32]   =   {0};
        std::strftime(timeText,sizeof(timeText),"%Y-%m-%d %H:%M:%S",&local);

        const   std::string input   =   htmlEscape(inputPath.string());
        const   std::string output  =   htmlEscape(outputPath.string());
        const   std::string mode    =   dryRun ? "Dry Run(只统计,未写模型)" : "已写出优化模型";
        const   std::string cleanup =   option._removeEmptyLeaves ? "开启" : "关闭";
        const   std::string param   =   option._param ? "开启" : "关闭";
        const   std::string dedup   =   option._dedup ? "开启" : "关闭";

        file << "<!-- Generated by Trae Work -->\n"
             << "<!DOCTYPE html>\n"
             << "<html lang=\"zh-CN\">\n<head>\n<meta charset=\"UTF-8\">\n"
             << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\n"
             << "<title>tool.optimize 优化报告</title>\n"
             << "<style>\n"
             << ":root{--bg:#14181c;--bg2:#1d2329;--ink:#e8edf1;--muted:#9aa7b2;"
             << "--rule:#333d46;--accent:#56c8a5;--accent2:#7aa7ff;--warn:#e0b25f;"
             << "--radius:10px;--max:1080px}\n"
             << "*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--ink);"
             << "font-family:\"Microsoft YaHei\",\"PingFang SC\",system-ui,sans-serif;"
             << "font-size:15px;line-height:1.7}main{max-width:var(--max);margin:0 auto;padding:48px 28px 72px}"
             << "header{border-bottom:1px solid var(--rule);padding-bottom:28px;margin-bottom:30px}"
             << ".eyebrow{color:var(--accent);font-size:12px;font-weight:700;letter-spacing:.16em;"
             << "text-transform:uppercase}h1{font-size:32px;line-height:1.25;margin:10px 0 12px}"
             << "h2{font-size:19px;margin:38px 0 14px;padding-left:12px;border-left:4px solid var(--accent)}"
             << "p{margin:8px 0;color:var(--muted)}.meta{display:flex;flex-wrap:wrap;gap:8px;margin-top:16px}"
             << ".meta span{background:var(--bg2);border:1px solid var(--rule);border-radius:999px;"
             << "padding:3px 12px;color:var(--muted);font-size:12px}"
             << ".cards{display:grid;grid-template-columns:repeat(4,1fr);gap:14px}"
             << ".card{background:var(--bg2);border:1px solid var(--rule);border-radius:var(--radius);padding:18px}"
             << ".card .value{font-size:28px;font-weight:750;color:var(--accent);line-height:1.2;"
             << "font-variant-numeric:tabular-nums}.card .label{color:var(--muted);font-size:13px;margin-top:7px}"
             << ".card.secondary .value{color:var(--accent2)}"
             << ".table-wrap{overflow-x:auto;overflow-y:auto;max-height:600px;border:1px solid var(--rule);"
             << "border-radius:var(--radius)}table{width:100%;border-collapse:collapse;font-size:14px}"
             << "th,td{padding:10px 14px;border-bottom:1px solid var(--rule);text-align:left;vertical-align:top}"
             << "th{position:sticky;top:0;background:var(--bg2);color:var(--ink);z-index:1}"
             << "td:last-child,th:last-child{text-align:right;font-variant-numeric:tabular-nums;white-space:nowrap}"
             << "tr:last-child td{border-bottom:0}code{font-family:Consolas,monospace;color:var(--accent2);"
             << "overflow-wrap:anywhere}.note{border-left:3px solid var(--warn);background:var(--bg2);"
             << "padding:12px 16px;border-radius:0 var(--radius) var(--radius) 0;color:var(--muted)}"
             << "footer{margin-top:42px;padding-top:18px;border-top:1px solid var(--rule);"
             << "color:var(--muted);font-size:12px}@media(max-width:820px){.cards{grid-template-columns:repeat(2,1fr)}"
             << "main{padding:30px 18px 54px}h1{font-size:26px}}@media(max-width:480px){.cards{grid-template-columns:1fr}}"
             << "@media print{body{background:#fff;color:#111}.card,.table-wrap,.note{border-color:#ccc}"
             << "th{background:#eee;color:#111}.card .value,code{color:#176b55}}"
             << "</style>\n</head>\n<body>\n<main>\n"
             << "<header><div class=\"eyebrow\">Model Optimization Report</div>\n"
             << "<h1>tool.optimize 优化报告</h1>\n"
             << "<p>生成时间:" << timeText << " · " << htmlEscape(mode) << "</p>\n"
             << "<div class=\"meta\"><span>空叶子清理:" << cleanup << "</span>"
             << "<span>参数化:" << param << "</span><span>去重:" << dedup << "</span>"
             << "<span>移除引用:" << formatCount(stats._removedMeshRefs) << "</span></div>\n"
             << "<p>输入:<code>" << input << "</code><br>输出:<code>" << output << "</code></p></header>\n"
             << "<section><h2>清理结果</h2><div class=\"cards\">\n"
             << "<div class=\"card\"><div class=\"value\">" << formatCount(stats._emptyNodesRemoved)
             << "</div><div class=\"label\">删除的空节点(含级联父节点)</div></div>\n"
             << "<div class=\"card secondary\"><div class=\"value\">" << formatCount(stats._removedMeshRefs)
             << "</div><div class=\"label\">解除的 Mesh 节点引用</div></div>\n"
             << "<div class=\"card\"><div class=\"value\">" << formatCount(stats._removedMeshes)
             << "</div><div class=\"label\">不再被场景引用的唯一 Mesh</div></div>\n"
             << "<div class=\"card secondary\"><div class=\"value\">" << formatCount(stats._nodesAfter)
             << "</div><div class=\"label\">优化后剩余节点</div></div>\n"
             << "</div></section>\n"
             << "<section><h2>节点与 Mesh</h2><div class=\"table-wrap\"><table>\n"
             << "<thead><tr><th>指标</th><th>优化前</th><th>优化后</th><th>变化</th></tr></thead><tbody>\n"
             << "<tr><td>场景节点</td><td>" << formatCount(stats._nodes) << "</td><td>"
             << formatCount(stats._nodesAfter) << "</td><td>-" << formatCount(stats._emptyNodesRemoved)
             << "</td></tr>\n"
             << "<tr><td>唯一 Mesh(按对象去重)</td><td>" << formatCount(stats._meshes) << "</td><td>"
             << formatCount(stats._meshesAfter) << "</td><td>总减少 "
             << formatCount(stats._meshes > stats._meshesAfter ? stats._meshes - stats._meshesAfter : 0)
             << ";其中空节点清理 " << formatCount(stats._removedMeshes) << "</td></tr>\n"
             << "<tr><td>唯一几何体</td><td colspan=\"2\">" << formatCount(stats._geometries)
             << "</td><td>—</td></tr>\n"
             << "</tbody></table></div></section>\n"
             << "<section><h2>原有优化统计</h2><div class=\"table-wrap\"><table>\n"
             << "<thead><tr><th>项目</th><th>数量</th></tr></thead><tbody>\n"
             << "<tr><td>带 Mesh 的节点引用(去重阶段)</td><td>" << formatCount(stats._dedup._meshRefs) << "</td></tr>\n"
             << "<tr><td>网格合并引用</td><td>" << formatCount(stats._dedup._mergedRefs) << "</td></tr>\n"
             << "<tr><td>成功参数化网格</td><td>" << formatCount(stats._paramConverted) << "</td></tr>\n"
             << "<tr><td>参数化未匹配/跳过</td><td>" << formatCount(stats._paramSkipped) << "</td></tr>\n"
             << "<tr><td>参数化网格合并</td><td>" << formatCount(stats._paramMeshMerged) << "</td></tr>\n"
             << "<tr><td>几何对象共享</td><td>" << formatCount(stats._geometryShared) << "</td></tr>\n"
             << "<tr><td>唯一材质 / 材质合并</td><td>" << formatCount(stats._materials) << " / "
             << formatCount(stats._materialMerged) << "</td></tr>\n"
             << "<tr><td>唯一纹理 / 纹理合并</td><td>" << formatCount(stats._textures) << " / "
             << formatCount(stats._textureMerged) << "</td></tr>\n"
             << "<tr><td>去重节省字节</td><td>" << formatCount(stats._dedup._bytesSaved) << "</td></tr>\n"
             << "</tbody></table></div></section>\n"
             << "<section><h2>文件体积</h2><div class=\"table-wrap\"><table>\n"
             << "<thead><tr><th>项目</th><th>字节</th></tr></thead><tbody>\n"
             << "<tr><td>输入文件</td><td>" << formatCount(inputBytes) << "</td></tr>\n";
        if (dryRun)
            file << "<tr><td>输出文件</td><td>未写入(--dry-run)</td></tr>\n";
        else
            file << "<tr><td>输出文件</td><td>" << formatCount(outputBytes) << "</td></tr>\n";
        file << "</tbody></table></div></section>\n"
             << "<section><h2>统计口径与安全规则</h2>\n"
             << "<p class=\"note\">只有同时具备位置顶点数据和至少一个非空图元,或已绑定参数化几何体的 Mesh "
             << "才被视为有效 Mesh。空壳 Mesh 所在节点按空节点处理。</p>\n"
             << "<p>删除从叶子向上递归:子节点全部删除后,若父节点也没有有效 Mesh,"
             << "父节点继续被删除,直到遇到仍有有效 Mesh 或仍保留子节点的层级。</p>\n"
             << "<p>本开关只以“有效 Mesh + 子节点是否为空”为判定依据;动画、约束、蒙皮等组件"
             << "不会单独阻止空节点删除,需要保留这些数据时请显式关闭清理。"
             << "“解除的 Mesh 引用”按被删除节点计数;“唯一 Mesh”按 Mesh 对象指针去重,共享 Mesh 不会重复计数。</p>\n"
             << "</section>\n<footer>由 tool.optimize 生成 · 本报告为单文件 HTML,可直接归档或用浏览器打开。</footer>\n"
             << "</main>\n</body>\n</html>\n";

        file.flush();
        return  file.good();
    }
}

int     main(int argc,char** argv)
{
    CommandLine commandLine;
    if (!parseCommandLine(argc,argv,commandLine))
    {
        printUsage();
        return  1;
    }
    if (commandLine._help)
    {
        printUsage();
        return  0;
    }

    if (commandLine._output.empty())
    {
        std::filesystem::path   output  =   commandLine._input;
        output.replace_extension(".opt.fepj");
        commandLine._output =   output;
    }

    const   FE::uint64  inputBytes  =   fileSize(commandLine._input);
    if (inputBytes == 0)
    {
        std::printf("无法读取输入文件: %s\n",commandLine._input.string().c_str());
        return  2;
    }

    FE::FEContext&  ctx =   FE::FEContext::instance();

    /// ---- 材质/纹理创建需要渲染设备:用无头场景初始化,不创建窗口 ----
    {
        const   std::filesystem::path   exeDir  =   std::filesystem::absolute(std::filesystem::path(argv[0])).parent_path();
        if (!exeDir.empty())
        {
            ctx.setWorkPath(exeDir.string());
            ctx.setResourcePath(exeDir.parent_path().string());
        }
    }
    EngineGuard engine{new FE::FEScene(ctx),ctx};
    engine._scene->setSampleCount(1);
    if (!engine._scene->setupHeadless(16,16,FE::RS_VULKAN))
    {
        std::printf("初始化无头渲染设备失败: 优化需要可用的图形设备以还原材质与纹理\n");
        return  8;
    }

    FESilentFepjReader  reader(ctx);
    /// 材质/纹理去重统一在优化器里执行并计入统计,读取阶段不再隐式去重
    reader.setParam(FE::TBCXDedupMaterials,false);
    FE::Objects         objects =   reader.readFiles({commandLine._input.string()});
    if (objects.empty())
    {
        std::printf("输入文件没有可用的入口对象: %s\n",commandLine._input.string().c_str());
        return  3;
    }

    const   FE::OptimizeStats   stats   =   FE::FEModelOptimizer::optimize(objects,commandLine._option);
    FE::uint64  outputBytes =   0;
    if (commandLine._option._dryRun)
    {
        printStats(stats,inputBytes,0,true);
    }
    else
    {
        FESilentFepjWriter  writer(ctx);
        if (!writer.writeFile(objects,commandLine._output.string()))
        {
            std::printf("写入输出文件失败: %s\n",commandLine._output.string().c_str());
            objects.clear();
            return  4;
        }
        outputBytes =   fileSize(commandLine._output);
        printStats(stats,inputBytes,outputBytes,false);
    }

    int result  =   0;
    if (commandLine._reportEnabled)
    {
        if (!commandLine._reportExplicit)
        {
            commandLine._report  =   commandLine._output;
            commandLine._report +=  ".optimize.html";
        }
        if (!writeHtmlReport(commandLine._report,commandLine._input,commandLine._output,
                             commandLine._option,stats,inputBytes,outputBytes,
                             commandLine._option._dryRun))
        {
            std::printf("写入 HTML 优化报告失败: %s\n",commandLine._report.string().c_str());
            result  =   5;
        }
        else
        {
            std::printf("优化报告: %s\n",commandLine._report.string().c_str());
        }
    }

    /// 释放对象必须早于设备销毁:材质/纹理持有渲染资源
    objects.clear();
    return  result;
}
