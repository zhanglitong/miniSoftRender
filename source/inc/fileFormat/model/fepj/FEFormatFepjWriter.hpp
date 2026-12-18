#pragma     once
#include    "../../../FEStreamWriter.hpp"
#include    "../../../FEDateTime.hpp"
#include    "../../../FEEntryList.hpp"
#include    "../../../FEWriterHelper.hpp"
#include    "../../../node/FENode.hpp"
#include    "../../../mesh/FEMesh.hpp"
#include    "../../../animation/FEAnimation.hpp"
#include    "../../../image/FEImage.h"
#include    "../../../FEFileBuffer.hpp"
#include    "FEFormatFepj.hpp"
namespace   FE
{
    DEFINE_CLASS_UUID(FEFormatFepjWriter,"{F3B63ABF-D379-4F2E-9877-88D0184D59C2}");

    class   FEFormatFepjWriter :public FEStreamWriter
    {
    public:
        using   Header  =   FEFepjHeader;
    public:
        IMPLEMENT_CLASS_REFLECT(FEFormatFepjWriter)
    public:
        /// <summary>
        /// 构造写入器
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEFormatFepjWriter(FEContext& ctx)
            :FEStreamWriter(ctx)
        {}
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">被拷贝的写入器</param>
        FEFormatFepjWriter(const FEFormatFepjWriter& other)
            :FEStreamWriter(other)
        {}
        /// <summary>
        /// 组件支持的格式数组
        /// </summary>
        /// <returns>格式列表</returns>
        virtual Formats formats() const override
        {
            return  FEFepjFormat::formats(classId());
        }
        /// <summary>
        /// 写文件
        /// </summary>
        /// <param name="ojects">要写入的对象列表</param>
        /// <param name="filePathName">目标文件路径</param>
        /// <returns>true 表示写入成功</returns>
        virtual bool    writeFile(const Objects&ojects,const String& filePathName) override
        {
            FESerializeCtx  xsCtx;
            xsCtx.query =   [&](const OBJId& id,FEObject* object,FESerializeCtx::Option option)->FESerializeCtx::QResult
            {
                UNUSED(id);
                UNUSED(object);
                UNUSED(option);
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
            String          tmp     =   filePathName;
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
        /// <param name="ojects">要写入的对象列表</param>
        /// <param name="writer">输出写入器</param>
        /// <returns>true 表示写入成功</returns>
        virtual bool    writeBuffer(const Objects&ojects,FEWriter& writer) override
        {
            FESerializeCtx    xsCtx;
            FESerializeCtx*   pCtx        =   &xsCtx;
            ObjectUMap        objectMap;
            auto              paramCtx    =   param(TBCXSerialize);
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
                            return  {nullptr,0};
                    }
                    break;
                case FESerializeCtx::O_Cache:
                    objectMap[id]   =   object;
                    return  {object,0};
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
        /// <param name="val">进度值,范围 0~1</param>
        virtual void    onProgress(real val)
        {
            printf("progress:%lf\n", val * 100.0);
        }
    public:
        /// <summary>
        /// 获取组件支持的格式列表
        /// </summary>
        /// <returns>格式列表</returns>
        static  Formats formatList()
        {
            return  FEFepjFormat::formats(UUIDOF(FEFormatFepjWriter));
        }
    public:
        /// <summary>
        /// 查询一个对象的依赖对象(对象图拓扑的唯一真源,XML/JSON/Gltf 等所有格式应复用)
        /// 递归展开:object -> queryDepends -> 按 objectId 排序去重 -> 递归依赖的依赖
        /// 对 FENode 额外递归遍历子节点树(FENode 依赖不会在 queryDepends 里列出 _children)
        /// </summary>
        /// <param name="object">入口对象</param>
        /// <param name="objectSet">已登记集合(去重)</param>
        /// <param name="results">输出的依赖对象有序列表(倒序写入:最被依赖的在最后)</param>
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
                collectDepends(var,objectSet,results);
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
        }

    protected:
        /// <summary>
        /// 对象 id 到引用映射表索引的查找表(构建对象表期间去重用)
        /// </summary>
        using   IndexMap    =   std::unordered_map<FEUuid,uint32>;

        /// <summary>
        /// 统计节点树中的节点数量(含自身)
        /// </summary>
        /// <param name="object">待统计的节点对象</param>
        /// <param name="count">输入输出计数,累加节点数量</param>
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
        /// 收集节点树里被引用的对象 id:顺序即引用映射表的索引,保证同一场景多次保存字节一致
        /// </summary>
        /// <param name="object">根对象</param>
        /// <param name="list">输出的对象 id 列表</param>
        /// <param name="seen">已登记 id 到索引的查找表</param>
        static  void    collectRefs(const FEObject* object,Uuids& list,IndexMap& seen)
        {
            auto    node    =   object ? object->cast<FENode>() : nullptr;
            if (node == nullptr)
                return;
            auto    addRef  =   [&](const FEUuid& id)
            {
                if (id == FEUuid::zero() || seen.find(id) != seen.end())
                    return;
                seen.emplace(id,uint32(list.size()));
                list.push_back(id);
            };
            if (node->mesh())       addRef(node->mesh()->objectId());
            if (node->material())   addRef(node->material()->objectId());
            for (auto& var : node->components())
                addRef(var->objectId());
            for (auto& var : node->children())
                collectRefs(var.get(),list,seen);
        }

        /// <summary>
        /// 写入对象及其依赖,返回写入的字节数
        /// </summary>
        /// <param name="writer">输出写入器</param>
        /// <param name="ojects">要写入的入口对象列表</param>
        /// <param name="xCTX">序列化上下文</param>
        /// <returns>本次写入的字节数</returns>
        inline  size_t  write(FEWriter& writer,const Objects&ojects,FESerializeCtx& xCTX)
        {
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
            for (auto& var : ojects)
            {
                if (!var->supportSerial())
                    continue;
                countNodes(var.get(),nodeCnt);
            }
            /// 分类统计:依赖对象与根对象都参与;
            /// 节点已由 nodeCnt 统一统计(根 + 内联子节点),这里跳过避免重复
            uint64  meshCnt     =   0;
            uint64  geometryCnt =   0;
            uint64  materialCnt =   0;
            uint64  animCnt     =   0;
            uint64  textureCnt  =   0;
            uint64  otherCnt    =   0;
            auto    countByKind =   [&](const Object& object)
            {
                if (object == nullptr)
                    return;
                if (object->cast<FENode>() != nullptr)
                    return;
                if (object->cast<FEMesh>() != nullptr)
                    ++ meshCnt;
                else if (object->cast<FEGeometry>() != nullptr)
                    ++ geometryCnt;
                else if (object->cast<FEMaterial>() != nullptr)
                    ++ materialCnt;
                else if (object->cast<FEAnimation>() != nullptr)
                    ++ animCnt;
                else if (object->cast<FEImage>() != nullptr || object->cast<FEFileBuffer>() != nullptr)
                    ++ textureCnt;
                else
                    ++ otherCnt;
            };
            for (auto& var : results)
                countByKind(var);
            for (auto& var : ojects)
            {
                if (var->supportSerial())
                    countByKind(var);
            }
            Header  header(true);
            /// 节点总数(根 + 所有内联子节点)
            header._header._nodeCnt     =   nodeCnt;
            /// 其他对象总数:未归入节点/网格/几何体/材质/动画/纹理的块,另加一个入口列表块
            header._header._objectCnt   =   otherCnt + 1;
            /// 分类对象数:读取端按 totalObjects() 换算加载进度
            header._header._meshCnt     =   meshCnt;
            header._header._geometryCnt =   geometryCnt;
            header._header._materialCnt =   materialCnt;
            header._header._animCnt     =   animCnt;
            header._header._textureCnt  =   textureCnt;
            /// _datetime 保持零值:写入墙钟时间会让同一场景每次保存字节不同,
            /// 破坏内容哈希与缓存;若确实需要,应由调用方提供稳定的时间来源
            header.write(writer);
            /// 类映射表:按系统注册类(类 id 升序)生成,对象头里只需写索引
            Uuids   classList;
            const   auto&       creators    =   FEContext::creators().data();
            classList.reserve(creators.size());
            for (auto& var : creators)
                classList.push_back(var.first);
            xCTX.setClassTable(std::move(classList));
            /// 对象引用映射表:只给节点树真正引用的对象分配索引,避免把整棵节点树写进表
            Uuids       objectList;
            IndexMap    objectSeen;
            for (auto& var : ojects)
                collectRefs(var.get(),objectList,objectSeen);
            xCTX.setObjectTable(std::move(objectList));
            /// 两张表紧跟文件头写入,读取端在对象流之前还原
            xCTX.writeTables(writer);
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
