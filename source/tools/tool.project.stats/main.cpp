#include    <algorithm>
#include    <cctype>
#include    <cstdio>
#include    <filesystem>
#include    <string>
#include    <vector>

#ifdef  _WIN32
    #include    <windows.h>
#endif

#include    "../../../inc/FEContext.hpp"
#include    "../../../inc/FECmdLine.hpp"
#include    "../../../inc/graphic/FEScene.h"

#include    "FepjStatsParser.h"
#include    "HtmlStatsWriter.h"

/// 材质/纹理对象在构造时需要渲染设备,注册 Vulkan 后端供无头场景使用
USING_PLUGIN(rs_vulkan);

namespace
{
    namespace   fs  =   std::filesystem;

    using   STATS::Text;

    /// <summary>
    /// 文件夹内待统计的工程文件路径列表
    /// </summary>
    using   FilePaths   =   std::vector<fs::path>;

    /// <summary>
    /// 命令行参数
    /// </summary>
    struct  CommandLine
    {
        /// <summary>
        /// 输入文件或文件夹
        /// </summary>
        fs::path    _input;
        /// <summary>
        /// 输出 HTML 报告路径
        /// </summary>
        fs::path    _output;
        /// <summary>
        /// 是否显示帮助
        /// </summary>
        bool        _help       =   false;
        /// <summary>
        /// 输出路径是否由用户指定
        /// </summary>
        bool        _outputSet  =   false;
    };

    /// <summary>
    /// 无头场景守卫:析构时先释放场景再销毁上下文,
    /// 保证设备在 DLL 卸载前销毁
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
    /// 打印帮助
    /// </summary>
    /// <param name="parser">命令行解析器</param>
    void    printUsage(const CMDLine::Parser& parser)
    {
        std::printf("%s\n", parser.usage().c_str());
        std::printf("\n示例:\n");
        std::printf("  tool.project.stats -i scene.fepj\n");
        std::printf("  tool.project.stats -i scene.fepj -o report.html\n");
        std::printf("  tool.project.stats -i ./assets -o assets.stats.html\n");
    }

    /// <summary>
    /// 命令行解析状态
    /// </summary>
    enum    ParseState
    {
        /// <summary>
        /// 解析成功,继续执行
        /// </summary>
        PS_RUN,
        /// <summary>
        /// 已显示帮助,正常退出
        /// </summary>
        PS_EXIT_OK,
        /// <summary>
        /// 参数错误,异常退出
        /// </summary>
        PS_EXIT_ERROR,
    };

    /// <summary>
    /// 解析命令行
    /// </summary>
    /// <param name="argc">参数个数</param>
    /// <param name="argv">参数数组</param>
    /// <param name="commandLine">输出参数</param>
    /// <param name="parser">命令行解析器</param>
    /// <returns>解析状态</returns>
    ParseState  parseCommandLine(int argc,char* argv[],CommandLine& commandLine,CMDLine::Parser& parser)
    {
        parser.set_program_name("tool.project.stats");
        parser.add("input",     'i', "输入 .fepj 文件或包含 .fepj 的文件夹", false, CMDLine::String());
        parser.add("output",    'o', "输出 HTML 报告路径(默认与输入同名加 .stats.html)", false, CMDLine::String());
        parser.add("help",      'h', "显示帮助");
        parser.footer("统计 fepj 工程的节点、网格、几何体、材质、纹理、动画与运行时资源占用");
        if (!parser.parse(argc, argv))
        {
            std::printf("参数错误: %s\n\n", parser.error().c_str());
            printUsage(parser);
            return  PS_EXIT_ERROR;
        }
        commandLine._help   =   parser.exist("help");
        if (commandLine._help)
        {
            printUsage(parser);
            return  PS_EXIT_OK;
        }
        commandLine._input  =   fs::path(parser.get<CMDLine::String>("input"));
        if (!parser.get<CMDLine::String>("output").empty())
        {
            commandLine._output     =   fs::path(parser.get<CMDLine::String>("output"));
            commandLine._outputSet  =   true;
        }
        if (commandLine._input.empty())
        {
            std::printf("缺少输入文件或文件夹\n\n");
            printUsage(parser);
            return  PS_EXIT_ERROR;
        }
        return  PS_RUN;
    }

    /// <summary>
    /// 判断扩展名是否为 fepj(不区分大小写)
    /// </summary>
    /// <param name="path">文件路径</param>
    /// <returns>true 表示是 fepj 文件</returns>
    bool    isFepjFile(const fs::path& path)
    {
        std::string ext =   path.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch)
        {
            return  char(std::tolower(ch));
        });
        return  ext == ".fepj";
    }

    /// <summary>
    /// 打印面数区间分布与异常几何体明细
    /// </summary>
    /// <param name="result">统计结果</param>
    void    printMeshQuality(const STATS::ProjectStatsResult& result)
    {
        if (!result._faceRanges.empty())
        {
            std::printf("  面数区间(非参数化/参数化):");
            for (auto& range : result._faceRanges)
            {
                std::printf(" %s=%s/%s;",
                            range._label.c_str(),
                            STATS::formatNumber(range._nonParametric).c_str(),
                            STATS::formatNumber(range._parametric).c_str());
            }
            std::printf("\n");
        }
        if (result._largeMeshes.empty())
            return;

        std::printf("  异常几何体(非参数化,面数或顶点数 > %s): %s 个\n",
                    STATS::formatNumber(STATS::kLargeMeshThreshold).c_str(),
                    STATS::formatNumber(result._largeMeshes.size()).c_str());
        for (auto& mesh : result._largeMeshes)
        {
            std::printf("    网格 %s | 面 %s | 顶点 %s | 引用节点 %s\n",
                        mesh._name.c_str(),
                        STATS::formatNumber(mesh._faces).c_str(),
                        STATS::formatNumber(mesh._vertices).c_str(),
                        STATS::formatNumber(mesh._nodePaths.size()).c_str());
            for (auto& path : mesh._nodePaths)
                std::printf("      %s\n", path.c_str());
        }
    }

    /// <summary>
    /// 打印单个文件的控制台摘要
    /// </summary>
    /// <param name="result">统计结果</param>
    void    printSummary(const STATS::ProjectStatsResult& result)
    {
        const   STATS::AnimationSummary&    animation   =   result._animation;
        const   double  duration    =   animation._end - animation._start;

        std::printf("文件: %s\n", result._filePath.c_str());
        if (!result._ok)
        {
            std::printf("  解析失败: %s\n", result._error.c_str());
            return;
        }
        std::printf("  大小: %s | 版本: %s | 解析: %s\n",
                    STATS::formatBytes(result._fileSize).c_str(),
                    result._fileVersion.c_str(),
                    STATS::formatSeconds(result._parseSeconds).c_str());
        std::printf("  节点: %s | 网格: %s | 几何体: %s (参数化 %s) | 材质: %s\n",
                    STATS::formatNumber(result._nodeCount).c_str(),
                    STATS::formatNumber(result._meshCount).c_str(),
                    STATS::formatNumber(result.geometryCount()).c_str(),
                    STATS::formatNumber(result._parametricCount).c_str(),
                    STATS::formatNumber(result._materialCount).c_str());
        std::printf("  顶点: %s | 三角面: %s | 纹理: %s\n",
                    STATS::formatNumber(result._vertexCount).c_str(),
                    STATS::formatNumber(result._faceCount).c_str(),
                    STATS::formatNumber(result.textureCount()).c_str());
        printMeshQuality(result);
        std::printf("  动画: %s (剪辑 %s / 节点 %s) | 轨道: %s | 关键帧: %s | 时长: %s\n",
                    STATS::formatNumber(animation._animationCount).c_str(),
                    STATS::formatNumber(animation._clipCount).c_str(),
                    STATS::formatNumber(animation._animatedNodes).c_str(),
                    STATS::formatNumber(animation._trackCount).c_str(),
                    STATS::formatNumber(animation._keyframeCount).c_str(),
                    STATS::formatSeconds(duration).c_str());
        std::printf("  估算显存: %s | 估算内存: %s\n",
                    STATS::formatBytes(result._runtime._videoMemoryBytes).c_str(),
                    STATS::formatBytes(result._runtime._memoryBytes).c_str());
        if (!result._warning.empty())
            std::printf("  告警: %s\n", result._warning.c_str());
    }

    /// <summary>
    /// 处理单文件统计
    /// </summary>
    /// <param name="ctx">引擎上下文</param>
    /// <param name="commandLine">命令行参数</param>
    /// <returns>进程退出码</returns>
    int     runSingle(FE::FEContext& ctx,const CommandLine& commandLine)
    {
        STATS::ProjectStatsResult   result;
        if (!STATS::parseFepj(ctx, commandLine._input.string(), result))
        {
            printSummary(result);
            return  1;
        }

        fs::path    reportPath  =   commandLine._output;
        if (!commandLine._outputSet)
        {
            reportPath  =   commandLine._input;
            reportPath +=  ".stats.html";
        }
        if (!reportPath.parent_path().empty())
            fs::create_directories(reportPath.parent_path());

        if (!STATS::writeHtmlReport(result, reportPath.string()))
        {
            std::printf("无法写入报告: %s\n", STATS::displayPath(reportPath.string()).c_str());
            return  5;
        }
        printSummary(result);
        std::printf("报告: %s\n", STATS::displayPath(reportPath.string()).c_str());
        return  0;
    }

    /// <summary>
    /// 处理文件夹统计
    /// </summary>
    /// <param name="ctx">引擎上下文</param>
    /// <param name="commandLine">命令行参数</param>
    /// <returns>进程退出码</returns>
    int     runFolder(FE::FEContext& ctx,const CommandLine& commandLine)
    {
        FilePaths   files;
        std::error_code         ec;
        for (auto& entry : fs::directory_iterator(commandLine._input, ec))
        {
            if (ec || !entry.is_regular_file())
                continue;
            if (isFepjFile(entry.path()))
                files.push_back(entry.path());
        }
        if (ec)
        {
            std::printf("无法读取文件夹: %s\n", STATS::displayPath(commandLine._input.string()).c_str());
            return  2;
        }
        std::sort(files.begin(), files.end());
        if (files.empty())
        {
            std::printf("文件夹内没有 .fepj 文件: %s\n",
                        STATS::displayPath(commandLine._input.string()).c_str());
            return  3;
        }

        STATS::ProjectStatsResults  results;
        results.reserve(files.size());
        int     failedCount =   0;
        for (auto& file : files)
        {
            STATS::ProjectStatsResult   result;
            if (!STATS::parseFepj(ctx, file.string(), result))
                failedCount +=  1;
            printSummary(result);
            results.push_back(std::move(result));
        }

        fs::path    reportPath  =   commandLine._output;
        if (!commandLine._outputSet)
        {
            reportPath  =   commandLine._input;
            reportPath /=  (commandLine._input.filename().string() + ".stats.html");
        }
        if (!reportPath.parent_path().empty())
            fs::create_directories(reportPath.parent_path());

        if (!STATS::writeFolderReport(results, STATS::displayPath(commandLine._input.string()), reportPath.string()))
        {
            std::printf("无法写入报告: %s\n", STATS::displayPath(reportPath.string()).c_str());
            return  5;
        }
        std::printf("\n共统计 %zu 个文件,失败 %d 个\n", results.size(), failedCount);
        std::printf("报告: %s\n", STATS::displayPath(reportPath.string()).c_str());
        return  (failedCount == 0) ? 0 : 1;
    }
}

int     main(int argc,char* argv[])
{
#ifdef  _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif

    CommandLine     commandLine;
    CMDLine::Parser parser;
    const   ParseState  parseState  =   parseCommandLine(argc, argv, commandLine, parser);
    if (parseState == PS_EXIT_OK)
        return  0;
    if (parseState == PS_EXIT_ERROR)
        return  2;

    std::error_code ec;
    if (!fs::exists(commandLine._input, ec))
    {
        std::printf("输入不存在: %s\n", STATS::displayPath(commandLine._input.string()).c_str());
        return  2;
    }
    const   bool    isFolder    =   fs::is_directory(commandLine._input, ec);
    if (!isFolder && !isFepjFile(commandLine._input))
    {
        std::printf("输入文件不是 .fepj: %s\n", STATS::displayPath(commandLine._input.string()).c_str());
        return  2;
    }

    FE::FEContext&  ctx =   FE::FEContext::instance();

    /// ---- 材质/纹理创建需要渲染设备:用无头场景初始化,不创建窗口 ----
    {
        const   fs::path    exeDir  =   fs::absolute(fs::path(argv[0])).parent_path();
        if (!exeDir.empty())
        {
            ctx.setWorkPath(exeDir.string());
            ctx.setResourcePath(exeDir.parent_path().string());
        }
    }
    EngineGuard engine{new FE::FEScene(ctx), ctx};
    engine._scene->setSampleCount(1);
    if (!engine._scene->setupHeadless(16, 16, FE::RS_VULKAN))
    {
        std::printf("初始化无头渲染设备失败: 统计需要可用的图形设备以还原材质与纹理\n");
        return  8;
    }

    if (isFolder)
        return  runFolder(ctx, commandLine);
    return  runSingle(ctx, commandLine);
}
