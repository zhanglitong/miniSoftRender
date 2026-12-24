
#include    <algorithm>
#include    <cctype>
#include    <cstdio>
#include    <cstdlib>
#include    <cstring>
#include    <iostream>
#include    <set>
#include    <string>
#include    <vector>
#include    <filesystem>
#include    <limits>

#ifdef _WIN32
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include    <windows.h>
    #define FE_FSEEK    _fseeki64
    #define FE_FTELL    _ftelli64
#else
    #define FE_FSEEK    fseeko
    #define FE_FTELL    ftello
#endif

namespace   fs  =   std::filesystem;
#include    "../../inc/FEMd5Key.hpp"
#include    "../../inc/FEXML.hpp"
#include    "../../inc/FEEncoding.hpp"
#include    "../../inc/FEConst.h"
#include    "../../inc/FECmdLine.hpp"

using   namespace   FE;

using   String      =   std::string;
using   ArrayString =   std::vector<std::string>;
/// <summary>
/// 文件内容缓冲区，末尾额外保留一个 '\0'，便于按字符串解析
/// </summary>
using   FileBuffer  =   std::vector<char>;

const char g_map[] ="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_";

/// <summary>
/// 将名称中不合法的 C++ 标识符字符替换为合法字符
/// </summary>
/// <param name="str">待处理的名称</param>
/// <returns>处理后的名称</returns>
static  String& replaceDot(String& str)
{
    const   size_t  nMap    =   sizeof(g_map) - 1;
    for (char& ch : str)
    {
        const   unsigned char   value   =   static_cast<unsigned char>(ch);
        if (   (value >= 'A' && value <= 'Z')
            || (value >= 'a' && value <= 'z')
            || (value >= '0' && value <= '9')
            || value == '_')
            continue;
        ch  =   g_map[value % nMap];
    }
    /// 标识符不能以数字开头
    if (!str.empty() && str[0] >= '0' && str[0] <= '9')
        str.insert(str.begin(),'_');
    return  str;
}

/// <summary>
/// 将路径中的反斜杠统一替换为正斜杠
/// </summary>
/// <param name="str">待处理的路径</param>
/// <returns>处理后的路径</returns>
static  String& replacePath(String& str)
{
    for (char& ch : str)
    {
        if (ch == '\\')
            ch = '/';
    }
    return  str;
}

/// <summary>
/// 去掉字符串首尾的空白字符
/// </summary>
/// <param name="str">待处理的字符串</param>
/// <returns>去掉首尾空白后的字符串</returns>
static  String  trim(const String& str)
{
    size_t  nBegin  =   0;
    size_t  nEnd    =   str.size();
    while (nBegin < nEnd && std::isspace(static_cast<unsigned char>(str[nBegin])))
        ++nBegin;
    while (nEnd > nBegin && std::isspace(static_cast<unsigned char>(str[nEnd - 1])))
        --nEnd;
    return  str.substr(nBegin,nEnd - nBegin);
}

/// <summary>
/// 归一化资源路径:去掉首尾空白、反斜杠转正斜杠、合并重复斜杠、去掉尾部斜杠
/// </summary>
/// <param name="path">待处理的路径</param>
/// <returns>归一化后的路径</returns>
static  String  normalizePath(const String& path)
{
    String  result;
    result.reserve(path.size());
    for (char ch : trim(path))
    {
        if (ch == '\\')
            ch = '/';
        if (ch == '/' && !result.empty() && result.back() == '/')
            continue;
        result.push_back(ch);
    }
    while (result.size() > 1 && result.back() == '/')
        result.pop_back();
    return  result;
}

/// <summary>
/// 生成 .qrc 资源 key，规范为 :/prefix/name
/// </summary>
/// <param name="prefix">qresource 的 prefix 属性</param>
/// <param name="name">file 的 alias 或相对路径</param>
/// <returns>资源 key，例如 :/EditorRes/res/ico_Add.png</returns>
static  String  qrcKey(const String& prefix,const String& name)
{
    String  folder  =   normalizePath(prefix);
    String  leaf    =   normalizePath(name);
    /// 去掉 alias/path 的前导 "./" 与前导 '/',它们相对于 prefix
    while (leaf.size() >= 2 && leaf[0] == '.' && leaf[1] == '/')
        leaf.erase(0,2);
    while (!leaf.empty() && leaf[0] == '/')
        leaf.erase(0,1);
    if (folder.empty() || folder == "/")
        return  ":/" + leaf;
    if (folder[0] != '/')
        folder.insert(folder.begin(),'/');
    return  ":/" + folder.substr(1) + "/" + leaf;
}

/// <summary>
/// 获取相对于给定跟目录的相对目录，即 rootPath - path
/// </summary>
/// <param name="rootPath">根目录</param>
/// <param name="path">完整路径</param>
/// <returns>相对路径；不匹配时返回空字符串</returns>
const char* getRelPath(const std::string& rootPath,const char* path)
{
    if (path == nullptr || rootPath.empty())
        return  "";

    size_t  nLen    =   strlen(path);
    if (nLen < rootPath.size())
        return  "";
    for (size_t i = 0; i < rootPath.size(); i++)
    {
        const   unsigned char   ch1 =   static_cast<unsigned char>(path[i]);
        const   unsigned char   ch2 =   static_cast<unsigned char>(rootPath[i]);
        if (std::toupper(ch1) == std::toupper(ch2))
            continue;
        if (   (ch1 == '/' || ch1 == '\\')
            && (ch2 == '/' || ch2 == '\\'))
            continue;
        return  "";
    }
    /// 前缀必须落在目录分隔处，避免 d:/work 误匹配 d:/work2
    const char* relName =   path + rootPath.size();
    if (*relName != '\0' && *relName != '/' && *relName != '\\')
        return  "";
    while (*relName == '/' || *relName == '\\')
        ++relName;
    return  relName;
}


static  String  fileExtension(const char* fileName)
{
    if (fileName == nullptr || *fileName == '\0')
        return  "";
    if (*fileName == '.')
        return  fileName;
    fs::path filePath(fileName);
    return  filePath.extension().string();
}
static  String  getFileName(const String& fullPath)
{
    fs::path filePath(fullPath);
    return  filePath.filename().string();
}

static  String  filePath(const String& fileName)
{
    fs::path filePath(fileName);
    return  filePath.parent_path().string();
}

/// <summary>
/// 忽略大小写比较两个字符串
/// </summary>
/// <param name="left">左字符串</param>
/// <param name="right">右字符串</param>
/// <returns>相等返回 true</returns>
static  bool    equalIgnoreCase(const char* left,const char* right)
{
    if (left == nullptr || right == nullptr)
        return  left == right;
    for ( ; *left != '\0' && *right != '\0'; ++left,++right)
    {
        const   unsigned char   ch1 =   static_cast<unsigned char>(*left);
        const   unsigned char   ch2 =   static_cast<unsigned char>(*right);
        if (std::toupper(ch1) != std::toupper(ch2))
            return  false;
    }
    return  *left == *right;
}

static  fs::path    toFsPath(const String& text);

static  bool    makeDir(const String& dir)
{
    /// 无目录部分(相对路径)时无需创建
    if (dir.empty())
        return  true;
    std::error_code ec;
    if (fs::is_directory(toFsPath(dir),ec))
        return  !ec;
    ec.clear();
    fs::create_directories(toFsPath(dir),ec);
    if (ec)
    {
        std::cerr << ec.message() << std::endl;
        return  false;
    }
    return  true;
}

/// <summary>
/// 将 UTF-8/ANSI 窄字符路径转换为文件系统路径。
/// 编码判断与转换统一由 FEEncoding 完成,不再区分平台。
/// </summary>
static  fs::path    toFsPath(const String& text)
{
    /// 先按 UTF-8 解码再回写,若与原始字节一致说明输入就是合法 UTF-8
    String  utf8    =   FE::FEEncoding::wideToUTF8(FE::FEEncoding::utf8ToWide(text));
    if (utf8 != text)
    {
        /// 不是合法 UTF-8 时按本地 ANSI(默认 GBK)解码,再统一归一化为 UTF-8
        utf8    =   FE::FEEncoding::ansiToUtf8(text.data(),text.size(),936);
        if (utf8.empty() && !text.empty())
            utf8    =   text;
    }
    return  fs::u8path(utf8);
}

/// <summary>
/// 以 UTF-8 路径打开文件,Windows 下转换到 UTF-16 以支持中文路径
/// </summary>
/// <param name="fileName">文件路径(UTF-8 或系统 ANSI 代码页)</param>
/// <param name="mode">打开模式(ASCII)</param>
/// <returns>成功返回文件句柄,失败返回 nullptr</returns>
static  FILE*   openFileUtf8(const char* fileName,const char* mode)
{
    if (fileName == nullptr || mode == nullptr)
        return  nullptr;
#ifdef _WIN32
    std::wstring    wideMode;
    wideMode.assign(mode,mode + strlen(mode));
    return  _wfopen(toFsPath(fileName).c_str(),wideMode.c_str());
#else
    return  fopen(fileName,mode);
#endif
}

/// <summary>
/// 读取文件全部内容到缓冲区，并在末尾补 '\0'
/// </summary>
/// <param name="fileName">文件路径</param>
/// <param name="buffer">输出的文件内容</param>
/// <returns>成功返回 true</returns>
static  bool    readFile(const char* fileName,FileBuffer& buffer)
{
    if (fileName == nullptr)
        return  false;

    FILE*   pFile   =   openFileUtf8(fileName,"rb");
    if (pFile == nullptr)
    {
        printf("open file(%s) error !\n",fileName);
        return  false;
    }

    if (FE_FSEEK(pFile,0,SEEK_END) != 0)
    {
        fclose(pFile);
        printf("seek file(%s) error !\n",fileName);
        return  false;
    }
    const   long long   fileLen =   FE_FTELL(pFile);
    if (fileLen < 0
        || static_cast<unsigned long long>(fileLen) > static_cast<unsigned long long>(std::numeric_limits<size_t>::max() - 1))
    {
        fclose(pFile);
        printf("get file(%s) size error !\n",fileName);
        return  false;
    }
    if (FE_FSEEK(pFile,0,SEEK_SET) != 0)
    {
        fclose(pFile);
        printf("seek file(%s) error !\n",fileName);
        return  false;
    }

    const   size_t  nLen    =   size_t(fileLen);
    buffer.resize(nLen + 1);
    if (nLen > 0)
    {
        size_t  nRead   =   fread(buffer.data(),1,nLen,pFile);
        if (nRead != nLen)
        {
            fclose(pFile);
            printf("read file(%s) error !\n",fileName);
            return  false;
        }
    }
    fclose(pFile);
    buffer[nLen]    =   '\0';
    return  true;
}

/// <summary>
/// 去掉路径末尾的目录分隔符(保留根路径)
/// </summary>
static  String  trimTrailingSeparators(const String& path)
{
    String  result  =   path;
    while (result.size() > 1 && (result.back() == '/' || result.back() == '\\'))
        result.pop_back();
    return  result;
}

/// <summary>
/// 把清单中的相对名称规范为资源 key
/// </summary>
static  String  resourceKey(const String& name)
{
    String  key =   normalizePath(name);
    while (key.size() >= 2 && key[0] == '.' && key[1] == '/')
        key.erase(0,2);
    while (!key.empty() && key[0] == '/')
        key.erase(0,1);
    return  key;
}

/// <summary>
/// 判断资源目录中的文件是否应被忽略(构建产物、临时文件、隐藏文件)
/// </summary>
static  bool    shouldSkipResourceFile(const String& fileName)
{
    if (fileName.empty() || fileName[0] == '.')
        return  true;

    const   String  ext =   fileExtension(fileName.c_str());
    static  const   char*   kSkipExts[] =
    {
        ".fers",".prrs",".cpp",".bak",".tmp",".temp",".swp",".orig",
        ".obj",".pdb",".ilk",".exp",".lib",".dll",".exe"
    };
    for (const char* skip : kSkipExts)
    {
        if (equalIgnoreCase(ext.c_str(),skip))
            return  true;
    }
    return  false;
}

/// <summary>
/// 以流式方式比较两个文件内容是否一致
/// </summary>
static  bool    filesEqual(const String& left,const String& right)
{
    FILE*   pa  =   openFileUtf8(left.c_str(),"rb");
    if (pa == nullptr)
        return  false;
    FILE*   pb  =   openFileUtf8(right.c_str(),"rb");
    if (pb == nullptr)
    {
        fclose(pa);
        return  false;
    }

    bool    equal   =   true;
    char    bufA[64 * 1024];
    char    bufB[64 * 1024];
    while (equal)
    {
        const   size_t  na  =   fread(bufA,1,sizeof(bufA),pa);
        const   size_t  nb  =   fread(bufB,1,sizeof(bufB),pb);
        if (na != nb || (na > 0 && memcmp(bufA,bufB,na) != 0))
            equal   =   false;
        if (na == 0)
            break;
    }
    fclose(pa);
    fclose(pb);
    return  equal;
}

/// <summary>
/// 提交临时文件:内容与目标一致时丢弃临时文件,否则替换目标
/// </summary>
static  bool    commitFile(const String& tmpFile,const String& dstFile,bool* replaced = nullptr)
{
    if (replaced != nullptr)
        *replaced =   false;
    std::error_code ec;
    const   fs::path    tmpPath =   toFsPath(tmpFile);
    const   fs::path    dstPath =   toFsPath(dstFile);
    if (fs::exists(dstPath,ec) && !ec && filesEqual(tmpFile,dstFile))
    {
        fs::remove(tmpPath,ec);
        return  true;
    }

    ec.clear();
    fs::rename(tmpPath,dstPath,ec);
    if (!ec)
    {
        if (replaced != nullptr)
            *replaced =   true;
        return  true;
    }

    /// 目标已存在时先删除再重命名(Windows 兼容)
    if (fs::exists(dstPath,ec))
        fs::remove(dstPath,ec);
    ec.clear();
    fs::rename(tmpPath,dstPath,ec);
    if (ec)
    {
        printf("commit file(%s) error: %s\n",dstFile.c_str(),ec.message().c_str());
        ec.clear();
        fs::remove(tmpPath,ec);
        return  false;
    }
    if (replaced != nullptr)
        *replaced =   true;
    return  true;
}

/// <summary>
/// 内容变化时才写入文本文件,避免无谓刷新时间戳
/// </summary>
static  bool    writeTextFileIfChanged(const String& fileName,const String& content,bool& changed)
{
    changed =   false;
    if (fs::exists(toFsPath(fileName)))
    {
        FileBuffer  old;
        if (readFile(fileName.c_str(),old))
        {
            const   size_t  oldLen  =   old.empty() ? 0 : old.size() - 1;
            if (oldLen == content.size()
                && (oldLen == 0 || memcmp(old.data(),content.data(),oldLen) == 0))
                return  true;
        }
    }

    const   String  tmpFile =   fileName + ".tmp";
    FILE*   file    =   openFileUtf8(tmpFile.c_str(),"w");
    if (file == nullptr)
    {
        printf("open file(%s) error !\n",tmpFile.c_str());
        return  false;
    }
    bool    ok  =   (fwrite(content.data(),1,content.size(),file) == content.size());
    if (fclose(file) != 0)
        ok  =   false;
    if (!ok)
    {
        std::error_code ec;
        fs::remove(toFsPath(tmpFile),ec);
        return  false;
    }
    bool    replaced    =   false;
    if (!commitFile(tmpFile,fileName,&replaced))
        return  false;
    changed =   replaced;
    return  true;
}

/// <summary>
/// 获取名称
/// </summary>
/// <param name="workPath">工作目录，用于提取资源相对名称</param>
/// <param name="rootPath">当前遍历的文件或目录</param>
/// <param name="doc">xml doc 对象</param>
/// <param name="parent">根节点</param>
bool    findFileToXML(const char* workPath,const char* rootPath,XMLDoc& doc,XMLNode* parent)
{
    if (workPath == nullptr || rootPath == nullptr || *rootPath == '\0')
        return  true;

    /// 统一去掉尾部目录分隔符,避免 filename() 返回空名称
    String          path    =   trimTrailingSeparators(rootPath);
    std::error_code ec;
    const   fs::path    fsPath  =   toFsPath(path);
    if (path.empty() || !fs::exists(fsPath,ec))
    {
        if (ec)
            printf("access path(%s) error: %s\n",rootPath,ec.message().c_str());
        else
            printf("path(%s) not found !\n",rootPath);
        return  false;
    }

    if(fs::is_directory(fsPath,ec))
    {
        if (ec)
        {
            printf("access path(%s) error: %s\n",path.c_str(),ec.message().c_str());
            return  false;
        }

        /// 目录名使用 filename(),stem() 会把带点目录的后缀误当作扩展名截断
        const   String  name        =   fsPath.filename().string();
        XMLNode*        nodePath    =   nullptr;
        XMLNode*        childParent =   parent;
        if (!name.empty())
        {
            nodePath    =   doc.allocate_node(rapidxml::node_element, "folder", 0);
            XMLAttr*    aPath   =   doc.allocate_attribute("path", doc.allocate_string(name.c_str()));
            nodePath->append_attribute(aPath);
            parent->append_node(nodePath);
            childParent =   nodePath;
        }

        /// 目录内容排序后再遍历，保证生成的资源文件稳定可复现
        ArrayString     children;
        ec.clear();
        fs::directory_iterator  it(fsPath,ec);
        if (ec)
        {
            printf("enumerate path(%s) error: %s\n",path.c_str(),ec.message().c_str());
            return  false;
        }
        for (fs::directory_iterator end; it != end; it.increment(ec))
        {
            if (ec)
                break;
            /// 跳过隐藏文件/隐藏目录(如 .git、.svn、编辑器临时目录)
            const   String  childName   =   it->path().filename().string();
            if (!childName.empty() && childName[0] == '.')
                continue;
            children.push_back(it->path().generic_string());
        }
        if (ec)
        {
            printf("enumerate path(%s) error: %s\n",path.c_str(),ec.message().c_str());
            return  false;
        }
        std::sort(children.begin(),children.end());

        bool    ok  =   true;
        for (const auto& file : children)
        {
            if (!findFileToXML(workPath,file.c_str(),doc,childParent))
                ok  =   false;
        }
        return  ok;
    }

    if (shouldSkipResourceFile(getFileName(path)))
        return  true;

    XMLNode*    nodeFile    =   doc.allocate_node(rapidxml::node_element,"file", 0);
    String      pName       =   getFileName(path);
    XMLAttr*    aFileName   =   doc.allocate_attribute("input",doc.allocate_string(pName.c_str()));

    String      relPath     =   getRelPath(workPath,path.c_str());
    if (relPath.empty())
        relPath =   path;
    XMLAttr*    aName       =   doc.allocate_attribute("name",doc.allocate_string(relPath.c_str()));
    nodeFile->append_attribute(aName);
    nodeFile->append_attribute(aFileName);
    parent->append_node(nodeFile);
    return  true;
}

struct  Header
{
    std::string     _srcFileName;
    std::string     _declareDataLenVar;
    std::string     _declareDataVar;

    std::string     _declareDataName;
    std::string     _declareDataLenName;
};

using   Headers =   std::vector<Header>;

/// <summary>
/// 转义生成 C++ 字符串字面量中的特殊字符
/// </summary>
static  String  escapeCppString(const String& text)
{
    String  result;
    result.reserve(text.size() + 8);
    for (char ch : text)
    {
        switch (ch)
        {
        case '\\':  result += "\\\\";   break;
        case '"':   result += "\\\"";   break;
        case '\n':  result += "\\n";    break;
        case '\r':  result += "\\r";    break;
        case '\t':  result += "\\t";    break;
        default:    result += ch;       break;
        }
    }
    return  result;
}

void    outFileBody(const char* className,FILE* file,const Headers& headers)
{
    if (file == nullptr)
        return;

    const   String  clsName =   std::string("CLASS_") + className;

    std::string     res;
    res +=  "\n";
    res +=  "/// helper function !\n";
    res +=  "/// \n";
    res +=  "/// comments\n";
    res +=  "namespace FE\n";
    res +=  "{\n";
    res +=  "   class   " + clsName + "\n";
    res +=  "   {\n";
    res +=  "   public:\n";
    res +=  "       " + clsName + "()\n";
    res +=  "       {\n";
    for (const auto& h : headers)
    {
        res +=  "            FE::FEAssetsMgr::instance().addBuffer(\"";
        res +=  escapeCppString(h._srcFileName);
        res +=  "\",";
        res +=  h._declareDataName;
        res +=  ",";
        res +=  h._declareDataLenName;
        res +=  ",false);\n\n";
    }
    res +=  "       }\n";
    res +=  "   };\n";
    res +=  "   static  "   +   clsName + "    _" + className + ";\n";
    res +=  "}\n";
    fputs(res.c_str(),file);
}
void    outFileHeader(FILE* file)
{
    if (file == nullptr)
        return;

    /// 不写入生成时间,保证内容可复现且无变化时不会触发下游重编译
    fputs("/// tool.resource.cc Compiler V1.0.0.0\n", file);
    fputs("/// tool.resource.cc Copyright 2018-2026 FE Inc All rights reserved !\n", file);
    fputs("/// Warning! All changes made in this file will be lost!\n", file);

    fputs("\n", file);
    fputs("#include \"../inc/FEAssetsMgr.h\"\n", file);
#ifdef _MSC_VER
    fputs("#pragma warning(push)\n", file);
    fputs("#pragma warning(disable:4828)\n", file);
#endif


    fputs("\n\n", file);
    
}

void    outFileTrail(FILE* file)
{
    if (file == nullptr)
        return;
#ifdef _MSC_VER
    fputs("#pragma warning(pop)\n", file);
#endif
}

/// <summary>
/// 字节到十六进制文本的查找表，避免逐字节 snprintf 的开销
/// </summary>
struct  HexTable
{
    char    _text[256][6];
    HexTable()
    {
        for (int i = 0; i < 256; ++i)
            snprintf(_text[i],sizeof(_text[i]),"0x%02x,",i);
    }
};

static  const   HexTable&   hexTable()
{
    static  HexTable    table;
    return  table;
}

/// <summary>
/// 检查同一个输出单元内是否存在重复资源 key
/// </summary>
static  bool    findDuplicateKey(const Headers& headers,String& dupKey)
{
    std::set<String>    keys;
    for (const auto& h : headers)
    {
        if (!keys.insert(h._srcFileName).second)
        {
            dupKey  =   h._srcFileName;
            return  true;
        }
    }
    return  false;
}

/// <summary>
/// 编译单个资源文件，生成字节数组源码并登记到 header
/// </summary>
/// <param name="srcFile">源文件路径</param>
/// <param name="dstFile">输出文件路径，仅 pDstFile 为空时使用</param>
/// <param name="dstName">数据变量名，会自动转换为合法标识符</param>
/// <param name="sName">资源名称，注册到 FEAssetsMgr 的 key</param>
/// <param name="header">输出的登记信息</param>
/// <param name="pDstFile">汇总输出文件，为空时单独输出到 dstFile</param>
/// <returns>成功返回 true</returns>
bool    compile( const char* srcFile
                ,const char* dstFile
                ,const char* dstName
                ,const char* sName
                ,Header&     header
                ,FILE*       pDstFile = nullptr)
{
    FileBuffer  buffer;
    if (!readFile(srcFile,buffer))
        return  false;
    printf("start compile file(%s) !\n",srcFile);

    const   size_t  nLen    =   buffer.size() - 1;

    String  legalName   =   dstName;
    replaceDot(legalName);

    const   String  outDataName     =   std::string("_") + legalName;
    const   String  outDataLenName  =   outDataName + "_len";

    /// _len 使用 unsigned int,超过上限时直接失败,避免隐式截断
    if (nLen > static_cast<size_t>(std::numeric_limits<unsigned int>::max()))
    {
        printf("resource file(%s) is too large: %llu bytes !\n",srcFile,
               static_cast<unsigned long long>(nLen));
        return  false;
    }

    header._declareDataLenVar   =   "   unsigned int    " + outDataLenName + ";";
    header._declareDataVar      =   "   unsigned char   " + outDataName + "[];";
    header._declareDataName     =   outDataName;
    header._declareDataLenName  =   outDataLenName;
    header._srcFileName         =   sName;

    /// 如果有输入文件，则使用
    FILE*   pOutFile    =   pDstFile;
    const   bool    bOwnFile    =   (pOutFile == nullptr);
    String          outFileName;
    String          tmpFileName;
    if (bOwnFile)
    {
        outFileName =   String(srcFile) + std::string(".cpp");
        if (dstFile != nullptr && strlen(dstFile) >= 3)
            outFileName =   dstFile;
        tmpFileName =   outFileName + ".tmp";
        pOutFile    =   openFileUtf8(tmpFileName.c_str(), "wt+");
        if (pOutFile == nullptr)
        {
            printf("open file(%s) error !\n",tmpFileName.c_str());
            return  false;
        }
        outFileHeader(pOutFile);
    }

    /// 流式输出,避免为每个资源构造数倍大小的临时字符串
    bool    writeOk =   true;
    auto    writeText   =   [&](const char* text)
    {
        if (writeOk && text != nullptr && fputs(text,pOutFile) == EOF)
            writeOk =   false;
    };

    writeText("namespace  FE\n");
    writeText("{\n");
    const   String  lenLine =   "   unsigned int    " + outDataLenName + "      =   " + std::to_string(nLen) + ";\n";
    writeText(lenLine.c_str());
    const   String  varLine =   "   unsigned char   " + outDataName + "[]    =   \n";
    writeText(varLine.c_str());
    writeText("   { \n");
    writeText("       ");

    const   HexTable&   hex =   hexTable();
    String              line;
    line.reserve(64 * 5 + 1);
    for (size_t i = 0; i < nLen + 1; ++i)
    {
        if (i && i % 64 == 0)
        {
            writeText(line.c_str());
            line.clear();
            writeText("\n       ");
        }
        line.append(hex._text[static_cast<unsigned char>(buffer[i])],5);
    }
    writeText(line.c_str());
    writeText("\n   };\n};\n");
    /// pDstFile == nullptr 则说明 pOutFile 是自建的，需要关闭并提交，否则由调用方管理
    if (bOwnFile)
    {
        Headers     headers;
        headers.push_back(header);
        outFileBody(legalName.c_str(),pOutFile,headers);
        outFileTrail(pOutFile);
        if (ferror(pOutFile))
            writeOk =   false;
        if (fclose(pOutFile) != 0)
            writeOk =   false;
        pOutFile    =   nullptr;
        if (writeOk)
            writeOk =   commitFile(tmpFileName,outFileName);
        if (!writeOk)
        {
            std::error_code ec;
            fs::remove(toFsPath(tmpFileName),ec);
        }
    }
    if (!writeOk)
    {
        printf("write file(%s) error !\n",srcFile);
        return  false;
    }
    printf("end compile file(%s) !\n",srcFile);
    return  true;
}


std::string     toClassBody(const Headers& headers)
{
    size_t          index   =   0;
    std::string     clsStr  =   "";
    clsStr += "#include \"../inc/FEAssetsMgr.h\"\n";
    clsStr += "namespace FE\n";
    clsStr += "{\n";
    for (size_t i = 0; i < headers.size(); ++i)
    {
        clsStr += "    extern  ";
        clsStr += headers[i]._declareDataLenVar;
        clsStr += "\n";
        clsStr += "    extern  ";
        clsStr += headers[i]._declareDataVar;
        clsStr += "\n";
        clsStr += "\n";
    }
 
    clsStr += "    FEAssetsMgr::FEAssetsMgr()\n";
    clsStr += "    {\n";
    for (auto itr = headers.begin(); itr != headers.end(); ++itr)
    {
        if (index == 0)
        {
            clsStr += "        Resource  res;\n";
            ++index;
        }
        clsStr += "        res._data                =   ";
        clsStr += itr->_declareDataName;
        clsStr += ";\n";
        clsStr += "        res._dataLen             =   ";
        clsStr += itr->_declareDataLenName;
        clsStr += ";\n";
        clsStr += "        res._name                =   ";
        clsStr += "\"";
        clsStr += itr->_srcFileName;
        clsStr += "\";";
        clsStr += "\n";
        clsStr += "        _resource[res._name]     =   res;\n";
        clsStr += "\n";
    }
    clsStr += "    }\n";
    clsStr += "    FEAssetsMgr&    FEAssetsMgr::instance()\n";
    clsStr += "    {\n";
    clsStr += "         static   FEAssetsMgr _resource;\n";
    clsStr += "         return   _resource;\n";
    clsStr += "     }\n";
    clsStr += "     const   FEAssetsMgr::Resource*  FEAssetsMgr::getResource(const char* fileName)\n";
    clsStr += "     {\n";
    clsStr += "         auto    itr = _resource.find(fileName);\n";
    clsStr += "         if (itr != _resource.end())\n";
    clsStr += "             return  &itr->second;\n";
    clsStr += "         else\n";
    clsStr += "             return  nullptr;\n";
    clsStr += "       }\n";
    clsStr += "};\n";
    return  clsStr;

}

std::string     toClass()
{
    std::string     clsStr  =   "";
    clsStr  +=  "#include   <map>\n";
    clsStr  +=  "#include   <string>\n";
    clsStr  +=  "namespace  FE\n";
    clsStr  +=  "{\n";
    clsStr  +=  "   class   FEAssetsMgr\n";
    clsStr  +=  "   {\n";
    clsStr  +=  "   public:\n";
    clsStr  +=  "       struct  Resource\n";
    clsStr  +=  "       {\n";
    clsStr  +=  "           size_t      _dataLen;\n";
    clsStr  +=  "           const void* _data;\n";
    clsStr  +=  "           std::string _name;\n";
    clsStr  +=  "       };\n";
    clsStr  +=  "       using   MapResource = std::map<std::string, Resource>;\n";
    clsStr  +=  "   protected:\n";
    clsStr  +=  "       MapResource _resource;\n";
    clsStr  +=  "   public:\n";
    clsStr  +=  "       static   FEAssetsMgr&    instance();\n";
    clsStr  +=  "   public:\n";
    clsStr  +=  "       FEAssetsMgr();\n\n";  
    clsStr  +=  "       /// query interface for resource \n";
    clsStr  +=  "       const   Resource*   getResource(const char* fileName);\n";
    clsStr  +=  "   };\n";
    clsStr  +=  "};\n";
    return  clsStr;
}

bool    procNode(
                XMLNode*            node
                ,const std::string& rootDir
                ,const std::string& workPath
                ,const std::string& resFile
                ,Headers&           headers
                ,FILE*              pOutFile)
{
    if (node == nullptr)
        return  true;

    XMLNode* child  =   node->first_node();
    if (child)
    {
        /// path 属性属于当前节点，循环外只取一次
        XMLAttr*    pPath   =   node->first_attribute("path");
        std::string path    =   workPath;
        if (pPath && pPath->value() != nullptr && pPath->value()[0] != '\0')
        {
            if (!path.empty() && path.back() != '/' && path.back() != '\\')
                path    +=  "/";
            path    +=  pPath->value();
        }

        bool    ok  =   true;
        for ( ; child ; child = child->next_sibling())
        {
            if (!procNode(child, rootDir,path, resFile, headers, pOutFile))
                ok  =   false;
        }
        return  ok;
    }

    XMLAttr*    aInput  =   node->first_attribute("input");
    if (aInput == nullptr || aInput->value() == nullptr || aInput->value()[0] == '\0')
        return  true;       /// 空目录等非文件节点

    std::string srcFile =   workPath;
    if (!srcFile.empty() && srcFile.back() != '/' && srcFile.back() != '\\')
        srcFile +=  "/";
    srcFile +=  aInput->value();

    std::error_code ec;
    if (!fs::exists(toFsPath(srcFile),ec) || ec)
    {
        printf("resource file(%s) not found or inaccessible !\n",srcFile.c_str());
        return  false;
    }

    /// 优先使用清单中已经算好的相对名称,避免依赖 folder path 拼装
    std::string sName;
    XMLAttr*    aName   =   node->first_attribute("name");
    if (aName && aName->value() != nullptr)
        sName   =   resourceKey(aName->value());
    if (sName.empty())
    {
        const   char*   relPath =   getRelPath(rootDir,srcFile.c_str());
        if (relPath != nullptr && *relPath != '\0')
            sName   =   resourceKey(relPath);
    }
    if (sName.empty())
        sName   =   getFileName(srcFile);
    if (sName.empty())
        sName   =   aInput->value();

    std::string dstNames    =   srcFile;

    replacePath(dstNames);
    replaceDot(dstNames);

    Header      header;
    if (pOutFile)
    {
        fputs("\n\n", pOutFile);
        fputs("/// ", pOutFile);
        fputs(srcFile.c_str(), pOutFile);
        fputs("\n", pOutFile);

        if(compile( srcFile.c_str()
                ,resFile.c_str()
                ,dstNames.c_str()
                ,sName.c_str()
                ,header
                ,pOutFile
            ))
        {
            headers.push_back(header);
            return  true;
        }
        return  false;
    }

    const   std::string     dstFile =   srcFile + std::string(".cpp");
    if(compile( srcFile.c_str()
            ,dstFile.c_str()
            ,dstNames.c_str()
            ,sName.c_str()
            ,header
            ,nullptr
            ))
    {
        headers.push_back(header);
        return  true;
    }
    return  false;
}

bool    processXML(
     const char* workPath
    ,const char* ccPath
    ,const char* srcFile
    ,const char* outFile
    ,Headers& headers)
{
    FileBuffer  buffer;
    if (!readFile(srcFile,buffer))
        return  false;

    std::string     className   =   getFileName(srcFile);
    replaceDot(className);

    if (outFile == nullptr)
    {
        printf("output file is empty !\n");
        return  false;
    }

    FILE*       pOutFile    =   nullptr;
    String      tmpFile;
    bool        compiled    =   true;
    try
    {
        XMLDoc      doc;
        doc.parse<0>(buffer.data());
        XMLNode*    rootNode =   doc.first_node();
        if (rootNode == 0)
        {
            printf("parse file(%s) failed!\n",srcFile);
            return false;
        }
        /// $Work,$This
        XMLAttr*        pDataPath   =   rootNode->first_attribute("dataPath");
        XMLAttr*        pSingleOut  =   rootNode->first_attribute("singleOut");

        std::string     dataPath;
        if (pDataPath == 0 || strcmp(pDataPath->value(),"$Work") == 0)
            dataPath    =   workPath;
        else if (strcmp(pDataPath->value(),"$This") == 0)
            dataPath    =   ccPath;
        else
            dataPath    =   pDataPath->value();

        if (pSingleOut && atoi(pSingleOut->value()) != 0)
        {
            tmpFile =   String(outFile) + ".tmp";
            pOutFile    =   openFileUtf8(tmpFile.c_str(),"w+");
            if (pOutFile == nullptr)
            {
                printf("open file(%s) error !\n",tmpFile.c_str());
                return  false;
            }
            outFileHeader(pOutFile);
        }

        XMLNode*    nodeFile    =   rootNode->first_node();

        for ( ; nodeFile; nodeFile = nodeFile->next_sibling())
        {
            if (!procNode(nodeFile,dataPath,dataPath,outFile,headers,pOutFile))
                compiled    =   false;
        }
        if (pOutFile)
        {
            String  dupKey;
            if (findDuplicateKey(headers,dupKey))
            {
                printf("duplicate resource key(%s) in %s !\n",dupKey.c_str(),srcFile);
                compiled    =   false;
            }
            outFileBody(className.c_str(),pOutFile,headers);
            outFileTrail(pOutFile);
            if (ferror(pOutFile))
                compiled    =   false;
            if (fclose(pOutFile) != 0)
                compiled    =   false;
            pOutFile    =   nullptr;
            if (compiled)
                compiled    =   commitFile(tmpFile,outFile);
            if (!compiled)
            {
                std::error_code ec;
                fs::remove(toFsPath(tmpFile),ec);
            }
        }

        if (compiled)
            printf("compile finished !\n");
        else
            printf("compile failed: %s\n",srcFile);
    }
    catch (const std::exception& exc)
    {
        printf("XML Parse Exception(%s): %s\n",srcFile,exc.what());
        if (pOutFile)
            fclose(pOutFile);
        if (!tmpFile.empty())
        {
            std::error_code ec;
            fs::remove(toFsPath(tmpFile),ec);
        }
        return  false;
    }
    return  compiled;
}


bool    processQRC(
     const char* workPath
    ,const char* ccPath
    ,const char* srcFileName
    ,const char* dstFile
    ,Headers& headers)
{
    (void)ccPath;
    (void)workPath;

    FileBuffer  buffer;
    if (!readFile(srcFileName,buffer))
        return  false;

    std::string     className   =   srcFileName;
    replaceDot(className);

    /// 已注册的资源 key,用于检测重复(重复会导致同名符号与重复注册)
    std::set<std::string>   usedKeys;
    bool    bSuccess    =   true;

    if (dstFile == nullptr)
    {
        printf("output file is empty !\n");
        return  false;
    }

    FILE*       pOutFile    =   nullptr;
    String      tmpFile;
    try
    {
        XMLDoc      doc;
        doc.parse<0>(buffer.data());
        XMLNode*    rootNode =   doc.first_node();
        if (rootNode == 0)
        {
            printf("parse file(%s) failed!\n",srcFileName);
            return false;
        }
        if (strcmp(rootNode->name(),"RCC") != 0)
        {
            printf("parse file(%s) failed! root element must be <RCC>, actual is <%s>\n",
                    srcFileName,rootNode->name());
            return  false;
        }
        std::string     path        =   filePath(srcFileName);

        tmpFile     =   String(dstFile) + ".tmp";
        pOutFile    =   openFileUtf8(tmpFile.c_str(),"w+");
        if (pOutFile == nullptr)
        {
            printf("open file(%s) error !\n",tmpFile.c_str());
            return  false;
        }
        outFileHeader(pOutFile);

        for (XMLNode* nodeQRC  =   rootNode->first_node("qresource")
                    ; nodeQRC  ; nodeQRC  =   nodeQRC->next_sibling("qresource"))
        {
            /// prefix 缺省为 "/"
            XMLAttr*    aPrefix =   nodeQRC->first_attribute("prefix");
            std::string prefix  =   aPrefix ? aPrefix->value() : "/";
            /// qresource 级别的语言
            XMLAttr*    aRCLang =   nodeQRC->first_attribute("lang");
            std::string rcLang  =   aRCLang ? trim(aRCLang->value()) : "";

            for (XMLNode* nodeFile  =   nodeQRC->first_node("file")
                        ; nodeFile  ; nodeFile  =   nodeFile->next_sibling("file"))
            {
                /// <file> 的文本内容就是磁盘相对路径(可能跨行,需 trim)
                std::string fileText    =   trim(nodeFile->value());
                if (fileText.empty())
                {
                    printf("qrc file(%s): <file> without path, skipped!\n",srcFileName);
                    bSuccess    =   false;
                    continue;
                }
                /// alias 优先作为资源名
                XMLAttr*    aAlias  =   nodeFile->first_attribute("alias");
                std::string alias   =   aAlias ? trim(aAlias->value()) : "";
                /// file 级别的 lang 优先于 qresource 级别
                XMLAttr*    aFileLang =   nodeFile->first_attribute("lang");
                std::string lang    =   aFileLang ? trim(aFileLang->value()) : rcLang;

                std::string key     =   qrcKey(prefix, alias.empty() ? fileText : alias);
                /// <summary>
                /// FEAssetsMgr 以字符串为唯一 key,无法表达同一资源的多语言版本,
                /// 这里在 key 末尾追加 "@lang" 加以区分
                /// </summary>
                if (!lang.empty())
                    key += "@" + lang;

                if (usedKeys.count(key) > 0)
                {
                    printf("qrc file(%s): duplicate resource key(%s), skipped!\n",srcFileName,key.c_str());
                    bSuccess    =   false;
                    continue;
                }
                usedKeys.insert(key);

                std::string srcFile =   path + "/" + fileText;

                replacePath(srcFile);

                /// 符号名基于完整 key,保证不同 prefix/目录下的同名文件不冲突
                std::string dstNames =   key + std::string(".cpp");
                replacePath(dstNames);
                replaceDot(dstNames);

                fputs("\n\n", pOutFile);
                fputs("/// ", pOutFile);
                fputs(srcFile.c_str(), pOutFile);
                fputs("\n", pOutFile);

                Header      header;
                if(compile(srcFile.c_str(),dstFile,dstNames.c_str(),key.c_str(),header,pOutFile))
                {
                    headers.push_back(header);
                }
                else
                {
                    bSuccess    =   false;
                }
            }
        }

        outFileBody(className.c_str(),pOutFile,headers);
        outFileTrail(pOutFile);
        if (ferror(pOutFile))
            bSuccess    =   false;
        if (fclose(pOutFile) != 0)
            bSuccess    =   false;
        pOutFile    =   nullptr;
        if (bSuccess)
            bSuccess    =   commitFile(tmpFile,dstFile);
        if (!bSuccess)
        {
            std::error_code ec;
            fs::remove(toFsPath(tmpFile),ec);
        }
        if (bSuccess)
            printf("compile finished !\n");
    }
    catch (const std::exception& exc)
    {
        printf("XML Parse Exception(%s): %s\n",srcFileName,exc.what());
        if (pOutFile)
            fclose(pOutFile);
        if (!tmpFile.empty())
        {
            std::error_code ec;
            fs::remove(toFsPath(tmpFile),ec);
        }
        return  false;
    }
    return  bSuccess;
}

/// <summary>
/// 程序入口
/// </summary>
/// <param name="argc">参数个数</param>
/// <param name="argv">参数列表</param>
/// <returns>0 成功，非 0 失败</returns>
int     main(int argc,char** argv)
{
    CMDLine::Parser a;
    /// 工作目录，用来提取资源名称使用
    /// 例如工作目录是: c:/xx/yy/zz/ww,如果 文件如果是 c:/xx/yy/zz/ww/xyz/tt.xx
    /// 提取结果是: xyz/tt.xx
    a.add<std::string>("work",  'w',    "work dir",         true,       "");
    /// 模式: 文件夹，fers文件,qrc
    a.add<std::string>("mode",  'm',    "dir,fers,qrc",     true,       "");
    /// 输入，文件夹，或者文件
    a.add<std::string>("in",    'i',    "src file",         true,       "");
    /// 输出fers资源文件(xml)格式描述,如果不指定则使用默认值
    a.add<std::string>("fers",  'f',    "fers file",        false,      "");
    /// 输出,cpp文件
    a.add<std::string>("out",   'o',    "cpp file",         false,      "");
    
    bool ok = a.parse(argc, argv);

    if (!ok)
    {
        std::cerr << a.error_full() << a.usage();
        return 1;
    }

    /// 1:是工作目录，重要，定位资源的位置
    /// 2:输入文件信息
    /// 3 -out
    /// 4 输出的文件
    
    Headers         headers;
    /// 编译器的路径
    std::string     ccPath  =   (argc > 0 && argv[0] != nullptr) ? argv[0] : "";
                    ccPath  =   filePath(ccPath);
    
    /// 工作目录
    std::string     workPath    =   a.get<std::string>("work");
    std::string     packPath    =   a.get<std::string>("in");
    std::string     mode        =   a.get<std::string>("mode");
    std::string     fersFile    =   a.get<std::string>("fers");
    std::string     outDefine   =   a.get<std::string>("out");
    
    std::string     srcFile     =   packPath;
    std::string     outFile     =   outDefine;

    if (fersFile.empty())
        fersFile =   srcFile + ".fers";

    if (outFile.empty())
        outFile =   fersFile + ".cpp";

    replacePath(ccPath);
    replacePath(workPath);
    replacePath(packPath);
    replacePath(srcFile);
    replacePath(outFile);

    /// 文件夹
    if (mode == "dir")
    {
        /// 遍历文件生成资源文件
        printf("Gen Resource File\n");
        std::error_code ec;
        if (!fs::is_directory(toFsPath(packPath),ec) || ec)
        {
            printf("input path(%s) is not a directory !\n",packPath.c_str());
            return 1;
        }
        XMLDoc      doc;
        XMLNode*    xmlinfo =   doc.allocate_node(rapidxml::node_pi, "xml version='1.0' encoding='gb2312'");

        XMLNode*    root    =   doc.allocate_node(rapidxml::node_element, "root", 0);
      
        doc.append_node(xmlinfo);
        doc.append_node(root);
        
        XMLAttr*    aDataPath   =   doc.allocate_attribute("dataPath",  doc.allocate_string(workPath.c_str()));
        XMLAttr*    aOutPath    =   doc.allocate_attribute("outPath",   "");
        XMLAttr*    aSingleOut  =   doc.allocate_attribute("singleOut", "1");

        root->append_attribute(aDataPath);
        root->append_attribute(aOutPath);
        root->append_attribute(aSingleOut);

        if (!findFileToXML(workPath.c_str(),packPath.c_str(),doc,root))
            return 1;

        std::string xmlResult;
        rapidxml::print(std::back_inserter(xmlResult), doc);

        if (!makeDir(filePath(fersFile)))
            return 1;

        bool    changed =   false;
        if (!writeTextFileIfChanged(fersFile,xmlResult,changed))
        {
            printf("Save %s error !\n",fersFile.c_str());
            return 1;
        }
        printf("Save... %s %s\n",fersFile.c_str(),changed ? "" : "(unchanged)");

        if (!outDefine.empty())
        {
            printf("parse %s \n",fersFile.c_str());
            if (!processXML(workPath.c_str(), ccPath.c_str(), fersFile.c_str(), outFile.c_str(),headers))
                return 1;
        }
        return  0;
    }

    if (mode =="qrc")
    {
        printf("parse %s \n",srcFile.c_str());
        return  processQRC(workPath.c_str(), ccPath.c_str(), srcFile.c_str(), outFile.c_str(),headers) ? 0 : 1;
    }

    if (mode =="fers")
    {
        printf("parse %s \n",srcFile.c_str());
        return  processXML(workPath.c_str(), ccPath.c_str(), srcFile.c_str(), outFile.c_str(),headers) ? 0 : 1;
    }

    printf("unknown mode(%s), support: dir,fers,qrc\n",mode.c_str());
    std::cerr << a.usage();
    return  1;
}
