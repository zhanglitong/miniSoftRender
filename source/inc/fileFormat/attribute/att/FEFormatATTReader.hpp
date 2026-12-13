#pragma     once
#include    "../../../FEStreamReader.hpp"
#include    "../../../FEReaderHelper.hpp"
#include    "../../../FEProperty.hpp"
#include    "../../../FEEncoding.hpp"
#include    "../../../node/FENode.hpp"
#include    "FEFormatATT.hpp"
#include    <unordered_map>
#include    <cstring>

namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatATTReader,"{6F1C4A2D-8B3E-4D7A-9C21-5E8F0B7D4A61}");

    /// <summary>
    /// AVEVA/CADC RVM 属性文件(.att)读取器。
    /// 文本格式,每条记录以 "NEW 名称" 开始、以 "END" 结束,记录体内为 "键:= 值";
    /// 缩进只是排版,记录之间通过 NEW/END 描述层级。
    /// 解析结果为一组 FEProperty(code 为记录名),调用 attach 按 FENode 名称
    /// 挂接为节点组件。文件通常以本地 ANSI 编码(中文为 GBK)保存,读取时转 UTF-8。
    /// </summary>
    class   FEFormatATTReader :public FEStreamReader
    {
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatATTReader)
    public:
        /// <summary>
        /// 构造函数, 绑定读取上下文
        /// </summary>
        /// <param name="ctx">读取上下文(提供内存分配、进度与取消控制)</param>
        FEFormatATTReader(FEContext& ctx)
            :FEStreamReader(ctx)
        {}
        /// <summary>
        /// 拷贝构造函数
        /// </summary>
        /// <param name="other">被拷贝的读取器</param>
        FEFormatATTReader(const FEFormatATTReader& other)
            :FEStreamReader(other)
        {}
        /// <summary>
        /// 组件支持的格式数组
        /// </summary>
        /// <returns>本读取器注册的格式描述数组(.att/.ATT)</returns>
        virtual Formats formats() const override
        {
            return  formatList();
        }
        /// <summary>
        /// 从文件加载属性记录
        /// </summary>
        /// <param name="files">待读取的 .att 文件路径列表</param>
        /// <returns>解析出的属性记录集合(FEProperty, code 为记录名)</returns>
        virtual Objects readFiles(const Strings& files) override
        {
            Objects result;
            for (auto& file : files)
            {
                FEReaderFile    reader(_ctx,file.c_str());
                if (!reader.isValid())
                {
                    LOG_ERR("ATT: open file failed: %s",file.c_str());
                    continue;
                }
                FEReaderHelper  helper(reader);
                Buffer          buffer  =   helper.read(_ctx);
                reader.close();
                if (buffer == nullptr || buffer->length() == 0)
                    continue;
                parse(buffer->data(),buffer->length(),result);
                if (isCanceled())
                    break;
            }
            setProgress(real(1));
            return  result;
        }
        /// <summary>
        /// 从内存加载属性记录
        /// </summary>
        /// <param name="buffers">待解析的文本内存块列表</param>
        /// <returns>解析出的属性记录集合(FEProperty, code 为记录名)</returns>
        virtual Objects readBuffers(const Buffers& buffers) override
        {
            Objects result;
            for (auto& buffer : buffers)
            {
                if (buffer == nullptr || buffer->length() == 0)
                    continue;
                parse(buffer->data(),buffer->length(),result);
                if (isCanceled())
                    break;
            }
            setProgress(real(1));
            return  result;
        }
    public:
        /// <summary>
        /// 获取本读取器支持的格式描述列表
        /// </summary>
        /// <returns>格式描述数组(.att/.ATT, 加载器 UUID 为 FEFormatATTReader)</returns>
        static  Formats formatList()
        {
            return  FEATTFomat::formats(UUIDOF(FEFormatATTReader));
        }
        /// <summary>
        /// 把属性记录按 code 与节点名匹配,作为组件挂接到节点上
        /// </summary>
        /// <param name="root">节点树根(含导入的模型树)</param>
        /// <param name="properties">readFiles/readBuffers 返回的属性记录</param>
        /// <returns>成功挂接的属性个数</returns>
        static  size_t  attach(Node root,const Objects& properties)
        {
            if (root == nullptr || properties.empty())
                return  0;
            std::unordered_map<String,FENode*>  nodes;
            collectNodes(root.get(),nodes);
            if (nodes.empty())
                return  0;

            size_t  count   =   0;
            for (auto object : properties)
            {
                if (object == nullptr)
                    continue;
                auto*   property    =   object->cast<FEProperty>();
                if (property == nullptr || property->code().empty())
                    continue;
                auto    itr =   nodes.find(property->code());
                if (itr == nodes.end() || itr->second == nullptr)
                    continue;
                if (itr->second->addComponent(Component(property)))
                    ++  count;
            }
            return  count;
        }
    protected:
        /// <summary>
        /// 收集节点树中的名称 -> 节点映射(同名节点后出现的覆盖先出现的)
        /// </summary>
        /// <param name="node">遍历起点节点, 为 nullptr 时直接返回</param>
        /// <param name="nodes">输出映射表: 节点名 -> 节点指针</param>
        static  void    collectNodes(FENode* node,std::unordered_map<String,FENode*>& nodes)
        {
            if (node == nullptr)
                return;
            if (node->nameIsValid())
                nodes[node->name()] =   node;
            for (auto& child : node->children())
                collectNodes(child.get(),nodes);
        }
        /// <summary>
        /// 是否以 tag 开头且后面是分隔符(避免把 NEWTYPE 之类的键当成 NEW)
        /// </summary>
        /// <param name="begin">行首指针</param>
        /// <param name="end">行尾指针(不含)</param>
        /// <param name="tag">待匹配的标记文本(如 "NEW"/"END")</param>
        /// <returns>true 表示行内容以该标记开头且紧跟空格/制表符或行尾</returns>
        static  bool    startsWith(const char* begin,const char* end,const char* tag)
        {
            const   size_t  len =   std::strlen(tag);
            if (size_t(end - begin) < len || std::memcmp(begin,tag,len) != 0)
                return  false;
            return  size_t(end - begin) == len || begin[len] == ' ' || begin[len] == '\t';
        }
        /// <summary>
        /// 在行内查找标记
        /// </summary>
        /// <param name="begin">查找起点指针</param>
        /// <param name="end">查找终点指针(不含)</param>
        /// <param name="token">待查找的标记文本(如 ":=")</param>
        /// <returns>首次出现的指针, 未找到返回 nullptr</returns>
        static  const char* findToken(const char* begin,const char* end,const char* token)
        {
            const   size_t  len =   std::strlen(token);
            for (const char* p = begin; size_t(end - p) >= len; ++p)
            {
                if (std::memcmp(p,token,len) == 0)
                    return  p;
            }
            return  nullptr;
        }
        /// <summary>
        /// 是否是合法 UTF-8(用于区分 UTF-8 与本地 ANSI/GBK 文本)
        /// </summary>
        /// <param name="data">待检测的字节数据</param>
        /// <param name="size">数据字节数</param>
        /// <returns>true 表示整段数据是合法 UTF-8 序列</returns>
        static  bool    isUtf8(const char* data,size_t size)
        {
            size_t  i   =   0;
            while (i < size)
            {
                const   uint8   c   =   uint8(data[i]);
                if (c < 0x80)
                {
                    ++  i;
                    continue;
                }
                size_t  extra   =   0;
                if ((c & 0xE0) == 0xC0)         extra   =   1;
                else if ((c & 0xF0) == 0xE0)    extra   =   2;
                else if ((c & 0xF8) == 0xF0)    extra   =   3;
                else                            return  false;
                if (i + extra >= size)
                    return  false;
                for (size_t k = 1; k <= extra; ++k)
                {
                    if ((uint8(data[i + k]) & 0xC0) != 0x80)
                        return  false;
                }
                i   +=  extra + 1;
            }
            return  true;
        }
        /// <summary>
        /// 局部文本转 UTF-8:合法 UTF-8 原样返回,否则按 GBK(中文 ANSI)转换
        /// </summary>
        /// <param name="data">待转换的文本字节</param>
        /// <param name="size">文本字节数</param>
        /// <returns>转换后的 UTF-8 字符串, 输入为空时返回空串</returns>
        static  String  toUtf8(const char* data,size_t size)
        {
            if (data == nullptr || size == 0)
                return  {};
            bool    ascii   =   true;
            for (size_t i = 0; i < size; ++i)
            {
                if (uint8(data[i]) >= 0x80)
                {
                    ascii   =   false;
                    break;
                }
            }
            if (ascii || isUtf8(data,size))
                return  String(data,size);
            /// 平台相关的 GBK/ANSI 代码页转换统一由 FEEncoding 提供
            const   String  converted   =   FEEncoding::ansiToUtf8(data,size,936);
            if (!converted.empty())
                return  converted;
            return  String(data,size);
        }
        /// <summary>
        /// 解析整块文本,逐行处理 NEW/END/键值
        /// </summary>
        /// <param name="data">文本数据首地址(自动跳过 UTF-8 BOM)</param>
        /// <param name="size">文本字节数</param>
        /// <param name="result">解析结果输出, 新解析出的属性追加到其中</param>
        void    parse(const uint8* data,uint64 size,Objects& result)
        {
            if (data == nullptr || size == 0)
                return;
            setProgress(real(0));

            const   char*   begin   =   reinterpret_cast<const char*>(data);
            const   char*   end     =   begin + size;
            /// UTF-8 BOM
            if (size >= 3 && uint8(begin[0]) == 0xEF && uint8(begin[1]) == 0xBB && uint8(begin[2]) == 0xBF)
                begin   +=  3;

            Property    current     =   nullptr;
            /// <summary>
            /// Header Information 不生成属性记录
            /// </summary>
            bool        skipBlock   =   false;
            const   char* p         =   begin;
            uint32      lines       =   0;
            while (p < end)
            {
                if (isCanceled())
                    break;
                const   char*   lineEnd =   p;
                while (lineEnd < end && *lineEnd != '\n')
                    ++  lineEnd;
                const   char*   lineBegin   =   p;
                const   char*   lineTail    =   lineEnd;
                if (lineTail > lineBegin && lineTail[-1] == '\r')
                    --  lineTail;
                while (lineBegin < lineTail && (*lineBegin == ' ' || *lineBegin == '\t'))
                    ++  lineBegin;
                while (lineTail > lineBegin && (lineTail[-1] == ' ' || lineTail[-1] == '\t'))
                    --  lineTail;

                parseLine(lineBegin,lineTail,current,skipBlock,result);

                p   =   lineEnd < end ? lineEnd + 1 : end;
                if ((++lines & 0x3FF) == 0)
                    setProgress(real(uint64(p - begin)) / real(size));
            }
            setProgress(real(1));
        }
        /// <summary>
        /// 处理一行:NEW 名称 / END / 键:=值
        /// </summary>
        /// <param name="begin">行首指针(已去除前导空白)</param>
        /// <param name="end">行尾指针(已去除行尾空白, 不含)</param>
        /// <param name="current">当前正在填充的属性记录, 无记录时为 nullptr</param>
        /// <param name="skipBlock">是否处于 Header Information 跳过块中</param>
        /// <param name="result">属性记录输出集合</param>
        void    parseLine(const char* begin,const char* end,Property& current,bool& skipBlock,Objects& result)
        {
            if (begin >= end)
                return;
            if (startsWith(begin,end,"NEW"))
            {
                const   char*   nameBegin   =   begin + 3;
                while (nameBegin < end && (*nameBegin == ' ' || *nameBegin == '\t'))
                    ++  nameBegin;
                /// 上一条记录缺 END 时直接丢弃,避免属性串到下一条记录
                current     =   nullptr;
                String  name    =   toUtf8(nameBegin,size_t(end - nameBegin));
                if (name == "Header Information")
                {
                    skipBlock   =   true;
                    return;
                }
                skipBlock   =   false;
                if (name.empty())
                    return;
                current     =   new FEProperty(_ctx);
                current->setCode(std::move(name));
                result.emplace_back(current.get());
                return;
            }
            if (startsWith(begin,end,"END"))
            {
                current     =   nullptr;
                skipBlock   =   false;
                return;
            }
            /// OPTION 等控制行不是属性
            if (startsWith(begin,end,"OPTION"))
                return;
            if (skipBlock || current == nullptr)
                return;
            const   char*   sep =   findToken(begin,end,":=");
            if (sep == nullptr)
                return;
            const   char*   keyEnd  =   sep;
            while (keyEnd > begin && (keyEnd[-1] == ' ' || keyEnd[-1] == '\t'))
                --  keyEnd;
            const   char*   valBegin    =   sep + 2;
            while (valBegin < end && (*valBegin == ' ' || *valBegin == '\t'))
                ++  valBegin;
            if (keyEnd == begin)
                return;
            String  key =   toUtf8(begin,size_t(keyEnd - begin));
            String  val =   toUtf8(valBegin,size_t(end - valBegin));
            current->setValue(std::move(key),std::move(val));
        }
    };
}
