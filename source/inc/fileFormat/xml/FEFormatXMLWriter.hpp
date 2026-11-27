#pragma     once

#include    "../../FEStreamWriter.hpp"
#include    "../../FEDateTime.hpp"
#include    "../../FEEntryList.hpp"
#include    "../../FEWriterHelper.hpp"
#include    "../../FEXML.hpp"
#include    "../../node/FENode.hpp"
#include    "FEFormatXML.hpp"

namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatXMLWriter,"{0EAF693E-09CA-4591-8DF8-3ADDA1A30097}");

    /// <summary>
    /// XML 格式写出器:把对象集合序列化为 .xml(先写临时文件再重命名),
    /// 并按依赖顺序写入依赖块、根对象与入口列表
    /// </summary>
    class   FEFormatXMLWriter :public FEStreamWriter
    {
    public:
        using   Header  =   FEFepjHeader;
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatXMLWriter)
    public:
        /// <summary>
        /// 构造写出器并绑定所属上下文
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFormatXMLWriter(FEContext& ctx)
            :FEStreamWriter(ctx)
        {}
        /// <summary>
        /// 拷贝构造,仅复制基类写出器状态
        /// </summary>
        /// <param name="other">源写出器</param>
        FEFormatXMLWriter(const FEFormatXMLWriter& other)
            :FEStreamWriter(other)
        {}
        /// <summary>
        /// 组件支持的格式数组
        /// </summary>
        /// <returns>组件支持的格式数组</returns>
        virtual Formats formats() const override
        {
            return  FEFormatXML::formats(classId());
        }
        /// <summary>
        /// 写文件
        /// </summary>
        /// <param name="ojects">待写出的根对象列表</param>
        /// <param name="filePathName">目标文件路径</param>
        /// <returns>true 表示临时文件写入并重命名成功</returns>
        virtual bool    writeFile(const Objects&ojects,const String& filePathName) override
        {
            FESerializeCtx    xsCtx;
            xsCtx.query =   [&](const OBJId& ,FEObject* ,FESerializeCtx::Option )->FESerializeCtx::QResult
            {
                return  {nullptr,0};
            };
            FEWriterVirtual vFile(_ctx);
            uint64          nLen    =   write(vFile,ojects,xsCtx);
            if (nLen == 0)
                return  false;
            Buffer          buffer  =   new FEBuffer(_ctx);
            buffer->cInfo()._buffer.resize(nLen);
            /// 计算总大小
            xsCtx.allByte   =   vFile.tell();
            xsCtx.doByte    =   0;
            setParam(TBCXSerialize,&xsCtx);

            FEWriterMemory  mFile(_ctx,buffer);
            bool            resullt =    writeBuffer(ojects,mFile);
            assert(mFile.tell() == nLen);
            if (!resullt || mFile.tell() != nLen)
                return  false;
            std::string     tmp     =   filePathName;
                            tmp     +=  ".tmp";

            FEWriterFile    fFile(_ctx,tmp.c_str());
            if (fFile.isValid())
            {
                auto    nWrite  =   fFile.writeBuffer(buffer->data(),buffer->length());
                if (nWrite != buffer->length())
                    return  false;
                fFile.close();
            }
            std::filesystem::path   tmpFile     =   tmp;
            /// 删除原来的文件
            std::filesystem::path   filePath    =   filePathName;
            if (std::filesystem::exists(filePath))
                std::filesystem::remove(filePath);
            /// 重命名tmp-> filePath
            std::filesystem::rename(tmpFile,filePath);
            return  true;
        }
        /// <summary>
        /// 写Writer
        /// </summary>
        /// <param name="ojects">待写出的根对象列表</param>
        /// <param name="writer">目标写入器</param>
        /// <returns>true 表示至少写出了一个字节</returns>
        virtual bool    writeBuffer(const Objects&ojects,FEWriter& writer)  override
        {
            FESerializeCtx    xsCtx;
            FESerializeCtx*   pCtx    =   &xsCtx;
            ObjectUMap      objectMap;
            auto            paramCtx    =   param(TBCXSerialize);
            if (!std::holds_alternative<std::monostate>(paramCtx))
            {
                pCtx   =   std::get<FESerializeCtx*>(paramCtx);
            }
            xsCtx.query =   [&](const OBJId& id,FEObject* object,FESerializeCtx::Option option)->FESerializeCtx::QResult
            {
                switch(option)
                {
                case FESerializeCtx::O_Query:
                    {
                        auto    itr =   objectMap.find(id);
                        if (itr != objectMap.end())
                            return  {itr->second.get(),0};
                        else
                            return  {};
                    }
                    break;
                case FESerializeCtx::O_Cache:
                    objectMap[id]   =   object;
                    return  {};
                case FESerializeCtx::O_Progress:
                    return  {(FEProgress*)this,0};
                case FESerializeCtx::O_UpdateProgress:
                    {
                        pCtx->doByte    =   writer.tell();
                        auto    per     =   double(pCtx->doByte)/(std::max)(1.0,double(pCtx->allByte));
                        setProgress(per);
                    }
                    return  {(FEProgress*)this,0};
                default:
                    return  {};
                }
            };
            auto    result  =   write(writer,ojects,xsCtx);
            return  result > 0;
        }

        /// <summary>
        /// 进度通知
        /// </summary>
        /// <param name="val">当前进度(0~1)</param>
        virtual void    onProgress(real val)
        {
            printf("progress:%lf\n", val * 100.0);
        }
    public:
        /// <summary>
        /// 静态注册入口:返回本写出器支持的格式表
        /// </summary>
        /// <returns>仅包含 XML 格式项的格式数组</returns>
        static  Formats formatList()
        {
            return  FEFormatXML::formats(UUIDOF(FEFormatXMLWriter));
        }
    protected:
        /// <summary>
        /// 统计节点树中的节点数量(含自身)
        /// </summary>
        /// <param name="object">起始对象,非节点时直接返回</param>
        /// <param name="count">节点计数累加器</param>
        static  void    countNodes(const FEObject* object,uint64& count)
        {
            auto    node    =   object ? object->cast<FENode>() : nullptr;
            if (node == nullptr)
                return;
            ++ count;
            for (auto& var : node->children())
                countNodes(var.get(),count);
        }
        /// <summary>
        /// 查询一个对象的依赖对象
        /// </summary>
        /// <param name="object">被查询对象</param>
        /// <param name="objectSet">输出依赖对象集合</param>
        /// <param name="results">与objectSet一致，是有序的，按照依赖关系</param>
        static  void    collectDepends(Object object,ObjectUSet& objectSet,Objects& results)
        {
            if (!object->supportSerial())
                return;
            ObjectUSet  depends;
            /// 查询object依赖的对象
            object->queryDepends(depends);
            /// unordered_set 的遍历顺序依赖指针哈希,按 objectId 排序保证同一场景多次保存字节一致
            Objects     ordered(depends.begin(),depends.end());
            std::sort(ordered.begin(),ordered.end(),[](const Object& left,const Object& right)
            {
                return  left->objectId() < right->objectId();
            });
            /// 转存到线性表
            /// 准备查询依赖的依赖
            for (auto& var : ordered)
            {
                if (!var->supportSerial())
                    continue;
                if (objectSet.find(var) != objectSet.end())
                    continue;
                results.push_back(var);
                objectSet.emplace(var);
            }
            /// 遍历子孙节点,优先按照层级递归
            if (object->cast<FENode>())
            {
                auto&   childs  =   object->cast<FENode>()->children();
                for (auto& var : childs)
                {
                    if (!var->supportSerial())
                        continue;
                    collectDepends(var.get(),objectSet,results);
                }
            }

            /// 询依赖的依赖(递归) 深度递归
            for (auto& var : ordered)
            {
                collectDepends(var,objectSet,results);
            }
        }
        /// <summary>
        /// 序列化核心:先收集依赖,再写头部、依赖块、根对象与入口列表
        /// </summary>
        /// <param name="writer">目标写入器</param>
        /// <param name="ojects">待写出的根对象列表</param>
        /// <param name="xCTX">序列化上下文</param>
        /// <returns>本次写入的字节数</returns>
        inline  size_t  write(FEWriter& writer,const Objects&ojects,FESerializeCtx& xCTX)
        {
            XMLDoc      doc;
            XMLNode*    ver     =   doc.allocate_node(rapidxml::node_pi, "xml version='1.0' encoding='utf-8'", 0);
            doc.append_node(ver);

            /// 统计依赖
            ObjectUSet  objectSet;
            Objects     results;
            uint64      nStart  =   writer.tell();
            for (auto& var : ojects)
            {
                collectDepends(var,objectSet,results);
            }
            /// 统计节点数量与对象表容量
            uint64  nodeCnt     =   0;
            uint64  rootNodeCnt =   0;
            uint64  rootCnt     =   0;
            for (auto& var : ojects)
            {
                if (!var->supportSerial())
                    continue;
                ++ rootCnt;
                auto    node    =   var->cast<FENode>();
                if (node != nullptr)
                {
                    ++ rootNodeCnt;
                    countNodes(node,nodeCnt);
                }
            }
            Header  header(true);
            /// 节点总数(根 + 所有内联子节点)
            header._header._nodeCnt     =   nodeCnt;
            /// 读取时对象表条目数 = 依赖块 + 根块 + 入口列表 + 内联子节点
            header._header._objectCnt   =   uint64(results.size()) + rootCnt + 1 + (nodeCnt - rootNodeCnt);
            /// _datetime 保持零值:写入墙钟时间会让同一场景每次保存字节不同,
            /// 破坏内容哈希与缓存;若确实需要,应由调用方提供稳定的时间来源
            header.write(writer);
            /// 依赖写入
            /// 最后面的则最被依赖的，所以倒序遍历
            for (auto itr = results.rbegin(); itr != results.rend(); ++ itr)
            {
                uint    version =   0;
                (*itr)->serialize(writer,version,xCTX);
            }
            /// 对象写入
            FEEntryList entryList(_ctx);
            /// 给入口数据赋值
            uint    nVersion =   0;
            for (auto& var : ojects)
            {
                if (!var->supportSerial())
                    continue;
                entryList.entryList().push_back(var);
                var->serialize(writer,nVersion,xCTX);
            }
            entryList.serialize(writer,nVersion,xCTX);
            return  writer.tell() - nStart;
        }
    };
}
