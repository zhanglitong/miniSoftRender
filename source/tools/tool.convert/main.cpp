#include    <algorithm>
#include    <cctype>
#include    <chrono>
#include    <cstdio>
#include    <filesystem>
#include    <fstream>
#include    <set>
#include    <string>
#include    <vector>

#ifdef  _WIN32
    #include    <windows.h>
#endif

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/FEDateTime.hpp"
#include    "../../../inc/FEEncoding.hpp"
#include    "../../../inc/FEFileFormatHelper.hpp"
#include    "../../../inc/FEFileFormatRegistry.hpp"
#include    "../../../inc/graphic/FEScene.h"
#include    "../../../inc/node/FENode.hpp"
#include    "../../../inc/fileFormat/model/step/FEFormatSTEPWriter.hpp"
#include    "../../../inc/FECmdLine.hpp"

/// 材质/纹理对象在构造时需要渲染设备,注册 Vulkan 后端供无头场景使用
USING_PLUGIN(rs_vulkan);

namespace
{
    namespace   fs  =   std::filesystem;

    using   FE::String;
    using   FE::Strings;

    /// <summary>
    /// 转换统计:对象树规模与共享资源数量,写入 HTML 转换报告
    /// </summary>
    struct  ConvertStats
    {
        /// <summary>
        /// 入口(根)对象数量
        /// </summary>
        size_t  _roots              =   0;
        /// <summary>
        /// 节点总数(含子孙节点)
        /// </summary>
        size_t  _nodes              =   0;
        /// <summary>
        /// 挂接网格的节点引用次数
        /// </summary>
        size_t  _meshRefs           =   0;
        /// <summary>
        /// 挂接材质的节点引用次数
        /// </summary>
        size_t  _materialRefs       =   0;
        /// <summary>
        /// 去重后的网格数量
        /// </summary>
        size_t  _uniqueMeshes       =   0;
        /// <summary>
        /// 去重后的材质数量
        /// </summary>
        size_t  _uniqueMaterials    =   0;
    };

    /// <summary>
    /// 命令行参数
    /// </summary>
    struct  CommandLine
    {
        /// <summary>
        /// 输入文件路径
        /// </summary>
        fs::path    _input;
        /// <summary>
        /// 输出文件路径,为空时按输入同名生成
        /// </summary>
        fs::path    _output;
        /// <summary>
        /// HTML 转换报告路径,默认为 &lt;output&gt;.report.html
        /// </summary>
        fs::path    _report;
        /// <summary>
        /// 显式指定的输出格式扩展名
        /// </summary>
        String      _format;
        /// <summary>
        /// 只导出该名称的节点及其子孙节点,为空表示导出全部
        /// </summary>
        String      _node;
        /// <summary>
        /// 是否强制面片输出(STEP 输出时把回转/拉伸体也写成面片,换取外部 CAD 都能读)
        /// </summary>
        bool        _faceted        =   false;
        /// <summary>
        /// 是否只列出系统注册格式
        /// </summary>
        bool        _listFormats    =   false;
        /// <summary>
        /// 是否显示帮助
        /// </summary>
        bool        _help           =   false;
    };

    /// <summary>
    /// 无头场景守卫:析构时先释放场景再销毁上下文,
    /// 保证设备在 DLL 卸载前销毁,避免验证层在静态析构阶段中止进程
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

    /// <summary>
    /// 转换报告内容
    /// </summary>
    struct  ReportInfo
    {
        /// <summary>
        /// 结果状态:success / failed
        /// </summary>
        String      _status     =   "success";
        /// <summary>
        /// 结果说明
        /// </summary>
        String      _message;
        /// <summary>
        /// 进程退出码
        /// </summary>
        int         _code       =   0;
        /// <summary>
        /// 开始时间(本地时间)
        /// </summary>
        String      _startTime;
        /// <summary>
        /// 结束时间(本地时间)
        /// </summary>
        String      _endTime;
        /// <summary>
        /// 耗时(毫秒)
        /// </summary>
        double      _elapsedMs  =   0.0;
        /// <summary>
        /// 输入文件字节数
        /// </summary>
        FE::uint64  _inputBytes =   0;
        /// <summary>
        /// 输出文件字节数
        /// </summary>
        FE::uint64  _outputBytes=   0;
        /// <summary>
        /// 对象统计
        /// </summary>
        ConvertStats    _stats;
    };

    /// <summary>
    /// 打印帮助;可用格式全部来自系统注册表,不在工具里写死
    /// </summary>
    /// <param name="formats">系统格式注册表</param>
    void    printUsage(FE::FEFileFormatRegistry& formats)
    {
        std::printf(
            "tool.convert - 通用模型/场景格式转换工具\n"
            "\n"
            "用法:\n"
            "  tool.convert <input> [-o <output>] [-f <format>] [--report <file>]\n"
            "\n"
            "参数:\n"
            "  <input>                 输入文件,格式按系统注册表由扩展名自动识别\n"
            "  -o, --output <file>     输出文件;未指定时按输入同名生成\n"
            "  -f, --format <ext>      指定输出格式(扩展名);未指定时取输出文件扩展名,\n"
            "                          再未指定时使用系统默认工程格式\n"
            "  -n, --node <name>       只导出该名称的节点及其子孙节点(可带或不带前导 '/')\n"
            "      --faceted           STEP 输出时强制面片:回转/拉伸体也按三角面片写成开放壳,\n"
            "                          外部 CAD/在线查看器才能看到全部实体\n"
            "      --report <file>     指定 HTML 转换报告路径,默认 <output>.report.html\n"
            "  -l, --list-formats      列出系统已注册的输入/输出格式后退出\n"
            "  -h, --help              显示帮助\n"
            "\n"
            "输入格式: %s\n"
            "输出格式: %s\n",
            formats.readerExtensionsText().c_str(),
            formats.writerExtensionsText().c_str());
    }

    /// <summary>
    /// 在节点树中按名称查找节点,名称可带或不带前导 '/',也接受路径以 "/关键字" 结尾
    /// </summary>
    /// <param name="node">当前节点</param>
    /// <param name="key">节点名称关键字</param>
    /// <returns>命中的节点,未命中返回空</returns>
    FE::Node    findNode(FE::Node node,const String& key)
    {
        if (node == nullptr)
            return  nullptr;
        const   char*   name    =   node->name();
        if (name != nullptr)
        {
            const   String  text(name);
            const   String  tail    =   "/" + key;
            if (text == key || text == tail)
                return  node;
            if (text.size() > tail.size() && text.compare(text.size() - tail.size(),tail.size(),tail) == 0)
                return  node;
        }
        for (auto& var : node->children())
        {
            FE::Node    hit =   findNode(var,key);
            if (hit != nullptr)
                return  hit;
        }
        return  nullptr;
    }

    /// <summary>
    /// 扩展名归一化:去掉空白,补 '.' 前缀,统一小写
    /// </summary>
    /// <param name="ext">原始扩展名</param>
    /// <returns>归一化后的扩展名</returns>
    String  normalizeExt(const String& ext)
    {
        String  result;
        for (char ch : ext)
        {
            const   unsigned char   value   =   (unsigned char)ch;
            if (!std::isspace(value))
                result.push_back((char)std::tolower(value));
        }
        if (!result.empty() && result.front() != '.')
            result.insert(result.begin(),'.');
        return  result;
    }

    /// <summary>
    /// 格式资源类型的可读名称
    /// </summary>
    /// <param name="type">FEFileFormat::Type</param>
    /// <returns>类型名称</returns>
    const   char*   typeName(FE::FEFileFormat::Type type)
    {
        switch (type)
        {
        case FE::FEFileFormat::DT_Model:        return "Model";
        case FE::FEFileFormat::DT_PointCloud:   return "PointCloud";
        case FE::FEFileFormat::DT_Image:        return "Image";
        case FE::FEFileFormat::DT_Buffer:       return "Buffer";
        case FE::FEFileFormat::DT_Feature:      return "Feature";
        case FE::FEFileFormat::DT_Attribute:    return "Attribute";
        case FE::FEFileFormat::DT_Database:     return "Database";
        default:                                return "Unknown";
        }
    }

    /// <summary>
    /// 列出系统注册表当前可用的输入/输出格式
    /// </summary>
    /// <param name="formats">系统格式注册表</param>
    void    listFormats(FE::FEFileFormatRegistry& formats)
    {
        std::printf("输入格式(读取器):\n");
        for (const auto& item : formats.readerFormats().data())
        {
            const   FE::FEFileFormat&   fmt =   item.second;
            std::printf("  %-8s %-10s %s\n",fmt.ext(),typeName(fmt._type),fmt.desc());
        }
        std::printf("\n输出格式(写入器):\n");
        for (const auto& item : formats.writerFormats().data())
        {
            const   FE::FEFileFormat&   fmt =   item.second;
            std::printf("  %-8s %-10s %s\n",fmt.ext(),typeName(fmt._type),fmt.desc());
        }
    }

    /// <summary>
    /// 选择默认输出格式:只在同类型的写入器中挑选,
    /// 优先取同时具备同类型读取器的格式(保证结果能再次读回),否则取首个同类型写入器
    /// </summary>
    /// <param name="formats">系统格式注册表</param>
    /// <param name="ext">输出:选中的扩展名</param>
    /// <param name="type">输入格式的资源类型</param>
    /// <returns>选中的写入器格式,没有同类型写入器时返回 nullptr</returns>
    const   FE::FEFileFormat*   pickDefaultWriterFormat(FE::FEFileFormatRegistry& formats,String& ext,FE::FEFileFormat::Type type)
    {
        const   FE::FEFileFormat*   firstWriter =   nullptr;
        for (const auto& item : formats.writerFormats().data())
        {
            const   FE::FEFileFormat&   fmt =   item.second;
            if (fmt._type != type)
                continue;
            if (firstWriter == nullptr)
                firstWriter =   &fmt;
            /// 默认格式应同时具备同类型读取器,保证转换结果能被再次读回
            const   FE::FEFileFormat*   readerFmt   =   formats.reader(fmt.ext());
            if (readerFmt != nullptr && readerFmt->_type == type)
            {
                ext =   fmt.ext();
                return  &fmt;
            }
        }
        if (firstWriter != nullptr)
            ext =   firstWriter->ext();
        return  firstWriter;
    }

    /// <summary>
    /// 读取文件字节数,失败返回 0
    /// </summary>
    /// <param name="path">文件路径</param>
    /// <returns>文件字节数</returns>
    FE::uint64  fileSize(const fs::path& path)
    {
        std::error_code code;
        const   auto    size    =   fs::file_size(path,code);
        return  code ? 0 : FE::uint64(size);
    }

    /// <summary>
    /// 递归统计节点树
    /// </summary>
    /// <param name="node">当前节点</param>
    /// <param name="stats">统计结果</param>
    /// <param name="meshes">去重网格集合</param>
    /// <param name="materials">去重材质集合</param>
    void    countNode(const FE::FENode* node,ConvertStats& stats,
                      std::set<const void*>& meshes,std::set<const void*>& materials)
    {
        if (node == nullptr)
            return;
        ++  stats._nodes;
        const   auto    mesh    =   node->mesh();
        if (mesh != nullptr)
        {
            ++  stats._meshRefs;
            meshes.insert(mesh.get());
        }
        const   auto    material    =   node->material();
        if (material != nullptr)
        {
            ++  stats._materialRefs;
            materials.insert(material.get());
        }
        for (const auto& child : node->children())
        {
            auto*   childNode   =   child ? child->cast<FE::FENode>() : nullptr;
            if (childNode != nullptr)
                countNode(childNode,stats,meshes,materials);
        }
    }

    /// <summary>
    /// 统计入口对象及其包含的节点树
    /// </summary>
    /// <param name="objects">入口对象列表</param>
    /// <returns>对象统计结果</returns>
    ConvertStats    collectStats(const FE::Objects& objects)
    {
        ConvertStats            stats;
        std::set<const void*>   meshes;
        std::set<const void*>   materials;
        stats._roots    =   objects.size();
        for (const auto& object : objects)
        {
            auto*   node    =   object ? object->cast<FE::FENode>() : nullptr;
            if (node != nullptr)
                countNode(node,stats,meshes,materials);
        }
        stats._uniqueMeshes     =   meshes.size();
        stats._uniqueMaterials  =   materials.size();
        return  stats;
    }

    /// <summary>
    /// HTML 文本转义
    /// </summary>
    /// <param name="text">原始文本</param>
    /// <returns>转义后的文本</returns>
    String  htmlEscape(const String& text)
    {
        String  result;
        result.reserve(text.size());
        for (char ch : text)
        {
            switch (ch)
            {
            case '&':   result += "&amp;";  break;
            case '<':   result += "&lt;";   break;
            case '>':   result += "&gt;";   break;
            case '"':   result += "&quot;"; break;
            case '\'':  result += "&apos;"; break;
            default:    result.push_back(ch); break;
            }
        }
        return  result;
    }

    /// <summary>
    /// 把本地窄编码(GBK)路径转换为 UTF-8:控制台与 HTML 报告都按 UTF-8 输出
    /// </summary>
    /// <param name="text">原始路径文本</param>
    /// <returns>UTF-8 文本</returns>
    String  utf8Text(const String& text)
    {
        #if defined(_WIN32)
        {
            const   String  converted   =   FE::FEEncoding::gbkToUTF8(text);
            if (!converted.empty() || text.empty())
                return  converted;
        }
        #endif
        return  text;
    }

    /// <summary>
    /// 把本地窄编码路径转换为 UTF-8 并做 HTML 转义
    /// </summary>
    /// <param name="text">原始路径文本</param>
    /// <returns>可写入 UTF-8 HTML 的文本</returns>
    String  htmlText(const String& text)
    {
        return  htmlEscape(utf8Text(text));
    }

    /// <summary>
    /// 写 HTML 转换报告
    /// </summary>
    /// <param name="path">报告路径</param>
    /// <param name="cmd">命令行参数</param>
    /// <param name="readerFmt">输入格式</param>
    /// <param name="writerFmt">输出格式</param>
    /// <param name="defaultTarget">是否使用了默认输出格式</param>
    /// <param name="info">报告内容</param>
    /// <param name="formats">系统格式注册表</param>
    /// <returns>true 表示报告写入成功</returns>
    bool    writeReport(const fs::path& path,const CommandLine& cmd,
                        const FE::FEFileFormat& readerFmt,const FE::FEFileFormat& writerFmt,
                        bool defaultTarget,const ReportInfo& info,FE::FEFileFormatRegistry& formats)
    {
        std::ofstream   stream(path.string().c_str(),std::ios::binary | std::ios::trunc);
        if (!stream.is_open())
            return  false;

        char    elapsed[32] =   {0};
        std::snprintf(elapsed,sizeof(elapsed),"%.3f",info._elapsedMs);

        const   bool    success =   (info._status == "success");
        stream  << "<!DOCTYPE html>\n"
                << "<html lang=\"zh-CN\">\n"
                << "<head>\n"
                << "<meta charset=\"UTF-8\">\n"
                << "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">\n"
                << "<title>tool.convert 转换报告</title>\n"
                << "<style>\n"
                << ":root{--ink:#1c2422;--muted:#5b6663;--rule:#d9ddd4;--bg:#fbfbf9;--bg2:#f1f3ee;--accent:#0f6e5c;--fail:#a33b2a}\n"
                << "*{box-sizing:border-box}\n"
                << "body{margin:0;background:var(--bg);color:var(--ink);font-family:'Microsoft YaHei',system-ui,sans-serif;line-height:1.7}\n"
                << "main{max-width:860px;margin:0 auto;padding:48px 24px 64px}\n"
                << ".eyebrow{font-size:.72rem;letter-spacing:.14em;text-transform:uppercase;color:var(--accent);font-weight:700}\n"
                << "h1{font-size:1.9rem;margin:6px 0 14px}\n"
                << "h2{font-size:1.05rem;margin:0 0 10px;padding-left:10px;border-left:4px solid var(--accent)}\n"
                << ".badge{display:inline-block;font-size:.82rem;font-weight:700;padding:3px 12px;border-radius:999px}\n"
                << ".badge.ok{background:rgba(15,110,92,.12);color:var(--accent)}\n"
                << ".badge.fail{background:rgba(163,59,42,.12);color:var(--fail)}\n"
                << ".msg{margin:12px 0 6px;font-size:1rem}\n"
                << ".meta{color:var(--muted);font-size:.85rem;margin:0}\n"
                << "section{background:#fff;border:1px solid var(--rule);border-radius:8px;padding:18px 20px;margin:18px 0}\n"
                << "table{width:100%;border-collapse:collapse;font-size:.9rem}\n"
                << "th,td{text-align:left;padding:7px 8px;border-bottom:1px solid var(--rule);vertical-align:top}\n"
                << "th{width:150px;color:var(--muted);font-weight:600}\n"
                << "tr:last-child th,tr:last-child td{border-bottom:none}\n"
                << "code{font-family:Consolas,monospace;font-size:.88em;background:var(--bg2);padding:1px 6px;border-radius:4px;word-break:break-all}\n"
                << "footer{color:var(--muted);font-size:.78rem;margin-top:28px;text-align:center}\n"
                << "</style>\n"
                << "</head>\n<body>\n<main>\n"
                << "<div class=\"eyebrow\">Conversion Report</div>\n"
                << "<h1>tool.convert 转换报告</h1>\n"
                << "<span class=\"badge " << (success ? "ok" : "fail") << "\">"
                << (success ? "转换成功" : "转换失败") << "</span>\n"
                << "<p class=\"msg\">" << htmlEscape(info._message) << "</p>\n"
                << "<p class=\"meta\">开始 " << htmlText(info._startTime)
                << " · 结束 " << htmlText(info._endTime)
                << " · 耗时 " << elapsed << " ms</p>\n"
                << "<section>\n<h2>转换</h2>\n<table>\n"
                << "<tr><th>源格式</th><td><code>" << htmlEscape(readerFmt.ext()) << "</code> "
                << htmlEscape(readerFmt.desc()) << "</td></tr>\n"
                << "<tr><th>目标格式</th><td><code>" << htmlEscape(writerFmt.ext()) << "</code> "
                << htmlEscape(writerFmt.desc()) << (defaultTarget ? " (默认格式)" : "") << "</td></tr>\n"
                << "<tr><th>资源类型</th><td>" << htmlEscape(typeName(readerFmt._type)) << "</td></tr>\n"
                << "<tr><th>结果</th><td>" << htmlEscape(info._status) << " (code " << info._code << ")</td></tr>\n"
                << "</table>\n</section>\n"
                << "<section>\n<h2>源文件</h2>\n<table>\n"
                << "<tr><th>路径</th><td><code>" << htmlText(cmd._input.string()) << "</code></td></tr>\n"
                << "<tr><th>扩展名</th><td>" << htmlEscape(normalizeExt(cmd._input.extension().string())) << "</td></tr>\n"
                << "<tr><th>格式</th><td>" << htmlEscape(readerFmt.desc()) << "</td></tr>\n"
                << "<tr><th>字节数</th><td>" << (unsigned long long)info._inputBytes << "</td></tr>\n"
                << "</table>\n</section>\n"
                << "<section>\n<h2>目标文件</h2>\n<table>\n"
                << "<tr><th>路径</th><td><code>" << htmlText(cmd._output.string()) << "</code></td></tr>\n"
                << "<tr><th>扩展名</th><td>" << htmlEscape(normalizeExt(cmd._output.extension().string())) << "</td></tr>\n"
                << "<tr><th>格式</th><td>" << htmlEscape(writerFmt.desc()) << "</td></tr>\n"
                << "<tr><th>字节数</th><td>" << (unsigned long long)info._outputBytes << "</td></tr>\n"
                << "</table>\n</section>\n"
                << "<section>\n<h2>对象统计</h2>\n<table>\n"
                << "<tr><th>入口对象</th><td>" << info._stats._roots << "</td></tr>\n"
                << "<tr><th>节点总数</th><td>" << info._stats._nodes << "</td></tr>\n"
                << "<tr><th>网格引用 / 去重</th><td>" << info._stats._meshRefs << " / " << info._stats._uniqueMeshes << "</td></tr>\n"
                << "<tr><th>材质引用 / 去重</th><td>" << info._stats._materialRefs << " / " << info._stats._uniqueMaterials << "</td></tr>\n"
                << "</table>\n</section>\n"
                << "<section>\n<h2>系统注册格式</h2>\n<table>\n"
                << "<tr><th>输入</th><td><code>" << htmlEscape(formats.readerExtensionsText()) << "</code></td></tr>\n"
                << "<tr><th>输出</th><td><code>" << htmlEscape(formats.writerExtensionsText()) << "</code></td></tr>\n"
                << "</table>\n</section>\n"
                << "<footer>tool.convert 1.0.0.0 · 生成于 " << htmlText(info._endTime) << "</footer>\n"
                << "</main>\n</body>\n</html>\n";
        stream.flush();
        const   bool    ok  =   stream.good();
        stream.close();
        return  ok;
    }
}

int     main(int argc,char** argv)
{
#ifdef  _WIN32
    /// 源码与字面量都是 UTF-8,控制台默认代码页(中文系统 GBK)会显示成乱码,
    /// 启动时统一切到 UTF-8 输出
    SetConsoleOutputCP(CP_UTF8);
#endif

    /// 错误可能发生在任意阶段,关闭缓冲保证崩溃前已打印的进度不丢失
    std::setvbuf(stdout,nullptr,_IONBF,0);

    FE::FEContext&  ctx =   FE::FEContext::instance();
    FE::FEFileFormatRegistry    formats(ctx);

    /// ---- 命令行解析:复用 inc/FECmdLine.hpp ----
    CMDLine::Parser parser;
    parser.add("help",          'h',"显示帮助");
    parser.add("list-formats",  'l',"列出系统已注册的输入/输出格式后退出");
    parser.add("output",        'o',"输出文件路径;未指定时按输入同名生成",false,CMDLine::String(""));
    parser.add("format",        'f',"指定输出格式(扩展名)",false,CMDLine::String(""));
    parser.add("node",          'n',"只导出该名称的节点及其子孙节点",false,CMDLine::String(""));
    parser.add("faceted",       0, "STEP 输出时强制面片(回转/拉伸体也写成面片)");
    parser.add("report",         0, "HTML 转换报告路径,默认 <output>.report.html",false,CMDLine::String(""));
    if (!parser.parse(argc,argv))
    {
        std::printf("参数错误: %s\n",parser.error().c_str());
        printUsage(formats);
        return  1;
    }

    CommandLine commandLine;
    commandLine._help           =   parser.exist("help");
    commandLine._listFormats    =   parser.exist("list-formats");
    commandLine._format         =   parser.get<CMDLine::String>("format");
    commandLine._node           =   parser.get<CMDLine::String>("node");
    commandLine._faceted        =   parser.exist("faceted");
    commandLine._report         =   parser.get<CMDLine::String>("report");
    if (parser.exist("output"))
        commandLine._output     =   parser.get<CMDLine::String>("output");
    const   auto&   rest        =   parser.rest();
    if (rest.size() > 1)
    {
        std::printf("只能指定一个输入文件,多余参数: %s\n",rest[1].c_str());
        printUsage(formats);
        return  1;
    }
    if (!rest.empty())
        commandLine._input      =   rest[0];

    if (commandLine._help)
    {
        printUsage(formats);
        return  0;
    }
    if (commandLine._listFormats)
    {
        listFormats(formats);
        return  0;
    }
    if (commandLine._input.empty())
    {
        printUsage(formats);
        return  1;
    }

    FE::FEDateTime  startTime;
    const   auto    startClock  =   std::chrono::steady_clock::now();

    /// ---- 输入格式:由系统注册表按扩展名动态获取 ----
    const   String  inputExt    =   normalizeExt(commandLine._input.extension().string());
    const   FE::FEFileFormat*   readerFmt   =   formats.reader(inputExt);
    if (readerFmt == nullptr)
    {
        std::printf("不支持的输入格式: %s\n可用输入格式: %s\n",
                    utf8Text(commandLine._input.string()).c_str(),
                    formats.readerExtensionsText().c_str());
        return  3;
    }
    if (!fs::is_regular_file(commandLine._input))
    {
        std::printf("输入文件不存在: %s\n",utf8Text(commandLine._input.string()).c_str());
        return  2;
    }
    const   FE::uint64  inputBytes  =   fileSize(commandLine._input);
    if (inputBytes == 0)
    {
        std::printf("输入文件为空或无法读取: %s\n",utf8Text(commandLine._input.string()).c_str());
        return  2;
    }

    /// ---- 输出格式:显式格式 > 输出文件扩展名 > 系统默认工程格式 ----
    String                      targetExt;
    const   FE::FEFileFormat*   writerFmt       =   nullptr;
    bool                        defaultTarget   =   false;
    if (!commandLine._format.empty() ||
        (!commandLine._output.empty() && !commandLine._output.extension().empty()))
    {
        targetExt   =   !commandLine._format.empty()
                    ?   normalizeExt(commandLine._format)
                    :   normalizeExt(commandLine._output.extension().string());
        writerFmt   =   formats.writer(targetExt);
        if (writerFmt == nullptr)
        {
            std::printf("不支持的输出格式: %s\n可用输出格式: %s\n",
                        targetExt.c_str(),formats.writerExtensionsText().c_str());
            return  5;
        }
        /// 只有同一种资源类型之间才允许转换
        if (writerFmt->_type != readerFmt->_type)
        {
            std::printf("不支持转换: 输入 %s 的资源类型(%s) 与输出 %s 的资源类型(%s) 不一致\n",
                        readerFmt->ext(),typeName(readerFmt->_type),
                        writerFmt->ext(),typeName(writerFmt->_type));
            return  5;
        }
    }
    else
    {
        writerFmt   =   pickDefaultWriterFormat(formats,targetExt,readerFmt->_type);
        if (writerFmt == nullptr)
        {
            std::printf("系统没有注册与输入资源类型(%s)匹配的输出格式\n",
                        typeName(readerFmt->_type));
            return  5;
        }
        defaultTarget   =   true;
    }

    /// ---- 生成输出路径:未指定时与输入同目录同名,只替换扩展名 ----
    if (commandLine._output.empty())
    {
        commandLine._output =   commandLine._input;
        commandLine._output.replace_extension(targetExt);
    }
    else if (commandLine._output.extension().empty())
    {
        commandLine._output.replace_extension(targetExt);
    }
    else if (!commandLine._format.empty())
    {
        const   String  outputExt   =   normalizeExt(commandLine._output.extension().string());
        if (outputExt != targetExt)
        {
            std::printf("提示: 输出文件扩展名 %s 与指定格式 %s 不一致,按指定格式写入\n",
                        outputExt.c_str(),targetExt.c_str());
        }
    }

    std::error_code code;
    const   fs::path    outputParent    =   commandLine._output.parent_path();
    if (!outputParent.empty())
        fs::create_directories(outputParent,code);

    const   fs::path    reportPath  =   commandLine._report.empty()
                                    ?   fs::path(commandLine._output.string() + ".report.html")
                                    :   commandLine._report;

    /// 报告在读取/写入失败时也会生成,便于排查
    auto    emitReport  =   [&](const char* status,int exitCode,const String& message,const ConvertStats& stats)
    {
        ReportInfo  info;
        info._status        =   status;
        info._code          =   exitCode;
        info._message       =   message;
        info._inputBytes    =   inputBytes;
        info._outputBytes   =   fileSize(commandLine._output);
        info._stats         =   stats;
        char    buffer[128] =   {0};
        info._startTime     =   startTime.toDateTimeString(buffer);
        FE::FEDateTime  endTime;
        info._endTime       =   endTime.toDateTimeString(buffer);
        info._elapsedMs     =   std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now() - startClock).count();

        const   fs::path    parent  =   reportPath.parent_path();
        if (!parent.empty())
            fs::create_directories(parent,code);
        if (!writeReport(reportPath,commandLine,*readerFmt,*writerFmt,defaultTarget,info,formats))
            std::printf("警告: 无法写入转换报告: %s\n",utf8Text(reportPath.string()).c_str());
    };

    /// ---- 材质/纹理创建需要渲染设备:用无头场景初始化,不创建窗口 ----
    {
        const   fs::path    exeDir  =   fs::absolute(fs::path(argv[0])).parent_path();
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
        std::printf("初始化无头渲染设备失败: 转换需要可用的图形设备以创建材质/纹理资源\n");
        return  8;
    }

    /// ---- 读取:读取器实例由注册表反射创建 ----
    auto    reader  =   FE::FEFileFormatHelper::queryReader(ctx,*readerFmt);
    if (reader == nullptr)
    {
        std::printf("无法创建输入格式读取器: %s\n",readerFmt->ext());
        emitReport("failed",4,"无法创建输入格式读取器",ConvertStats());
        return  4;
    }
    std::printf("读取: %s (%s)\n",utf8Text(commandLine._input.string()).c_str(),readerFmt->desc());
    FE::Objects objects =   reader->readFiles({commandLine._input.string()});
    if (objects.empty())
    {
        std::printf("输入文件没有可转换的入口对象: %s\n",utf8Text(commandLine._input.string()).c_str());
        emitReport("failed",4,"输入文件没有可转换的入口对象",ConvertStats());
        return  4;
    }
    /// ---- 节点过滤: 只保留指定名称的节点及其子孙节点 ----
    if (!commandLine._node.empty())
    {
        FE::Node    found;
        for (auto& var : objects)
        {
            auto    node    =   var->cast<FE::FENode>();
            if (node == nullptr)
                continue;
            found   =   findNode(node,commandLine._node);
            if (found != nullptr)
                break;
        }
        if (found == nullptr)
        {
            std::printf("未找到节点: %s\n",commandLine._node.c_str());
            emitReport("failed",4,"未找到指定节点",ConvertStats());
            return  4;
        }
        std::printf("过滤节点: %s\n",found->name() != nullptr ? found->name() : "");
        /// 先把命中节点放进新数组,再替换原数组:保证旧根释放前该节点已被引用
        FE::Objects     filtered;
        filtered.push_back(found.get());
        objects =   filtered;
    }
    const   ConvertStats    stats   =   collectStats(objects);

    /// ---- 写入:写入器实例由注册表反射创建 ----
    auto    writer  =   FE::FEFileFormatHelper::queryWriter(ctx,*writerFmt);
    if (writer == nullptr)
    {
        std::printf("无法创建输出格式写入器: %s\n",writerFmt->ext());
        emitReport("failed",6,"无法创建输出格式写入器",stats);
        return  6;
    }
    std::printf("写入: %s (%s)\n",utf8Text(commandLine._output.string()).c_str(),writerFmt->desc());
    /// --faceted:STEP 写入器强制面片输出,让回转/拉伸体也能被外部 CAD 读到
    auto    stepWriter  =   writer->cast<FE::FEFormatSTEPWriter>();
    if (commandLine._faceted && stepWriter != nullptr)
    {
        stepWriter->_facetedOnly    =   true;
        std::printf("强制面片: 已开启\n");
    }
    const   bool    writeOk =   writer->writeFile(objects,commandLine._output.string());
    if (!writeOk)
    {
        std::printf("写入输出文件失败: %s\n",utf8Text(commandLine._output.string()).c_str());
        emitReport("failed",6,"写入输出文件失败",stats);
        return  6;
    }

    emitReport("success",0,"转换成功",stats);

    const   FE::uint64  outputBytes =   fileSize(commandLine._output);
    std::printf("\n===== 转换完成 =====\n");
    std::printf("输入: %s (%s, %llu 字节)\n",
                utf8Text(commandLine._input.string()).c_str(),readerFmt->desc(),
                (unsigned long long)inputBytes);
    std::printf("输出: %s (%s, %llu 字节)\n",
                utf8Text(commandLine._output.string()).c_str(),writerFmt->desc(),
                (unsigned long long)outputBytes);
    std::printf("节点: %zu  网格引用: %zu  唯一网格: %zu  材质引用: %zu  唯一材质: %zu\n",
                stats._nodes,stats._meshRefs,stats._uniqueMeshes,
                stats._materialRefs,stats._uniqueMaterials);
    std::printf("报告: %s\n",utf8Text(reportPath.string()).c_str());
    return  0;
}
