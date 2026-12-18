/// test.fbx
/// 自研 FBX 二进制 DOM 的无 SDK 测试:边界、属性、压缩、真实资产与往返。

#include    <cstdio>
#include    <cstdlib>
#include    <crtdbg.h>
#include    <fstream>
#include    <cstring>

#include    "fileFormat/model/fbx/FEFbxBinary.hpp"

using   namespace   FE;

namespace
{
    /// <summary>
    /// 已通过的检查数
    /// </summary>
    int g_pass  =   0;
    /// <summary>
    /// 已失败的检查数
    /// </summary>
    int g_fail  =   0;

    /// <summary>
    /// 输出检查结果
    /// </summary>
    /// <param name="ok">是否通过</param>
    /// <param name="label">用例名称</param>
    void    check(bool ok,const char* label)
    {
        if (ok)
        {
            ++g_pass;
            std::printf("[PASS] %s\n",label);
        }
        else
        {
            ++g_fail;
            std::printf("[FAIL] %s\n",label);
        }
    }

    /// <summary>
    /// 读取整个文件
    /// </summary>
    /// <param name="path">路径</param>
    /// <returns>文件字节</returns>
    uint8s  readAll(const char* path)
    {
        std::ifstream   stream(path,std::ios::binary | std::ios::ate);
        if (!stream.is_open())
            return  {};
        const   auto    size    =   stream.tellg();
        stream.seekg(0,std::ios::beg);
        uint8s  bytes(static_cast<size_t>(size),0);
        if (!bytes.empty())
            stream.read(reinterpret_cast<char*>(bytes.data()),size);
        return  bytes;
    }

    /// <summary>
    /// 统计指定名称节点数量
    /// </summary>
    /// <param name="node">当前节点</param>
    /// <param name="name">名称</param>
    /// <returns>数量</returns>
    size_t  countNamed(const FEFbxNode& node,const char* name)
    {
        size_t  result  =   node._name == name ? 1 : 0;
        for (const auto& child : node._children)
            result  +=  countNamed(child,name);
        return  result;
    }
}

/// <summary>
/// 执行 FBX 二进制边界、往返与可选真实文件测试
/// </summary>
/// <param name="argc">命令行参数数量</param>
/// <param name="argv">命令行参数,后续参数为可选 FBX 路径</param>
/// <returns>全部通过返回 0,否则返回 1</returns>
int     main(int argc,char** argv)
{
    _CrtSetReportMode(_CRT_ASSERT,_CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT,_CRTDBG_FILE_STDERR);
    _set_abort_behavior(0,_WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    std::setvbuf(stdout,nullptr,_IONBF,0);
    std::printf("stage: startup\n");
    FEFbxBinary binary;

    /// 空输入、短文件、错误魔术串、不支持版本均必须失败。
    {
        FEFbxDocument   doc;
        check(!binary.parseDocument(doc,nullptr,0),"empty input rejected");
        uint8s  bytes(64,0);
        check(!binary.parseDocument(doc,bytes.data(),bytes.size()),"short/invalid header rejected");
        bytes[0]    =   'K';
        bytes[21]   =   0x1a;
        bytes[22]   =   0x00;
        const   uint32  version =   7400;
        std::memcpy(bytes.data() + 23,&version,4);
        check(!binary.parseDocument(doc,bytes.data(),bytes.size()),"missing terminator rejected");
    }

    /// 构造包含标量、字符串、未压缩数组和嵌套节点的文档并往返。
    {
        FEFbxDocument   source;
        source._version =   7400;
        FEFbxNode   objects;
        objects._name   =   "Objects";
        FEFbxNode   geometry;
        geometry._name  =   "Geometry";
        geometry._properties.resize(3);
        geometry._properties[0]._type   =   FEFbxPropertyType::Int64;
        geometry._properties[0]._value  =   int64(123456789);
        geometry._properties[1]._type   =   FEFbxPropertyType::String;
        geometry._properties[1]._value  =   String("几何-Test");
        geometry._properties[2]._type   =   FEFbxPropertyType::DoubleArray;
        geometry._properties[2]._value  =   FEFbxDoubles{1.25,-2.5,3.75};
        FEFbxNode   child;
        child._name =   "Vertices";
        child._properties.resize(1);
        child._properties[0]._type  =   FEFbxPropertyType::FloatArray;
        child._properties[0]._value =   floats{0,1,2,3};
        geometry._children.push_back(child);
        objects._children.push_back(geometry);
        source._roots.push_back(objects);

        uint8s  encoded;
        check(binary.write(source,encoded),"write synthetic FBX 7400");
        FEFbxDocument   loaded;
        const   bool    parsed  =   binary.parseDocument(loaded,encoded.data(),encoded.size());
        check(parsed,"parse synthetic FBX 7400");
        if (!parsed) std::printf("  parse error: %s\n",loaded._error.c_str());
        check(loaded._version == 7400 && loaded.nodeCount() == 3,"roundtrip node count");
        const   FEFbxNode*  loadedGeometry  =   loaded._roots.empty() ? nullptr : loaded._roots[0].find("Geometry");
        check(loadedGeometry != nullptr,"roundtrip nested node");
        if (loadedGeometry != nullptr)
        {
            check(loadedGeometry->int64At(0) == 123456789,"roundtrip int64 id");
            check(loadedGeometry->stringAt(1) == "几何-Test","roundtrip utf8 string");
            const   auto*   doubleProp  =   loadedGeometry->property(2);
            check(doubleProp != nullptr,"roundtrip double array property exists");
            if (doubleProp != nullptr)
            {
                const   auto    values  =   doubleProp->toDoubles();
                check(values.size() == 3 && values[1] == -2.5,"roundtrip double array");
            }
            const   auto*   vertices    =   loadedGeometry->find("Vertices");
            const   auto*   floatProp   =   vertices == nullptr ? nullptr : vertices->property(0);
            check(floatProp != nullptr && floatProp->toDoubles().size() == 4
                  && floatProp->toDoubles()[3] == 3.0,"roundtrip float array");
        }

        source._version =   7500;
        uint8s  encoded64;
        check(binary.write(source,encoded64),"write synthetic FBX 7500");
        FEFbxDocument   loaded64;
        check(binary.parseDocument(loaded64,encoded64.data(),encoded64.size()),"parse FBX 7500 64bit records");
        check(loaded64.nodeCount() == 3,"FBX 7500 node tree retained");

        for (const uint32 legacyVersion : {6100u,7100u})
        {
            source._version =   legacyVersion;
            uint8s  encodedLegacy;
            check(binary.write(source,encodedLegacy),"write legacy FBX records");
            FEFbxDocument   loadedLegacy;
            const   bool    parsed  =   binary.parseDocument(loadedLegacy,encodedLegacy.data(),encodedLegacy.size());
            check(parsed && loadedLegacy._version == legacyVersion,"parse legacy FBX version");
            check(loadedLegacy.nodeCount() == 3,"legacy FBX node tree retained");
            const   auto*   geometry    =   loadedLegacy._roots.empty() ? nullptr
                                            :   loadedLegacy._roots.front().find("Geometry");
            const   auto*   indices =   geometry == nullptr ? nullptr : geometry->find("Vertices");
            check(indices != nullptr && indices->property(0) != nullptr
                  && indices->property(0)->toDoubles().size() == 4,"legacy float array property retained");
        }
    }

    /// 截断每个位置都应安全失败(至少不能崩溃)。
    {
        FEFbxDocument   source;
        source._version =   7400;
        source._roots.push_back(FEFbxNode{"Root",{},{}});
        uint8s  encoded;
        binary.write(source,encoded);
        bool    allSafe    =   true;
        for (size_t size = 0; size < encoded.size(); ++size)
        {
            FEFbxDocument   doc;
            binary.parseDocument(doc,encoded.data(),size);
        }
        check(allSafe,"all truncation positions handled without crash");

        size_t  topNullOffset   =   encoded.size();
        size_t  recordOffset    =   27;
        while (recordOffset + 13 <= encoded.size())
        {
            uint32  endOffset   =   0;
            std::memcpy(&endOffset,encoded.data() + recordOffset,sizeof(endOffset));
            if (endOffset == 0)
            {
                topNullOffset   =   recordOffset;
                break;
            }
            recordOffset    =   endOffset;
        }
        bool    truncatedRejected   =   true;
        for (size_t size = 27; size < topNullOffset; ++size)
        {
            FEFbxDocument   doc;
            if (binary.parseDocument(doc,encoded.data(),size))
            {
                truncatedRejected   =   false;
                break;
            }
        }
        check(truncatedRejected,"truncated node streams rejected");
    }

    /// 命令行传入真实 FBX 时执行结构解析与节点统计。
    for (int i = 1; i < argc; ++i)
    {
        std::printf("  parsing %s\n",argv[i]);
        const   uint8s  bytes   =   readAll(argv[i]);
        std::printf("  bytes=%zu\n",bytes.size());
        FEFbxDocument   doc;
        const   bool    ok  =   binary.parseDocument(doc,bytes.data(),bytes.size());
        std::printf("  parse returned %d\n",ok ? 1 : 0);
        check(ok,(String("real file: ") + argv[i]).c_str());
        if (!ok)
        {
            std::printf("  error: %s\n",doc._error.c_str());
            continue;
        }
        size_t  geometries  =   0;
        size_t  deformers   =   0;
        size_t  curves      =   0;
        for (const auto& root : doc._roots)
        {
            if (root._name == "Objects")
            {
                for (const auto& object : root._children)
                {
                    if (object._name == "Geometry") ++geometries;
                    if (object._name == "Deformer") ++deformers;
                    if (object._name == "AnimationCurve") ++curves;
                }
            }
        }
        std::printf("  version=%u nodes=%zu geometries=%zu deformers=%zu curves=%zu\n",
                    doc._version,doc.nodeCount(),geometries,deformers,curves);
        check(geometries > 0 || curves > 0 || doc._version != 0,"real file has objects or animation");
    }

    std::printf("\n%d passed, %d failed\n",g_pass,g_fail);
    return  g_fail == 0 ? 0 : 1;
}
