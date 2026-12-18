/// FBX 结构/语义普查工具(开发验证用):不依赖 FBX SDK。
/// 用法: fbx.inspect <file.fbx> [objectId ...]

#include    "fileFormat/model/fbx/FEFbxBinary.hpp"

#include    <cstdio>
#include    <fstream>
#include    <unordered_map>

using   namespace   FE;

namespace
{
    /// <summary>
    /// 对象 ID 到节点指针的索引
    /// </summary>
    using   ObjectMap   =   std::unordered_map<int64,const FEFbxNode*>;
    /// <summary>
    /// 类型出现次数表
    /// </summary>
    using   TypeCounts  =   std::unordered_map<String,size_t>;

    /// <summary>
    /// 统计直接子对象类型
    /// </summary>
    /// <param name="objects">Objects 节点</param>
    /// <param name="counts">输出统计</param>
    void    countObjects(const FEFbxNode* objects,TypeCounts& counts)
    {
        if (objects == nullptr)
            return;
        for (const auto& object : objects->_children)
            ++counts[object._name];
    }

    /// <summary>
    /// 查找 Objects 节点
    /// </summary>
    /// <param name="doc">文档</param>
    /// <returns>节点指针</returns>
    const FEFbxNode*    findObjects(const FEFbxDocument& doc)
    {
        for (const auto& root : doc._roots)
        {
            if (root._name == "Objects")
                return  &root;
        }
        return  nullptr;
    }

    /// <summary>
    /// 打印节点简要属性
    /// </summary>
    /// <param name="node">节点</param>
    /// <param name="maxProps">最多打印属性数</param>
    void    printNode(const FEFbxNode& node,size_t maxProps = 12)
    {
        std::printf("    %s props=%zu children=%zu\n",node._name.c_str(),
                    node._properties.size(),node._children.size());
        const   size_t  count   =   std::min(maxProps,node._properties.size());
        for (size_t i = 0; i < count; ++i)
        {
            const   auto&   prop    =   node._properties[i];
            if (prop.is<String>())
                std::printf("      [%zu] S '%s'\n",i,prop.asString().c_str());
            else if (std::get_if<FEFbxDoubles>(&prop._value) || std::get_if<floats>(&prop._value)
                     || std::get_if<FEFbxInt64s>(&prop._value) || std::get_if<ints>(&prop._value)
                     || std::get_if<uints>(&prop._value))
                std::printf("      [%zu] array -> %zu values\n",i,prop.toDoubles().size());
            else
                std::printf("      [%zu] %g\n",i,prop.asDouble());
        }
        for (const auto& child : node._children)
        {
            if (child._name != "Properties70")
            {
                std::printf("      C %s",child._name.c_str());
                for (size_t pi = 0; pi < child._properties.size(); ++pi)
                {
                    const auto& prop = child._properties[pi];
                    if (prop.is<String>())
                        std::printf(" [%zu]='%s'",pi,prop.asString().c_str());
                    else if (std::get_if<FEFbxDoubles>(&prop._value) || std::get_if<FEFbxInt64s>(&prop._value)
                             || std::get_if<floats>(&prop._value) || std::get_if<ints>(&prop._value)
                             || std::get_if<uints>(&prop._value))
                        std::printf(" [%zu]=array(%zu)",pi,prop.toDoubles().size());
                    else
                        std::printf(" [%zu]=%g",pi,prop.asDouble());
                }
                std::printf("\n");
                if ((child._name == "Transform" || child._name == "TransformLink") && child._properties.size() == 1)
                {
                    const auto values = child._properties[0].toDoubles();
                    for (size_t vi = 0; vi < values.size(); ++vi)
                        std::printf("        %s[%zu]=%.12g\n",child._name.c_str(),vi,values[vi]);
                }
                if (child._name.rfind("LayerElement",0) == 0 || child._name == "Layer")
                {
                    for (const auto& grand : child._children)
                    {
                        std::printf("        G %s",grand._name.c_str());
                        for (size_t pi = 0; pi < grand._properties.size(); ++pi)
                        {
                            const auto& prop = grand._properties[pi];
                            if (prop.is<String>())
                                std::printf(" ='%s'",prop.asString().c_str());
                            else if (std::get_if<FEFbxDoubles>(&prop._value) || std::get_if<FEFbxInt64s>(&prop._value)
                                     || std::get_if<floats>(&prop._value) || std::get_if<ints>(&prop._value)
                                     || std::get_if<uints>(&prop._value))
                                std::printf(" =array(%zu)",prop.toDoubles().size());
                            else
                                std::printf(" =%g",prop.asDouble());
                        }
                        std::printf("\n");
                    }
                }
            }
            if (child._name == "Properties70")
            {
                for (const auto& p : child._children)
                {
                    if (!p._properties.empty())
                    {
                        std::printf("      P %s",p.stringAt(0).c_str());
                        for (size_t pi = 4; pi < p._properties.size(); ++pi)
                            std::printf(" = %s",p._properties[pi].is<String>()
                                        ? p.stringAt(pi).c_str()
                                        : std::to_string(p.doubleAt(pi)).c_str());
                        std::printf("\n");
                    }
                }
            }
        }
    }
}

/// <summary>
/// 打印 FBX 结构、对象属性、连接及指定对象详情
/// </summary>
/// <param name="argc">命令行参数数量</param>
/// <param name="argv">文件路径及可选对象 ID 列表</param>
/// <returns>成功返回 0,打开或解析失败返回非 0</returns>
int     main(int argc,char** argv)
{
    if (argc < 2)
    {
        std::printf("usage: fbx.inspect <file.fbx> [objectId ...]\n");
        return  1;
    }
    std::ifstream   stream(argv[1],std::ios::binary | std::ios::ate);
    if (!stream.is_open())
    {
        std::printf("open failed\n");
        return  2;
    }
    const   auto    length  =   stream.tellg();
    stream.seekg(0,std::ios::beg);
    uint8s  bytes(static_cast<size_t>(length),0);
    stream.read(reinterpret_cast<char*>(bytes.data()),length);

    FEFbxDocument   doc;
    FEFbxBinary     binary;
    if (!binary.parseDocument(doc,bytes.data(),bytes.size()))
    {
        std::printf("parse failed: %s\n",doc._error.c_str());
        return  3;
    }
    const   auto*   objects =   findObjects(doc);
    const   FEFbxNode*  connections =   nullptr;
    for (const auto& root : doc._roots)
    {
        if (root._name == "Connections")
            connections =   &root;
    }
    TypeCounts  counts;
    countObjects(objects,counts);
    std::printf("version=%u nodes=%zu objects=%zu connections=%zu\n",doc._version,doc.nodeCount(),
                objects == nullptr ? 0 : objects->_children.size(),
                connections == nullptr ? 0 : connections->_children.size());
    for (const auto& [name,count] : counts)
        std::printf("  %-24s %zu\n",name.c_str(),count);

    for (const auto& root : doc._roots)
    {
        if (root._name == "GlobalSettings")
        {
            std::printf("GlobalSettings:\n");
            printNode(root,0);
        }
    }
    ObjectMap   objectMap;
    if (objects != nullptr)
    {
        for (const auto& object : objects->_children)
        {
            objectMap[object.int64At(0)]  =   &object;
            const   bool    named   =   std::strcmp(object.stringAt(2).c_str(),"") != 0;
            const   bool    listed  =   object._name == "AnimationCurveNode" || object._name == "AnimationCurve"
                                    ||   object._name == "AnimationStack" || object._name == "Material"
                                    ||   object._name == "Texture"
                                    || ((object._name == "Model" || object._name == "Geometry"
                                         || object._name == "Deformer" || object._name == "Video") && named);
            if (listed)
                std::printf("  id=%lld %s name='%s' subtype='%s'\n",
                            static_cast<long long>(object.int64At(0)),object._name.c_str(),
                            object.stringAt(1).c_str(),object.stringAt(2).c_str());
        }
    }
    for (int i = 2; i < argc; ++i)
    {
        const   int64   id  =   std::stoll(argv[i]);
        const   auto    it  =   objectMap.find(id);
        std::printf("\n== object %lld ==\n",static_cast<long long>(id));
        if (it == objectMap.end())
        {
            std::printf("  not found\n");
            continue;
        }
        printNode(*it->second);
        if (connections != nullptr)
        {
            for (const auto& connection : connections->_children)
            {
                if (connection._name != "C" || connection._properties.size() < 3)
                    continue;
                const   int64   child   =   connection.int64At(1);
                const   int64   parent  =   connection.int64At(2);
                if (child == id || parent == id)
                    std::printf("  C %s %lld -> %lld prop='%s'\n",connection.stringAt(0).c_str(),
                                static_cast<long long>(child),static_cast<long long>(parent),
                                connection.stringAt(3).c_str());
            }
        }
    }
    return  0;
}
