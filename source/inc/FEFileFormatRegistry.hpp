#pragma     once
#include    <cassert>
#include    <cctype>
#include    "FEContext.hpp"

namespace   FE
{
    /// <summary>
    /// 文件格式注册表:
    ///   1. 数据存放在 FEContext 内,本类只是注册与查询的入口,按需在栈上构造
    ///   2. 扩展名不区分大小写,带不带 '.' 都可以
    ///   3. 用于"这个文件能不能打开"这类判断,避免调用方写死格式列表
    /// </summary>
    class   FE_API  FEFileFormatRegistry
    {
    public:
        using   FormatMap   =   FEKeyValues<String,FEFileFormat>;
    public:
        /// <summary>
        /// 构造注册表入口,仅持有上下文引用,不复制格式表
        /// </summary>
        /// <param name="ctx">上下文,读取器/写入器表存放在其中</param>
        explicit FEFileFormatRegistry(FEContext& ctx)
            : _ctx(ctx)
        {}
    public:
        /// <summary>
        /// 注册读取器,重复注册在 Debug 下断言
        /// </summary>
        /// <param name="fmt">待注册的读取器格式</param>
        void    addReader(const FEFileFormat& fmt)
        {
            assert(_ctx._readers.isExist(fmt.toString()) == nullptr);
            _ctx._readers.add(fmt.toString(),fmt);
        }
        /// <summary>
        /// 注册写入器,重复注册在 Debug 下断言
        /// </summary>
        /// <param name="fmt">待注册的写入器格式</param>
        void    addWriter(const FEFileFormat& fmt)
        {
            assert(_ctx._writers.isExist(fmt.toString()) == nullptr);
            _ctx._writers.add(fmt.toString(),fmt);
        }
        /// <summary>
        /// 按注册键(fmt.toString())查询读取器格式
        /// </summary>
        /// <param name="key">注册键,即 FEFileFormat::toString() 的结果</param>
        /// <param name="fmt">查询成功时写入匹配到的格式</param>
        /// <returns>true 表示已注册</returns>
        bool    queryReader(const String& key,FEFileFormat& fmt) const
        {
            const   FEFileFormat*   result  =   _ctx._readers.isExist(key);
            if (result == nullptr)
                return  false;
            fmt =   *result;
            return  true;
        }
        /// <summary>
        /// 按注册键(fmt.toString())查询写入器格式
        /// </summary>
        /// <param name="key">注册键,即 FEFileFormat::toString() 的结果</param>
        /// <param name="fmt">查询成功时写入匹配到的格式</param>
        /// <returns>true 表示已注册</returns>
        bool    queryWriter(const String& key,FEFileFormat& fmt) const
        {
            const   FEFileFormat*   result  =   _ctx._writers.isExist(key);
            if (result == nullptr)
                return  false;
            fmt =   *result;
            return  true;
        }
        /// <summary>
        /// 已注册的读取器/写入器格式表,例如用于组装打开文件对话框的过滤器
        /// </summary>
        /// <returns>读取器格式表引用</returns>
        inline  const   FormatMap&  readerFormats() const
        {
            return  _ctx._readers;
        }
        /// <summary>
        /// 已注册的写入器格式表,例如用于组装保存文件对话框的过滤器
        /// </summary>
        /// <returns>写入器格式表引用</returns>
        inline  const   FormatMap&  writerFormats() const
        {
            return  _ctx._writers;
        }
        /// <summary>
        /// 是否注册了可读取该扩展名的读取器
        /// </summary>
        /// <param name="ext">扩展名,带不带 '.' 均可</param>
        /// <returns>true 表示存在对应读取器</returns>
        inline  bool    supportReader(const String& ext) const
        {
            return  reader(ext) != nullptr;
        }
        /// <summary>
        /// 是否注册了可写出该扩展名的写入器
        /// </summary>
        /// <param name="ext">扩展名,带不带 '.' 均可</param>
        /// <returns>true 表示存在对应写入器</returns>
        inline  bool    supportWriter(const String& ext) const
        {
            return  writer(ext) != nullptr;
        }
        /// <summary>
        /// 按扩展名取读取器格式,未注册返回 nullptr
        /// </summary>
        /// <param name="ext">扩展名,带不带 '.' 均可</param>
        /// <returns>匹配到的格式指针,未注册返回 nullptr</returns>
        inline  const   FEFileFormat*  reader(const String& ext) const
        {
            return  find(_ctx._readers,ext);
        }
        /// <summary>
        /// 按扩展名取写入器格式,未注册返回 nullptr
        /// </summary>
        /// <param name="ext">扩展名,带不带 '.' 均可</param>
        /// <returns>匹配到的格式指针,未注册返回 nullptr</returns>
        inline  const   FEFileFormat*  writer(const String& ext) const
        {
            return  find(_ctx._writers,ext);
        }
        /// <summary>
        /// 已注册的可读扩展名,例如 {".fepj",".gltf",".glb"}
        /// </summary>
        /// <returns>读取器支持的全部扩展名列表</returns>
        inline  Strings readerExtensions() const
        {
            return  extensions(_ctx._readers);
        }
        /// <summary>
        /// 已注册的可写扩展名列表
        /// </summary>
        /// <returns>写入器支持的全部扩展名列表</returns>
        inline  Strings writerExtensions() const
        {
            return  extensions(_ctx._writers);
        }
        /// <summary>
        /// 已注册的可读扩展名拼成的提示文本,例如 ".fepj .gltf .glb"
        /// </summary>
        /// <param name="separator">扩展名之间的分隔符</param>
        /// <returns>拼接后的提示文本</returns>
        inline  String  readerExtensionsText(const String& separator = " ") const
        {
            return  join(readerExtensions(),separator);
        }
        /// <summary>
        /// 已注册的可写扩展名拼成的提示文本
        /// </summary>
        /// <param name="separator">扩展名之间的分隔符</param>
        /// <returns>拼接后的提示文本</returns>
        inline  String  writerExtensionsText(const String& separator = " ") const
        {
            return  join(writerExtensions(),separator);
        }
    protected:
        /// <summary>
        /// 扩展名归一化:去掉空白,补 '.' 前缀
        /// </summary>
        /// <param name="ext">原始扩展名</param>
        /// <returns>归一化后的扩展名,空输入返回空串</returns>
        static  String  normalize(const String& ext)
        {
            String  target;
            for (char c : ext)
            {
                if (!isspace((unsigned char)c))
                    target.push_back(c);
            }
            if (!target.empty() && target.front() != '.')
                target.insert(target.begin(),'.');
            return  target;
        }
        /// <summary>
        /// 在格式表中按扩展名查找,不区分大小写
        /// </summary>
        /// <param name="store">读取器或写入器格式表</param>
        /// <param name="ext">扩展名,带不带 '.' 均可</param>
        /// <returns>匹配到的格式指针,未找到返回 nullptr</returns>
        static  const   FEFileFormat*  find(const FormatMap& store,const String& ext)
        {
            const   String  target  =   normalize(ext);
            if (target.empty())
                return  nullptr;
            for (const auto& it : store.data())
            {
                if (_stricmp(it.second.ext(),target.c_str()) == 0)
                    return  &it.second;
            }
            return  nullptr;
        }
        /// <summary>
        /// 取出格式表中所有已注册的扩展名
        /// </summary>
        /// <param name="store">读取器或写入器格式表</param>
        /// <returns>扩展名列表</returns>
        static  Strings extensions(const FormatMap& store)
        {
            Strings result;
            for (const auto& it : store.data())
                result.push_back(it.second.ext());
            return  result;
        }
        /// <summary>
        /// 用指定分隔符拼接字符串列表
        /// </summary>
        /// <param name="values">待拼接的字符串列表</param>
        /// <param name="separator">元素之间的分隔符</param>
        /// <returns>拼接后的字符串</returns>
        static  String  join(const Strings& values,const String& separator)
        {
            String  text;
            for (size_t i = 0; i < values.size(); ++i)
            {
                if (i != 0)
                    text  +=  separator;
                text  +=  values[i];
            }
            return  text;
        }
    protected:
        /// <summary>
        /// 上下文引用,格式表实际存放在其中
        /// </summary>
        FEContext&  _ctx;
    };
}

