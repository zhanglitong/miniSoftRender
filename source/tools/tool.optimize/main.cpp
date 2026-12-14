#include    <algorithm>
#include    <cctype>
#include    <cstdio>
#include    <cstdlib>
#include    <filesystem>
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
        FE::OptimizeOption      _option;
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
            "      --dedup-transform   去重时识别顶点已烘焙平移/缩放/旋转的副本\n"
            "      --types <list>      限定参数化类型,逗号分隔:\n"
            "                          box,plane,sphere,cylinder,torus,prcn,prpy,prdh,prcp,prrt\n"
            "      --tolerance <v>     参数化等价判定容差,相对包围盒对角线(默认 1e-4)\n"
            "      --dry-run           只统计,不写文件\n"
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
        std::printf("节点: %u\n",stats._nodes);
        std::printf("唯一网格: %u\n",stats._meshes);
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
    if (commandLine._option._dryRun)
    {
        printStats(stats,inputBytes,0,true);
        objects.clear();
        return  0;
    }

    FESilentFepjWriter  writer(ctx);
    if (!writer.writeFile(objects,commandLine._output.string()))
    {
        std::printf("写入输出文件失败: %s\n",commandLine._output.string().c_str());
        objects.clear();
        return  4;
    }

    printStats(stats,inputBytes,fileSize(commandLine._output),false);
    /// 释放对象必须早于设备销毁:材质/纹理持有渲染资源
    objects.clear();
    return  0;
}
