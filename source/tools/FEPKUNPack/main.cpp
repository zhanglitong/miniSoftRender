#include	<windows.h>
#include	<corecrt_io.h>
#include	<iostream>
#include	<stdlib.h>
#include	<stdio.h>
#include	<set>
#include	<string>
#include	<direct.h>
#include	<memory>
#include	<thread>
#include	<atomic>
#include	<mutex>
#include	<chrono>
#include	<filesystem>
#include	<functional>

#include	"../../inc/FECmdLine.hpp"
#include	"fileFormat/db/fepk/FETilePackage.hpp"
#include	"FEEncoding.hpp"
#include	"FEPKMemoryReader.hpp"
#include	"FEImageBlend.hpp"
#include	"FEZipStore.hpp"
#include	"../../inc/xml/rapidxml.hpp"
#include	"../../inc/xml/rapidxml_print.hpp"
#include	"../../inc/FETimestamp.hpp"
#include	"license_client.h"

namespace   fs = std::filesystem;

using       String      =   std::string;
using       Strings     =   std::vector<std::string>;

using       StringSet   =   std::set<std::string>;

/// <summary>
/// 源码按 UTF-8 编译(-utf-8),字面量是 UTF-8 字节;而 argv 与 std::filesystem
/// 得到的窄字符串是按 GBK(936) 编码的。控制台输出已切到 UTF-8,
/// 打印路径前用引擎的编码工具转成 UTF-8,避免乱码。
/// </summary>
/// <param name="text">GBK 编码的字符串</param>
/// <returns>UTF-8 编码的字符串</returns>
static  std::string toUtf8(const std::string& text)
{
    const   String  utf8    =   FE::FEEncoding::ansiToUtf8(text.data(),text.size(),936);
    return  utf8.empty() ? text : utf8;
}

/// <summary>
/// 授权服务默认基地址:配置文件未指定 licenseServer 时使用
/// </summary>
static  const   char*   kLicenseServerUrl   =   "https://license.fastearth.asia";

/// <summary>
/// 当前生效的授权服务基地址,由配置文件覆盖,缺省为 kLicenseServerUrl
/// </summary>
static  std::string     gLicenseServerUrl   =   kLicenseServerUrl;

/// <summary>
/// 在线激活:本地没有有效 license 时调用,激活成功后落盘并再次本地校验
/// </summary>
/// <param name="licensePath">license 文件路径</param>
/// <param name="serverUrl">授权服务地址(UTF-8)</param>
/// <returns>激活成功返回 true</returns>
static  bool    activateLicense(const std::wstring& licensePath,const std::string& serverUrl)
{
    std::string     hwId;
    if (!FE::license::identify(hwId))
    {
        printf("无法生成硬件标识,请联系技术支持\n");
        return  false;
    }

    const   std::wstring    server  =   FE::FEEncoding::utf8ToWide(serverUrl);
    FE::license::Session    session;
    std::string             error;
    if (!FE::license::startSession(server,hwId,FE::license::machineName(),"Windows","activate",session,error))
    {
        printf("创建激活会话失败:%s\n", error.c_str());
        return  false;
    }

    printf("请在浏览器中完成激活:\n  %s\n", session.url.c_str());
    if (!FE::license::openUrl(session.url))
        printf("无法自动打开浏览器,请手动访问上面的地址\n");

    const   auto    deadline    =   std::chrono::steady_clock::now() + std::chrono::minutes(5);
    while (std::chrono::steady_clock::now() < deadline)
    {
        std::string     status;
        std::string     licenseText;
        if (!FE::license::waitSession(server,session.code,60,status,licenseText,error))
        {
            printf("等待激活结果失败:%s\n", error.c_str());
            std::this_thread::sleep_for(std::chrono::seconds(2));
            continue;
        }
        if (status == "approved")
        {
            if (licenseText.empty())
            {
                printf("授权服务未返回 license 内容\n");
                return  false;
            }
            if (!FE::license::installLicense(licensePath,licenseText,error))
            {
                printf("%s\n", error.c_str());
                return  false;
            }
            const   FE::license::Status finalCheck  =   FE::license::check(licensePath);
            if (!finalCheck.valid)
            {
                printf("license 落盘后校验失败:%s\n", finalCheck.eventText.c_str());
                return  false;
            }
            printf("授权成功: 到期日 %s, 剩余 %u 天\n", finalCheck.expiry.c_str(), finalCheck.daysLeft);
            return  true;
        }
        if (status == "expired" || status == "failed")
        {
            printf("激活会话已失效(%s)\n", status.c_str());
            return  false;
        }
    }

    printf("等待激活超时\n");
    return  false;
}

/// <summary>
/// Gitee 上维护的授权服务地址文件(blob 地址),配置的服务地址失效时从此处获取新地址
/// </summary>
static  const   char*   kLicenseAddressUrl  =   "https://gitee.com/cjzhang_zlt/lic/blob/master/http.txt";

/// <summary>
/// 从 Gitee 获取授权服务地址:优先使用返回纯文本的 raw 地址,失败再试原始地址
/// </summary>
/// <returns>首个合法的 http(s) 地址,获取失败返回空串</returns>
static  std::string fetchLicenseServerUrl()
{
    std::string     rawUrl  =   kLicenseAddressUrl;
    const   std::string     blobTag =   "/blob/";
    const   size_t          tagPos  =   rawUrl.find(blobTag);
    if (tagPos != std::string::npos)
    {
        rawUrl.replace(tagPos, blobTag.size(), "/raw/");
    }

    const   std::string     urls[]  =   { rawUrl, kLicenseAddressUrl };
    for (const auto& url : urls)
    {
        std::string     text;
        std::string     error;
        if (FE::license::httpGet(FE::FEEncoding::utf8ToWide(url), text, error) != 200 || text.empty())
        {
            continue;
        }
        /// 逐行取第一个合法的 http(s) 地址,兼容文件中的多余空白与注释
        size_t  lineBegin   =   0;
        while (lineBegin < text.size())
        {
            size_t  lineEnd =   text.find_first_of("\r\n", lineBegin);
            if (lineEnd == std::string::npos)
            {
                lineEnd =   text.size();
            }
            std::string line    =   text.substr(lineBegin, lineEnd - lineBegin);
            const   size_t  first   =   line.find_first_not_of(" \t");
            if (first != std::string::npos)
            {
                line    =   line.substr(first, line.find_last_not_of(" \t") - first + 1);
            }
            if (   line.rfind("http://", 0) == 0
                || line.rfind("https://", 0) == 0)
            {
                return  line;
            }
            lineBegin   =   lineEnd + 1;
        }
    }
    return  "";
}

class   CELLDir
{
public:
    using       LOOPEVENT   =   std::function<bool(   const char* path
        , const char* fullName
        , const char* fileName
        , const char* extName)>;
public:
    LOOPEVENT   _loadEvent;
public:
    CELLDir()
    {}

    virtual ~CELLDir()
    {}
    /// <summary>
    /// 输入路径以及扩展名称，以回调的形式获取文件列表
    /// </summary>
    /// <param name="rootPath"></param>
    /// <param name="ext"></param>
    /// <param name="func"></param>
    /// <param name="ctx"></param>

    void    findFile(const char* rootPath,const char* ext,const std::function<void*(bool ,const char* ,void* )>& func,void* ctx)
    {
        try
        {
            std::string     path    =   rootPath;
            if (fs::exists(path) && fs::is_directory(path))
            {
                for ( auto entry : fs::directory_iterator(path))
                {
                    std::string file    =   entry.path().generic_string();
                    /// 目录继续遍历
                    if (fs::is_directory(file))
                    {
                        auto parent = func(true, file.c_str(), ctx);
                        findFile(file.c_str(), ext, func, parent);
                    }
                    else if (func)
                    {
                        func(false, file.c_str(), ctx);
                    }
                }
            }
            else
            {
                std::cerr << "Path does not exist or is not a directory." << std::endl;
            }
        }
        catch (const fs::filesystem_error& e)
        {
            std::cerr << e.what() << std::endl;
        }

    }
    /// <summary>
    /// 输入路径以及扩展名称，返回文件列表
    /// </summary>
    /// <param name="rootPath"></param>
    /// <param name="ext"></param>
    /// <returns></returns>
    Strings findFiles(const char* rootPath,const char* ext)
    {
        Strings fileList;
        findFile(rootPath,ext,[&](bool dir ,const char* file,void* )
        {
            if (!dir)
            {
                fileList.push_back(file);
            }
            return nullptr;
        },nullptr);
        return  fileList;
    }

    /// <summary>
    /// 文件/文件夹是否存在
    /// </summary>
    static  bool    fileExists(const std::string& file)
    {
        return  std::filesystem::exists(file);
    }
    static  bool    fileExists(const char* file)
    {
        return  std::filesystem::exists(file);
    }
    /// <summary>
    /// 判断是否是文件夹
    /// </summary>
    static  bool    isDirectory(const std::string& path)
    {
        return  std::filesystem::exists(path) && std::filesystem::is_directory(path);
    }
    static  bool    isDirectory(const char* path)
    {
        return  std::filesystem::exists(path) && std::filesystem::is_directory(path);
    }
    /// <summary>
    /// 判断是否是文件
    /// </summary>
    static  bool    isFile(const std::string& path)
    {
        return  std::filesystem::exists(path) && std::filesystem::is_regular_file(path);
    }
    static  bool    isFile(const char* path)
    {
        return  std::filesystem::exists(path) && std::filesystem::is_regular_file(path);
    }
    /// <summary>
    /// 创建文件夹
    /// </summary>
    static  bool    makeDir(const char* dir)
    {
        namespace   fs  =   std::filesystem;
        try
        {
            /// 成功, 失败，则是已经存在
            if (fs::create_directory(dir))
                return  true;
            else
                return  false;
        }
        catch (const fs::filesystem_error& e)
        {
            std::cerr << e.what() << std::endl;
            return  false;
        }
    }
    /// <summary>
    /// 拷贝文件
    /// </summary>
    static  bool    copyFile(const char* existFileName, const char* newFileName, bool bFailIfExist)
    {
        /// 源文件路径
        fs::path source         =   existFileName;
        /// 目标文件路径
        fs::path destination    =   newFileName;
        try
        {
            /// 确保源文件存在
            if (!fs::exists(source))
            {
                std::cerr << "source file does not exist!" << std::endl;
                return false;
            }
            if (bFailIfExist)
            {
                if ( fs::exists(destination))
                {
                    std::cerr << "destination file exist!" << std::endl;
                    return  false;
                }
            }
            /// 复制文件
            fs::copy(source, destination, fs::copy_options::overwrite_existing);
            return  true;
        }
        catch (const fs::filesystem_error& e)
        {
            std::cerr << e.what() << std::endl;
            return false;
        }
    }
    /// <summary>
    /// 删除文件，内部判断是否是文件
    /// </summary>
    /// <param name="file"></param>
    /// <returns></returns>
    static  bool    removeFile(const char* file)
    {
        namespace fs = std::filesystem;
        if (isFile(file))
        {
            return  fs::remove(file);
        }
        else
        {
            return  false;
        }
    }
    /// <summary>
    /// 删除目录以及其中的所有文件
    /// </summary>
    /// <param name="file"></param>
    /// <returns></returns>
    static  bool    removeDir(const char* dir)
    {
        namespace fs = std::filesystem;
        if (isDirectory(dir))
        {
            fs::remove_all(dir);
            return  true;
        }
        else
        {
            return  false;
        }
    }
    /// <summary>
    /// c:/xx/yy/tt.x
    /// return c:/xx/yy/
    /// </summary>
    /// <param name="fileName"></param>
    /// <returns>文件路径</returns>
    static  String  filePath(const char* fileName)
    {
        fs::path filePath(fileName);
        return  filePath.parent_path().string();
    }
    /// <summary>
    /// 获取文件扩展名
    /// c:/xx/yy/tt.x
    /// return .x
    /// </summary>
    /// <param name="fileName"></param>
    /// <returns>返回文件扩展名</returns>
    static  String  fileExtension(const char* fileName)
    {
        fs::path filePath(fileName);
        return  filePath.extension().string();
    }

    /// <summary>
    /// 获取文件名称
    /// c:/xx/yy/tt.x
    /// return tt.x
    /// </summary>
    /// <param name="fullPath">全路径</param>
    /// <returns>返回文件扩展名</returns>
    static  String  fileName(const char* fullPath)
    {
        fs::path filePath(fullPath);
        return  filePath.filename().string();
    }
    /// <summary>
    /// 获取文件名称，不带扩展名
    /// c:/xx/yy/tt.x
    /// return tt
    /// </summary>
    /// <param name="fullPath">全路径</param>
    /// <returns>返回文件名称，不带扩展名部分</returns>
    static  String  fileStem(const char* fullPath)
    {
        fs::path filePath(fullPath);
        return  filePath.stem().string();
    }
    /// <summary>
    /// 获取路径下所有的文件
    /// </summary>
    /// <param name="dir"></param>
    /// <returns></returns>
    static  Strings getFiles(const std::string& dir,const std::string& ext)
    {
        Strings results;
        Strings temp;
        getFiles(dir,temp,true);

        for (auto& var : temp)
        {
            auto ext1   =   fileExtension(var.c_str());
            if (ext == ext1)
            {
                results.push_back(var);
            }
        }
        return  results;
    }
    static  void    getFiles(const std::string& dir, std::vector<std::string>& files,bool recursion)
    {
        if (!std::filesystem::exists(dir))
        {
            return;
        }
        for(const auto& entry : std::filesystem::directory_iterator(dir))
        {
            if(std::filesystem::is_regular_file(entry))
            {
                files.push_back(entry.path().string());
            }
            else if(recursion && std::filesystem::is_directory(entry))
            {
                getFiles(entry.path().string(), files,recursion);
            }
        }
    }
};



using   namespace   std;
using   namespace   FE;

using   Levels   =   std::set<unsigned>;

Levels  toLevels(const char* pStr)
{
    Levels  levs;
    if (strstr(pStr, "-"))
    {
        int     nStart = 0;
        int     nEnd = 0;
        sscanf(pStr, "%d-%d", &nStart, &nEnd);
        for (int i = nStart; i <= nEnd; ++i)
        {
            levs.emplace(i);
        }
    }
    else if (strstr(pStr, ","))
    {
        int  nStart = 0;
        for (int i = 0; i < strlen(pStr); ++i)
        {
            if (pStr[i] != ',')
            {
                continue;
            }

            int lev = atoi(pStr + nStart);
            levs.emplace(lev);
            nStart = i + 1;
        }
        if (nStart <= strlen(pStr) - 1)
        {
            int lev = atoi(pStr + nStart);
            levs.emplace(lev);
        }
    }
    else
    {
        if (isalnum(pStr[0]))
        {
            levs.emplace(atoi(pStr));
        }
    }
    return  levs;
}

bool    createDir(const char* dir)
{
    int     res =    _mkdir(dir);
    return  res == 0;
}

/// <summary>
/// 获取文件路径
/// </summary>
/// <param name="filePathName">文件名称,全路径名称</param>
/// <return> 文件路径 </return>
inline std::string getFilePath(const std::string& filePathName)
{
    if (filePathName.empty())
    {
        return std::string("");
    }
    for (size_t i = filePathName.size() - 1; filePathName[i]; --i)
    {
        if (filePathName[i] == '/' || filePathName[i] == '\\')
        {
            char tPath[1024] = { 0 };
            strncpy(tPath, filePathName.c_str(), i);
            return std::string(tPath);
        }
    }
    return std::string(filePathName);
}

std::string     ___exePathName;

/// <summary>
/// 配置文件路径:与可执行文件同名,扩展名替换为 .cfg
/// </summary>
static  std::string getConfigPath()
{
    std::filesystem::path   path(___exePathName);
    path.replace_extension(".cfg");
    return  path.string();
}

StringSet       gFinishFiles;


void    saveConfig(const StringSet& files,const std::string& fileName)
{
    XMLDoc      doc;
    XMLNode*    ver     =   doc.allocate_node(rapidxml::node_pi, "xml version='1.0' encoding='utf-8'", 0);
    doc.append_node(ver);
    auto        root    =   doc.allocate_node(rapidxml::node_element, "root");
    /// 写回授权服务基地址,保证重写配置文件时用户自定义的地址不丢失
    root->append_attribute(doc.allocate_attribute("licenseServer", gLicenseServerUrl.c_str()));
    doc.append_node(root);
    for (auto& var : files)
    {
        auto    xmlFile =   doc.allocate_node(rapidxml::node_element, "file");

        auto    aPath     =   doc.allocate_attribute("path",            var.c_str());
        auto    aFinish   =   doc.allocate_attribute("finished",        "1");

        xmlFile->append_attribute(aPath);
        xmlFile->append_attribute(aFinish);
        root->append_node(xmlFile);
    }
    std::string     xml;
    rapidxml::print(std::back_inserter(xml), doc);

    /// 先写临时文件再原子替换,避免写入中途异常导致历史记录全部丢失
    std::string     tmpFile =   fileName + ".tmp";
    FILE*   pFile   =   fopen(tmpFile.c_str(), "wb");
    if (pFile == nullptr)
    {
        printf("保存配置文件失败:%s\n", toUtf8(tmpFile).c_str());
        return;
    }
    const size_t    written =   fwrite(xml.data(), 1, xml.size(), pFile);
    const bool      closed  =   (fclose(pFile) == 0);
    if (written != xml.size() || !closed)
    {
        std::filesystem::remove(tmpFile);
        printf("保存配置文件失败:%s\n", toUtf8(tmpFile).c_str());
        return;
    }
    std::error_code ec;
    std::filesystem::rename(tmpFile, fileName, ec);
    if (ec)
    {
        std::filesystem::remove(tmpFile);
        printf("保存配置文件失败:%s\n", toUtf8(fileName).c_str());
    }
}

void    readConfig()
{
    /// 配置文件不存在或读取失败时,授权服务基地址保持默认值
    gLicenseServerUrl   =   kLicenseServerUrl;

    auto        xmlFile =   getConfigPath();
    FILE*       pFile   =   fopen(xmlFile.c_str(),"rb");
    if (pFile == nullptr)
        return;
    _fseeki64(pFile,0,SEEK_END);
    auto        nLen    =   _ftelli64(pFile);
    _fseeki64(pFile,0,SEEK_SET);
    char*       pXML    =   new char[nLen + 1];
    fread(pXML,1,nLen,pFile);
    fclose(pFile);
    pXML[nLen]          =   '\0';
    try
    {
        XMLDoc      doc;
        doc.parse<0>(pXML);
        XMLNode*    root    = doc.first_node("root");
        if (root == nullptr)
        {
            delete[]pXML;
            return;
        }

        /// 读取授权服务基地址,未配置时保留默认值
        auto    aServer   =   root->first_attribute("licenseServer");
        if (aServer && aServer->value() && aServer->value()[0] != '\0')
        {
            gLicenseServerUrl   =   aServer->value();
        }

        for (auto node = root->first_node(); node ; node = node->next_sibling())
        {
            auto    aFile     =  node->first_attribute("path");
            if (aFile)
            {
                gFinishFiles.emplace(aFile->value());
            }
        }
    }
    catch (...)
    {

    }
    delete[]pXML;
}

/// <summary>
/// 获取打包输出的 zip 全路径(与原始 fepk 同名，放在输出目录)
/// </summary>
/// <param name="srcFile">原始 fepk 文件</param>
/// <param name="outDir">输出目录</param>
/// <returns>zip 文件全路径</returns>
/// <param name="baseDir">文件夹模式的根目录，非空时保留相对子目录避免同名覆盖</param>
/// <returns>zip 文件全路径</returns>
static  std::string getZipPath(const std::string& srcFile, const std::string& outDir, const std::string& baseDir = "")
{
    std::string     name    =   srcFile;
    size_t          pos     =   name.find_last_of("/\\");
    if (pos != std::string::npos)
    {
        name    =   name.substr(pos + 1);
    }
    pos =   name.find_last_of('.');
    if (pos != std::string::npos)
    {
        name    =   name.substr(0, pos);
    }
    std::string     zipPath =   outDir + "\\" + name + ".zip";
    if (!baseDir.empty())
    {
        std::error_code ec;
        std::filesystem::path   rel =   std::filesystem::relative(std::filesystem::path(srcFile), std::filesystem::path(baseDir), ec);
        /// 只接受根目录内部的相对路径，否则退回文件名
        if (!ec && !rel.empty() && !rel.is_absolute() && rel.string().compare(0, 2, "..") != 0)
        {
            rel.replace_extension(".zip");
            zipPath =   outDir + "\\" + rel.string();
        }
    }
    return  zipPath;
}

/// <summary>
/// 获取文件夹模式下单个 fepk 的独立输出目录(按相对路径同名，去掉 .fepk 扩展名)
/// </summary>
/// <param name="srcFile">原始 fepk 文件</param>
/// <param name="outDir">输出根目录</param>
/// <param name="baseDir">文件夹模式的根目录，为空时直接使用 outDir</param>
/// <returns>该包对应的独立输出目录</returns>
static  std::string getPackOutDir(const std::string& srcFile, const std::string& outDir, const std::string& baseDir)
{
    if (baseDir.empty())
    {
        return  outDir;
    }
    std::error_code ec;
    std::filesystem::path   rel =   std::filesystem::relative(std::filesystem::path(srcFile), std::filesystem::path(baseDir), ec);
    /// 只接受根目录内部的相对路径，否则退回文件名，避免所有包写进同一目录
    if (ec || rel.empty() || rel.is_absolute() || rel.string().compare(0, 2, "..") == 0)
    {
        return  outDir + "\\" + std::filesystem::path(srcFile).stem().string();
    }
    rel.replace_extension();
    return  outDir + "\\" + rel.string();
}

/// <summary>
/// 在标签目录中查找与影像同名的 fepk，先查目录下，再递归查找
/// </summary>
/// <param name="dir">标签目录</param>
/// <param name="stem">影像文件名(不含扩展名)</param>
/// <returns>标签文件全路径，未找到返回空</returns>
static  std::string findLabelFile(const std::string& dir, const std::string& stem)
{
    std::string     direct  =   dir + "\\" + stem + ".fepk";
    if (CELLDir::isFile(direct))
    {
        return  direct;
    }
    try
    {
        for (const auto& entry : fs::recursive_directory_iterator(dir))
        {
            if (!entry.is_regular_file())
            {
                continue;
            }
            const auto& path    =   entry.path();
            if (   path.extension() == ".fepk"
                && _stricmp(path.stem().string().c_str(), stem.c_str()) == 0)
            {
                return  path.string();
            }
        }
    }
    catch (const fs::filesystem_error& e)
    {
        std::cerr << e.what() << std::endl;
    }
    return  "";
}

bool    exportPack(  const std::string& srcFile
                    ,const std::string& outDir
                    ,const Levels& levs
                    ,const std::string& ext
                    ,const std::string& labelFile
                    ,FEZipStore* pZip
                    ,int fallbackTarget
                    ,int fallbackSource
                    ,int quality)
{
    FE::FETilePackage   tools;
    if(!tools.openForRead(srcFile.c_str()))
    {
        printf("open file(%s) failed!\n",toUtf8(srcFile).c_str());
        return  false;
    }
    FEPKMemoryReader    memReader(tools);
    if(!memReader.open(srcFile.c_str()))
    {
        return  false;
    }

    /// 标签数据文件，存在时按 Alpha 混合后输出 jpg
    FE::FETilePackage               labelTools;
    std::unique_ptr<FEPKMemoryReader>   pLabelReader;
    if (!labelFile.empty())
    {
        if (!labelTools.openForRead(labelFile.c_str()))
        {
            printf("open label file(%s) failed!\n",toUtf8(labelFile).c_str());
        }
        else
        {
            pLabelReader.reset(new FEPKMemoryReader(labelTools));
            if (!pLabelReader->open(labelFile.c_str()))
            {
                pLabelReader.reset();
            }
        }
    }

    uint64  nAll    =   0;
    uint    tmStart =   GetTickCount();
    uint64  nProc   =   0;
    /// 按 CPU 核心数开线程，至少 2 个
    uint    nThreads    =   std::thread::hardware_concurrency();
    if (nThreads < 2)
    {
        nThreads    =   2;
    }
    for (auto var :tools.getMapLevel())
    {
        int2    vstart  =   var.second._start;
        int2    vend    =   var.second._end;
        uint    lev     =   var.first;
        ++nProc;

        var.second._hasProcess  =   0;
        if (!levs.empty())
        {
            auto    itr =   levs.find(lev);
            if (itr == levs.end())
            {
                continue;
            }
        }

        /// 预先创建目录，避免多线程并发创建(zip 模式不落盘，无需目录)
        char    szDir[1024] =   { 0 };
        if (pZip == nullptr)
        {
            sprintf(szDir, "%s\\%d", outDir.c_str(), int(lev));
            createDir(szDir);
            for (int x = vstart.x; x <= vend.x; ++x)
            {
                sprintf(szDir, "%s\\%d\\%d", outDir.c_str(), int(lev), x);
                if (_access(szDir, 0) != 0)
                {
                    createDir(szDir);
                }
            }
        }

        /// 多线程共享的进度统计与打印
        std::atomic<uint64>     nDone(0);
        std::atomic<uint64>     nLastTick(GetTickCount());
        std::mutex              printMutex;

        const int   nCols   =   vend.x - vstart.x + 1;
        int         nWork   =   int(nThreads);
        if (nWork > nCols)
        {
            nWork   =   nCols;
        }

        /// 按列号分块，每个线程负责一段连续的列
        std::vector<std::thread>    workers;
        for (int t = 0; t < nWork; ++t)
        {
            const int   xBegin  =   vstart.x + int((__int64)nCols * t / nWork);
            const int   xEnd    =   vstart.x + int((__int64)nCols * (t + 1) / nWork) - 1;
            workers.emplace_back([&, xBegin, xEnd]()
            {
                for (int x = xBegin; x <= xEnd; ++x)
                {
                    for (int y = vstart.y; y <= vend.y; ++y)
                    {
                        char    szPath[1024]  =   { 0 };
                        if (pZip == nullptr)
                        {
                            sprintf(szPath, "%s\\%d\\%d\\%d.%s", outDir.c_str(), int(lev), x, y, ext.c_str());
                            if (std::filesystem::exists(szPath))
                            {
                                continue;
                            }
                        }
                        FETilePackage::ArrayByte   buffer;
                        if (!memReader.readTile(x, y, int(lev), buffer))
                        {
                            continue;
                        }

                        /// 存在标签瓦片时，把标签按 Alpha 混合到影像上再输出 jpg
                        FETilePackage::ArrayByte            blendBuffer;
                        const FETilePackage::ArrayByte*     pOutBuffer  =   &buffer;
                        if (pLabelReader)
                        {
                            FETilePackage::ArrayByte    labelBuffer;
                            int     blendState  =   FEImageBlend::BlendFailed;
                            if (pLabelReader->readTile(x, y, int(lev), labelBuffer))
                            {
                                blendState =   FEImageBlend::blendToJpg(buffer, labelBuffer, quality, blendBuffer);
                            }
                            else if (fallbackSource >= 0 && int(lev) == fallbackTarget)
                            {
                                /// 本级标签缺失时，取上一级父瓦片的对应象限放大后混合
                                if (pLabelReader->readTile(x >> 1, y >> 1, fallbackSource, labelBuffer))
                                {
                                    blendState =   FEImageBlend::blendToJpgFromParent(buffer, labelBuffer, x & 1, y & 1, quality, blendBuffer);
                                }
                            }
                            /// 标签全透明时保留原始影像，不做重编码
                            if (blendState == FEImageBlend::BlendSuccess)
                            {
                                pOutBuffer  =   &blendBuffer;
                            }
                        }
                        if (pZip != nullptr)
                        {
                            /// 直接写入 zip，不在磁盘上产生 jpg
                            char    szEntry[1024]   =   { 0 };
                            sprintf(szEntry, "%d/%d/%d.%s", int(lev), x, y, ext.c_str());
                            pZip->addFile(szEntry, reinterpret_cast<const unsigned char*>(pOutBuffer->data()), pOutBuffer->size());
                        }
                        else
                        {
                            FILE*   pFile   =   fopen(szPath, "wb");
                            if (pFile == nullptr)
                            {
                                continue;
                            }
                            fwrite(pOutBuffer->data(), 1, pOutBuffer->size(), pFile);
                            fclose(pFile);
                        }

                        const uint64    done    =   nDone.fetch_add(1) + 1;
                        const uint64    now     =   GetTickCount();
                        uint64          last    =   nLastTick.load();
                        if (now - last >= 1000 && nLastTick.compare_exchange_weak(last, now))
                        {
                            std::lock_guard<std::mutex> lock(printMutex);
                            double  per =   double(done) / double(var.second._allTiles) * 100;
                            printf("start  level (%d)----(%lld/%lld)----%lf%%\r"
                                , lev, done
                                , var.second._allTiles
                                , per);
                        }
                    }
                }
            });
        }
        for (auto& worker : workers)
        {
            worker.join();
        }

        const uint64    nTotal  =   nDone.load();
        const double    per     =   var.second._allTiles == 0
                                    ?   0.0
                                    :   double(nTotal) / double(var.second._allTiles) * 100;
        printf("end  level (%d)----(%lld/%lld)----%lf%%\n"
            , lev
            , nTotal
            , var.second._allTiles
            , per);
    }
    return  true;
}
int main(int argc,char** argv)
{
    /// 源码与字面量都是 UTF-8,控制台默认代码页(中文系统 GBK)会显示成乱码,
    /// 启动时统一切到 UTF-8 输出
    SetConsoleOutputCP(CP_UTF8);

    /// 配置文件名使用可执行文件的绝对路径,避免从不同目录启动时 cfg 落到不同位置
    char    szExePath[1024] =   {0};
    if (GetModuleFileNameA(nullptr, szExePath, (DWORD)sizeof(szExePath)) > 0)
    {
        ___exePathName  =   szExePath;
    }
    else
    {
        ___exePathName  =   argv[0];
    }

    /// 授权前先读取配置,配置中可覆盖授权服务基地址
    readConfig();

    /// 优先本地校验:本地 license 有效时完全离线放行;
    /// 本地无效时使用固定授权服务地址在线激活,失败直接退出
    if(false)
    {
        const   std::wstring            licensePath =   FE::license::defaultLicensePath();
        const   FE::license::Status     local       =   FE::license::check(licensePath);
        if (local.valid)
        {
            printf("授权校验通过: 到期日 %s, 剩余 %u 天\n", local.expiry.c_str(), local.daysLeft);
        }
        else
        {
            printf("本地授权无效(%s),正在申请在线激活\n", local.eventText.c_str());

            printf("授权服务地址: %s\n", gLicenseServerUrl.c_str());
            if (!activateLicense(licensePath,gLicenseServerUrl))
            {
                /// 配置的服务地址失效时,从 Gitee 获取最新地址再试一次
                printf("授权失败,正在从 Gitee 获取最新授权服务地址\n");
                const   std::string remoteServer    =   fetchLicenseServerUrl();
                if (remoteServer.empty())
                {
                    printf("获取授权服务地址失败\n");
                    return  1;
                }
                if (remoteServer == gLicenseServerUrl)
                {
                    printf("获取到的地址与当前配置一致:%s\n", remoteServer.c_str());
                    return  1;
                }
                printf("使用新授权服务地址: %s\n", remoteServer.c_str());
                if (!activateLicense(licensePath,remoteServer))
                    return  1;

                /// 新地址激活成功,写回配置文件
                gLicenseServerUrl   =   remoteServer;
                saveConfig(gFinishFiles, getConfigPath());
                printf("已更新配置文件中的授权服务地址\n");
            }
        }
    }

    system("color 2");

    std::cout << std::endl;
    /// 版本号说明 1.0.0.0
    /// 主版本号.副版本号.增加的功能个数.修复的bug数量
    std::cout << "版权所有:成都经纬快图科技有限公司" << std::endl;
    std::cout << "咨询微信:JingWeiKuaiTu" << std::endl;
    std::cout << "当前版本:V2025" << std::endl;
    std::cout << "build date :2025-07-01" << std::endl;


    CMDLine::Parser a;
    a.add<string>("in",     'i',    "src file",      false,     "");
    a.add<string>("out",    'o',    "dst dir",       false,     "");
    a.add<string>("lev",    'l',    "level range",   false,     "");
    a.add<string>("ext",    'e',    "extension",     false,     "jpg");
    a.add<string>("folder", 'f',    "src folder",    false,     "");
    a.add<string>("label",  'b',    "label fepk or folder(same name as image)", false, "");
    a.add<bool>("delete",   'd',    "delete",       false,      false);
    a.add("zip",    'z',    "output tiles into zip(store mode, no jpg)");
    a.add("rebuild-index", 'r', "rebuild missing .idx from .fepk by scanning data records");
    a.add<string>("fallback",'F',  "label fallback level, e.g. 17:16", false, "");
    a.add<int>("quality",   'q',    "jpg quality(1-100)", false,    85);
    a.add("help", 0, "-i d:/xx.fepk -o d:/xx -i 1,2,3\n");

    std::cout << a.usage() ;

    bool ok = a.parse(argc, argv);

    if (!ok || argc == 1 || a.exist("help"))
    {
        return 0;
    }

    std::string     ext         =   a.get<string>("ext");
    std::string     srcFile     =   a.get<string>("in");
    std::string     outDir      =   a.get<string>("out");
    std::string     leves       =   a.get<string>("lev");
    std::string     srcFolder   =   a.get<string>("folder");
    std::string     labelFile   =   a.get<string>("label");
    std::string     fallback    =   a.get<string>("fallback");
    int             quality     =   a.get<int>("quality");
    if (quality < 1 || quality > 100)
    {
        printf("quality 参数无效, 取值范围 1-100\n");
        return  0;
    }
    bool            deleted     =   a.get<bool>("delete");
    bool            toZip       =   a.exist("zip");
    Levels          levs;

    /// 标签缺失时的回退级别，格式 17:16，表示 17 级缺标签时使用 16 级父瓦片
    int             fallbackTarget  =   -1;
    int             fallbackSource  =   -1;
    if (!fallback.empty())
    {
        int     target  =   0;
        int     source  =   0;
        if (   sscanf(fallback.c_str(), "%d:%d", &target, &source) != 2
            || source != target - 1
            || source < 0)
        {
            printf("fallback 参数无效, 示例: -F 17:16 (只支持相邻的上一级)\n");
            return  0;
        }
        fallbackTarget  =   target;
        fallbackSource  =   source;
    }

    Strings          files;
    if (!srcFile.empty())
    {
        files.push_back(srcFile);
    }
    if(!srcFolder.empty())
    {
        files   =   CELLDir::getFiles(srcFolder,".fepk");
    }

    if (files.empty())
    {
        printf("error input file / folder\n");
        return  0;
    }

    /// 只重建索引:扫描数据文件中的瓦片记录,生成同名 .idx
    if (a.exist("rebuild-index"))
    {
        size_t  nSkipped    =   0;
        size_t  nRebuilt    =   0;
        size_t  nFailed     =   0;
        for (auto& file : files)
        {
            std::string     idxFile =   file + ".idx";
            if (CELLDir::isFile(idxFile))
            {
                ++nSkipped;
                printf("索引已存在,跳过:%s\n", toUtf8(idxFile).c_str());
                continue;
            }
            FETimestamp tms;
            printf("正在重建索引:%s\n", toUtf8(file).c_str());
            std::string     errMsg;
            if (FE::FETilePackage::rebuildIndex(file.c_str(), &errMsg))
            {
                ++nRebuilt;
                printf("索引生成完成:%s cost %lf second!\n", toUtf8(idxFile).c_str(), tms.second());
            }
            else
            {
                ++nFailed;
                printf("索引生成失败:%s (%s)\n", toUtf8(file).c_str(), errMsg.c_str());
            }
        }
        printf("索引重建统计: 跳过:%d 新建:%d 失败:%d\n", (int)nSkipped, (int)nRebuilt, (int)nFailed);
        return  0;
    }

    if (outDir.empty())
        outDir  =   getFilePath(srcFile.c_str()) + "/tile";

    if (!leves.empty())
        levs    =   toLevels(leves.c_str());

    createDir(outDir.c_str());

    printf("共计:%d 文件;\n",(uint)files.size());

    std::string     cfgPath =   getConfigPath();

    for (size_t i = 0; i <files.size(); ++ i)
    {
        auto    itr =   gFinishFiles.find(files[i]);
        if (itr != gFinishFiles.end())
        {
            continue;
        }

        /// 批量处理时索引缺失则先重建,避免因缺少 .idx 而直接失败;已有索引直接使用
        std::string     idxPath =   files[i] + ".idx";
        if (!CELLDir::isFile(idxPath))
        {
            printf("索引缺失,正在重建:%s\n", toUtf8(files[i]).c_str());
            FETimestamp     idxTms;
            std::string     idxErr;
            if (!FE::FETilePackage::rebuildIndex(files[i].c_str(), &idxErr))
            {
                printf("索引重建失败:%s (%s),跳过该文件\n", toUtf8(files[i]).c_str(), idxErr.c_str());
                continue;
            }
            printf("索引重建完成:%s cost %lf second!\n", toUtf8(idxPath).c_str(), idxTms.second());
        }

        printf("正在处理:%d/%d\n",(uint)(i+1),(uint)files.size());
        FETimestamp tms;
        /// -b 为目录时，为每个影像查找与其同名的标签文件
        std::string     labelForFile    =   labelFile;
        if (!labelFile.empty() && CELLDir::isDirectory(labelFile))
        {
            labelForFile    =   findLabelFile(labelFile, CELLDir::fileStem(files[i].c_str()));
            if (labelForFile.empty())
            {
                printf("未找到同名标签文件:%s\n", toUtf8(files[i]).c_str());
            }
        }
        /// 有标签时固定输出 jpg
        std::string     extForFile  =   labelForFile.empty() ? ext : "jpg";
        /// 文件夹模式下每个包输出到独立子目录，避免不同包的瓦片混在同一目录
        std::string     packOutDir  =   toZip ? outDir : getPackOutDir(files[i], outDir, srcFolder);
        if (!toZip)
        {
            std::error_code ec;
            std::filesystem::create_directories(packOutDir, ec);
        }
        /// zip 模式下瓦片直接写入压缩包，不产生 jpg 文件
        std::unique_ptr<FEZipStore> pZip;
        if (toZip)
        {
            pZip.reset(new FEZipStore());
            std::string     zipPath =   getZipPath(files[i], outDir, srcFolder);
            /// 保留子目录时需先建好 zip 所在目录
            std::filesystem::path   zipParent   =   std::filesystem::path(zipPath).parent_path();
            if (!zipParent.empty())
            {
                std::error_code ec;
                std::filesystem::create_directories(zipParent, ec);
            }
            if (!pZip->open(zipPath))
            {
                printf("创建打包文件失败:%s\n", toUtf8(zipPath).c_str());
                pZip.reset();
                continue;
            }
        }
        bool    processed   =   exportPack(files[i],packOutDir,levs,extForFile,labelForFile,pZip.get(),fallbackTarget,fallbackSource,quality);
        if (pZip)
        {
            if (pZip->close())
            {
                printf("打包完成:%s\n", toUtf8(pZip->path()).c_str());
            }
            else
            {
                printf("打包失败:%s\n", toUtf8(pZip->path()).c_str());
                processed   =   false;
            }
            pZip.reset();
        }
        printf("处理(%s) cost %lf second!\n",toUtf8(files[i]).c_str(),tms.second());
        /// 只有真正处理成功才登记到配置文件,避免失败的文件下次被跳过
        if (!processed)
        {
            printf("处理失败,未记录到配置文件:%s\n", toUtf8(files[i]).c_str());
            continue;
        }
        if (deleted)
        {
            std::filesystem::remove(files[i]);
            std::string     idx =   files[i] + ".idx";
            std::filesystem::remove(idx);
        }
        gFinishFiles.emplace(files[i]);
        saveConfig(gFinishFiles,cfgPath);
    }

    return  0;
}

