/// FBX 原始 DOM 全量字段导出工具(开发验证用):不依赖 FBX SDK。
/// 用法: fbx.dumpjson <input.fbx> <output.json>

#include    "fileFormat/model/fbx/FEFbxBinary.hpp"

#include    <algorithm>
#include    <cmath>
#include    <cstdint>
#include    <fstream>
#include    <iomanip>
#include    <iostream>
#include    <limits>
#include    <map>
#include    <optional>
#include    <set>
#include    <sstream>
#include    <string>
#include    <unordered_map>
#include    <unordered_set>
#include    <vector>

using   namespace   FE;

namespace
{
    /// <summary>
    /// 三维属性值
    /// </summary>
    using   Vec3            =   std::array<double,3>;
    /// <summary>
    /// 有序名称集合
    /// </summary>
    using   NameSet         =   std::set<String>;

    /// <summary>
    /// 一条 OO/OP 连接;方向由 child 指向 parent
    /// </summary>
    struct  Link
    {
        /// <summary>
        /// 索引另一端的对象 ID
        /// </summary>
        int64       _other      =   0;
        /// <summary>
        /// OP 连接属性名,OO 为空
        /// </summary>
        String      _property;
        /// <summary>
        /// 是否为对象到对象连接;仅 OO 参与 Model 层级路径
        /// </summary>
        bool        _objectConnection   =   false;
    };

    /// <summary>
    /// 原始对象节点指针列表
    /// </summary>
    using   NodePtrs        =   std::vector<const FEFbxNode*>;
    /// <summary>
    /// 连接列表
    /// </summary>
    using   Links           =   std::vector<Link>;
    /// <summary>
    /// 对象 ID 列表
    /// </summary>
    using   IdList          =   std::vector<int64>;
    /// <summary>
    /// 对象 ID 到原始节点的映射
    /// </summary>
    using   ObjectMap       =   std::unordered_map<int64,const FEFbxNode*>;
    /// <summary>
    /// 对象 ID 集合
    /// </summary>
    using   IdSet           =   std::unordered_set<int64>;
    /// <summary>
    /// Model ID 到完整层级路径的缓存
    /// </summary>
    using   PathMap         =   std::unordered_map<int64,String>;
    /// <summary>
    /// 子对象到父连接的索引
    /// </summary>
    using   ParentLinks     =   std::unordered_map<int64,Links>;
    /// <summary>
    /// 父对象到子连接的索引
    /// </summary>
    using   ChildLinks      =   std::unordered_map<int64,Links>;

    /// <summary>
    /// 曲线的稳定语义映射
    /// </summary>
    struct  CurveMapping
    {
        /// <summary>
        /// 所属动画堆栈名,无法确定时为空
        /// </summary>
        String      _stack;
        /// <summary>
        /// 目标 Model 名,无法确定时为空
        /// </summary>
        String      _node;
        /// <summary>
        /// 目标 Model 的完整层级路径
        /// </summary>
        String      _nodePath;
        /// <summary>
        /// Translation/Rotation/Scaling,无法确定时为空
        /// </summary>
        String      _property;
        /// <summary>
        /// X/Y/Z,无法确定时为空
        /// </summary>
        String      _axis;
    };

    /// <summary>
    /// 去掉 FBX 对象名末尾的 NUL/1 类型标记
    /// </summary>
    /// <param name="value">原始对象名</param>
    /// <returns>NUL 之前的纯名称</returns>
    String  cleanName(const String& value)
    {
        const   size_t  marker  =   value.find('\0');
        return  marker == String::npos ? value : value.substr(0,marker);
    }

    /// <summary>
    /// 判断 UTF-8 序列是否完整,并返回序列长度
    /// </summary>
    /// <param name="text">字节串</param>
    /// <param name="offset">当前字节位置</param>
    /// <param name="length">输出 UTF-8 字符字节数</param>
    /// <returns>true 表示合法 UTF-8 字符</returns>
    bool    utf8Sequence(const String& text,size_t offset,size_t& length)
    {
        const   auto    byte    =   [&](size_t index) -> unsigned char
        {
            return  static_cast<unsigned char>(text[index]);
        };
        const   unsigned char   first   =   byte(offset);
        if (first <= 0x7f)
        {
            length  =   1;
            return  true;
        }
        if (first < 0xc2 || first > 0xf4)
            return  false;
        length  =   first <= 0xdf ? 2 : (first <= 0xef ? 3 : 4);
        if (offset + length > text.size())
            return  false;
        for (size_t i = 1; i < length; ++i)
        {
            if ((byte(offset + i) & 0xc0) != 0x80)
                return  false;
        }
        if (length == 3 && first == 0xe0 && byte(offset + 1) < 0xa0)
            return  false;
        if (length == 4 && first == 0xf0 && byte(offset + 1) < 0x90)
            return  false;
        if (length == 4 && first == 0xf4 && byte(offset + 1) > 0x8f)
            return  false;
        return  true;
    }

    /// <summary>
    /// 写入严格 JSON 字符串;非法 UTF-8 字节替换为转义的 Unicode 替换符
    /// </summary>
    /// <param name="output">输出流</param>
    /// <param name="value">原始字符串</param>
    void    jsonString(std::ostream& output,const String& value)
    {
        static const char   hex[]   =   "0123456789abcdef";
        output.put('"');
        for (size_t i = 0; i < value.size();)
        {
            const   unsigned char   ch  =   static_cast<unsigned char>(value[i]);
            if (ch == '"' || ch == '\\')
            {
                output.put('\\');
                output.put(static_cast<char>(ch));
                ++i;
                continue;
            }
            if (ch < 0x20 || ch == 0x7f)
            {
                output << "\\u00" << hex[(ch >> 4) & 0x0f] << hex[ch & 0x0f];
                ++i;
                continue;
            }
            size_t  length  =   0;
            if (ch < 0x80 || utf8Sequence(value,i,length))
            {
                if (ch < 0x80)
                    output.put(static_cast<char>(ch));
                else
                    output.write(value.data() + i,static_cast<std::streamsize>(length));
                i   +=  length == 0 ? 1 : length;
            }
            else
            {
                output << "\\ufffd";
                ++i;
            }
        }
        output.put('"');
    }

    /// <summary>
    /// 写入 JSON 整数字段名和值
    /// </summary>
    /// <param name="output">输出流</param>
    /// <param name="name">字段名</param>
    /// <param name="value">整数值</param>
    void    jsonField(std::ostream& output,const char* name,int64 value)
    {
        jsonString(output,name);
        output << ':' << value;
    }

    /// <summary>
    /// 写入 JSON 字符串字段名和值
    /// </summary>
    /// <param name="output">输出流</param>
    /// <param name="name">字段名</param>
    /// <param name="value">字符串值</param>
    void    jsonField(std::ostream& output,const char* name,const String& value)
    {
        jsonString(output,name);
        output.put(':');
        jsonString(output,value);
    }

    /// <summary>
    /// 写入可空 JSON 字符串字段
    /// </summary>
    /// <param name="output">输出流</param>
    /// <param name="name">字段名</param>
    /// <param name="value">可选字符串</param>
    void    jsonField(std::ostream& output,const char* name,const std::optional<String>& value)
    {
        jsonString(output,name);
        output.put(':');
        if (value.has_value())
            jsonString(output,*value);
        else
            output << "null";
    }

    /// <summary>
    /// 写入 double;非有限值以字符串保留,避免生成非法 JSON
    /// </summary>
    /// <param name="output">输出流</param>
    /// <param name="value">数值</param>
    void    jsonDouble(std::ostream& output,double value)
    {
        if (std::isfinite(value))
        {
            output << std::setprecision(std::numeric_limits<double>::max_digits10) << value;
            return;
        }
        if (std::isnan(value))
            jsonString(output,"NaN");
        else
            jsonString(output,value < 0 ? "-Infinity" : "Infinity");
    }

    /// <summary>
    /// 写入 double 数组属性;属性缺失或数组为空时写 []
    /// </summary>
    /// <param name="output">输出流</param>
    /// <param name="name">字段名</param>
    /// <param name="property">属性指针</param>
    void    jsonDoubleProperty(std::ostream& output,const char* name,const FEFbxProperty* property)
    {
        jsonString(output,name);
        output.put(':');
        if (property == nullptr)
        {
            output << "[]";
            return;
        }
        const   FEFbxDoubles    values  =   property->toDoubles();
        output.put('[');
        for (size_t i = 0; i < values.size(); ++i)
        {
            if (i != 0) output.put(',');
            jsonDouble(output,values[i]);
        }
        output.put(']');
    }

    /// <summary>
    /// 写入 int64 数组属性;属性缺失或数组为空时写 []
    /// </summary>
    /// <param name="output">输出流</param>
    /// <param name="name">字段名</param>
    /// <param name="property">属性指针</param>
    void    jsonInt64Property(std::ostream& output,const char* name,const FEFbxProperty* property)
    {
        jsonString(output,name);
        output.put(':');
        if (property == nullptr)
        {
            output << "[]";
            return;
        }
        const   FEFbxInt64s values  =   property->toInt64s();
        output.put('[');
        for (size_t i = 0; i < values.size(); ++i)
        {
            if (i != 0) output.put(',');
            output << values[i];
        }
        output.put(']');
    }

    /// <summary>
    /// 写入节点直接 double 数组;节点缺失时写 null
    /// </summary>
    /// <param name="output">输出流</param>
    /// <param name="name">字段名</param>
    /// <param name="node">包含第一个数组属性的节点</param>
    void    jsonDoubleNode(std::ostream& output,const char* name,const FEFbxNode* node)
    {
        jsonDoubleProperty(output,name,node == nullptr || node->_properties.empty()
                           ? nullptr : &node->_properties[0]);
    }

    /// <summary>
    /// 写入节点直接 int64 数组;节点缺失时写 null
    /// </summary>
    /// <param name="output">输出流</param>
    /// <param name="name">字段名</param>
    /// <param name="node">包含第一个数组属性的节点</param>
    void    jsonInt64Node(std::ostream& output,const char* name,const FEFbxNode* node)
    {
        jsonInt64Property(output,name,node == nullptr || node->_properties.empty()
                          ? nullptr : &node->_properties[0]);
    }

    /// <summary>
    /// 查找 Properties70 中的指定属性 P 节点
    /// </summary>
    /// <param name="object">对象节点</param>
    /// <param name="name">属性名</param>
    /// <returns>P 节点指针,不存在时返回 nullptr</returns>
    const FEFbxNode* findPropertyNode(const FEFbxNode& object,const char* name)
    {
        const   FEFbxNode*  properties  =   object.find("Properties70");
        if (properties == nullptr)
            return  nullptr;
        for (const auto& property : properties->_children)
        {
            if (property.stringAt(0) == name)
                return  &property;
        }
        return  nullptr;
    }

    /// <summary>
    /// 读取三分量属性;FBX P 节点的值从下标 4 开始
    /// </summary>
    /// <param name="object">对象节点</param>
    /// <param name="name">属性名</param>
    /// <returns>三个分量;属性不存在或不完整时为空</returns>
    std::optional<Vec3> readVec3(const FEFbxNode& object,const char* name)
    {
        const   FEFbxNode*  node    =   findPropertyNode(object,name);
        if (node == nullptr || node->_properties.size() < 7)
            return  std::nullopt;
        Vec3    result{};
        for (size_t axis = 0; axis < 3; ++axis)
        {
            const   auto&   property    =   node->_properties[4 + axis];
            if (!property.is<double>() && !property.is<float>() && !property.is<int32>()
                && !property.is<int64>())
                return  std::nullopt;
            result[axis]    =   property.asDouble();
        }
        return  result;
    }

    /// <summary>
    /// 读取整数枚举属性
    /// </summary>
    /// <param name="object">对象节点</param>
    /// <param name="name">属性名</param>
    /// <returns>枚举值;属性不存在时为空</returns>
    std::optional<int64> readInt(const FEFbxNode& object,const char* name)
    {
        const   FEFbxNode*  node    =   findPropertyNode(object,name);
        if (node == nullptr || node->_properties.size() <= 4)
            return  std::nullopt;
        const   auto&   value   =   node->_properties[4];
        if (!value.is<int32>() && !value.is<int64>() && !value.is<double>() && !value.is<float>())
            return  std::nullopt;
        return  value.asInt64();
    }

    /// <summary>
    /// 写入可空三维属性
    /// </summary>
    /// <param name="output">输出流</param>
    /// <param name="name">字段名</param>
    /// <param name="value">可选三维值</param>
    void    jsonVec3Field(std::ostream& output,const char* name,const std::optional<Vec3>& value)
    {
        jsonString(output,name);
        output.put(':');
        if (!value.has_value())
        {
            output << "null";
            return;
        }
        output.put('[');
        for (size_t axis = 0; axis < 3; ++axis)
        {
            if (axis != 0) output.put(',');
            jsonDouble(output,(*value)[axis]);
        }
        output.put(']');
    }

    /// <summary>
    /// 建立对象表及双向连接索引
    /// </summary>
    /// <param name="document">FBX DOM 文档</param>
    /// <param name="objects">输出对象表</param>
    /// <param name="parents">输出子到父连接</param>
    /// <param name="children">输出父到子连接</param>
    void    indexConnections( const FEFbxDocument& document
                            , ObjectMap& objects
                            , ParentLinks& parents
                            , ChildLinks& children)
    {
        const   FEFbxNode*  objectRoot  =   nullptr;
        const   FEFbxNode*  connections =   nullptr;
        for (const auto& root : document._roots)
        {
            if (root._name == "Objects")
                objectRoot  =   &root;
            else if (root._name == "Connections")
                connections =   &root;
        }
        if (objectRoot != nullptr)
        {
            for (const auto& object : objectRoot->_children)
                objects[object.int64At(0)]  =   &object;
        }
        if (connections == nullptr)
            return;
        for (const auto& connection : connections->_children)
        {
            if (connection._name != "C" || connection._properties.size() < 3)
                continue;
            const   String  type    =   connection.stringAt(0);
            if (type != "OO" && type != "OP")
                continue;
            const   int64   child   =   connection.int64At(1);
            const   int64   parent  =   connection.int64At(2);
            const   String  property    =   type == "OP" && connection._properties.size() >= 4
                                            ? connection.stringAt(3) : String();
            parents[child].push_back({parent,property,type == "OO"});
            children[parent].push_back({child,property,type == "OO"});
        }
    }

    /// <summary>
    /// 按对象 ID 取得节点
    /// </summary>
    /// <param name="objects">对象表</param>
    /// <param name="id">对象 ID</param>
    /// <returns>节点指针;不存在时为空</returns>
    const FEFbxNode* objectAt(const ObjectMap& objects,int64 id)
    {
        const   auto    it  =   objects.find(id);
        return  it == objects.end() ? nullptr : it->second;
    }

    /// <summary>
    /// 取得排序后的父连接,供 Model 路径递归使用
    /// </summary>
    /// <param name="parents">父连接索引</param>
    /// <param name="id">子对象 ID</param>
    /// <returns>按父 ID 与属性名排序的连接列表</returns>
    Links   sortedParents(const ParentLinks& parents,int64 id);

    /// <summary>
    /// 构造 Model 从场景根到自身的路径;根场景容器不计入,同名每级名称原样保留
    /// </summary>
    /// <param name="objects">对象表</param>
    /// <param name="parents">父连接索引</param>
    /// <param name="id">Model 对象 ID</param>
    /// <param name="cache">路径缓存,按递归栈临时防止环</param>
    /// <param name="visiting">当前递归栈中的对象 ID</param>
    /// <returns>使用 '/' 连接的父链名称;无 Model 父级时仅返回自身名称</returns>
    String modelPath( const ObjectMap& objects
                    , const ParentLinks& parents
                    , int64 id
                    , PathMap* cache = nullptr
                    , IdSet* visiting = nullptr)
    {
        if (cache != nullptr)
        {
            const   auto    cached  =   cache->find(id);
            if (cached != cache->end())
                return  cached->second;
        }
        const   FEFbxNode*  model   =   objectAt(objects,id);
        if (model == nullptr)
            return  {};
        IdSet   localVisiting;
        if (visiting == nullptr)
            visiting    =   &localVisiting;
        if (!visiting->insert(id).second)
            return  cleanName(model->stringAt(1));

        int64   parentId    =   0;
        for (const auto& link : sortedParents(parents,id))
        {
            const   FEFbxNode*  parent  =   objectAt(objects,link._other);
            if (link._objectConnection && parent != nullptr && parent->_name == "Model")
            {
                parentId    =   link._other;
                break;
            }
        }
        const   String  name    =   cleanName(model->stringAt(1));
        String  result  =   name;
        if (parentId != 0)
        {
            const   String  parentPath  =   modelPath(objects,parents,parentId,nullptr,visiting);
            if (!parentPath.empty())
                result  =   parentPath + "/" + name;
        }
        visiting->erase(id);
        if (cache != nullptr)
            (*cache)[id]    =   result;
        return  result;
    }

    /// <summary>
    /// 取得对象的父连接,并按父 ID 排序以消除文件连接顺序影响
    /// </summary>
    /// <param name="parents">父连接索引</param>
    /// <param name="id">子对象 ID</param>
    /// <returns>排序后的连接列表副本</returns>
    Links   sortedParents(const ParentLinks& parents,int64 id)
    {
        Links   result;
        const   auto        it  =   parents.find(id);
        if (it != parents.end())
            result  =   it->second;
        std::sort(result.begin(),result.end(),[](const Link& left,const Link& right)
        {
            return  left._other == right._other ? left._property < right._property
                                                  : left._other < right._other;
        });
        return  result;
    }

    /// <summary>
    /// 查找指定对象某个类型的父对象名称
    /// </summary>
    /// <param name="objects">对象表</param>
    /// <param name="parents">父连接索引</param>
    /// <param name="id">起点对象 ID</param>
    /// <param name="type">期望的节点类型</param>
    /// <returns>按 ID 排序后的第一个匹配对象 ID;没有时为 0</returns>
    int64 firstParentOfType( const ObjectMap& objects
                           , const ParentLinks& parents
                           , int64 id
                           , const char* type)
    {
        for (const auto& link : sortedParents(parents,id))
        {
            const   FEFbxNode*  parent  =   objectAt(objects,link._other);
            if (parent != nullptr && parent->_name == type)
                return  link._other;
        }
        return  0;
    }

    /// <summary>
    /// 规范化 Lcl 动画属性名
    /// </summary>
    /// <param name="property">连接属性名</param>
    /// <returns>Translation/Rotation/Scaling;无法识别时为空</returns>
    String canonicalProperty(const String& property)
    {
        if (property.find("Translation") != String::npos || property == "Lcl T" || property == "T")
            return  "Translation";
        if (property.find("Rotation") != String::npos || property == "Lcl R" || property == "R")
            return  "Rotation";
        if (property.find("Scaling") != String::npos || property.find("Scale") != String::npos
            || property == "Lcl S" || property == "S")
            return  "Scaling";
        return  {};
    }

    /// <summary>
    /// 从 d|X 或 Lcl Translation|X 连接名提取轴
    /// </summary>
    /// <param name="property">连接属性名</param>
    /// <returns>X/Y/Z;无法识别时为空</returns>
    String canonicalAxis(const String& property)
    {
        if (property.size() >= 2 && property[property.size() - 2] == '|')
        {
            const   char    axis    =   property.back();
            if (axis == 'X' || axis == 'Y' || axis == 'Z')
                return  String(1,axis);
        }
        return  {};
    }

    /// <summary>
    /// 从曲线节点向上追溯所有 AnimationStack,返回字典序最小的名称
    /// </summary>
    /// <param name="objects">对象表</param>
    /// <param name="parents">父连接索引</param>
    /// <param name="curveNodeId">曲线节点 ID</param>
    /// <returns>堆栈名;无法追溯时为空</returns>
    String findStackName(const ObjectMap& objects,const ParentLinks& parents,int64 curveNodeId)
    {
        IdList  pending(1,curveNodeId);
        IdSet   visited;
        NameSet names;
        while (!pending.empty())
        {
            const   int64   current =   pending.back();
            pending.pop_back();
            if (!visited.insert(current).second)
                continue;
            const   FEFbxNode*  node    =   objectAt(objects,current);
            if (node != nullptr && node->_name == "AnimationStack")
            {
                names.insert(cleanName(node->stringAt(1)));
                continue;
            }
            for (const auto& link : sortedParents(parents,current))
                pending.push_back(link._other);
        }
        return  names.empty() ? String() : *names.begin();
    }

    /// <summary>
    /// 解析一条曲线到 CurveNode、Model、Lcl 属性及轴的连接
    /// </summary>
    /// <param name="objects">对象表</param>
    /// <param name="parents">父连接索引</param>
    /// <param name="curveId">AnimationCurve 对象 ID</param>
    /// <param name="paths">Model 路径缓存</param>
    /// <returns>曲线语义映射;缺失部分保留空字符串</returns>
    CurveMapping mapCurve( const ObjectMap& objects
                         , const ParentLinks& parents
                         , int64 curveId
                         , PathMap& paths)
    {
        CurveMapping    result;
        int64   curveNodeId =   0;
        for (const auto& link : sortedParents(parents,curveId))
        {
            const   FEFbxNode*  parent  =   objectAt(objects,link._other);
            if (parent == nullptr || parent->_name != "AnimationCurveNode")
                continue;
            if (result._axis.empty())
                result._axis    =   canonicalAxis(link._property);
            curveNodeId =   link._other;
            break;
        }

        const   int64   mappingId   =   curveNodeId != 0 ? curveNodeId : curveId;
        if (curveNodeId != 0)
            result._stack   =   findStackName(objects,parents,curveNodeId);
        for (const auto& link : sortedParents(parents,mappingId))
        {
            const   FEFbxNode*  parent  =   objectAt(objects,link._other);
            if (parent == nullptr || parent->_name != "Model")
                continue;
            const   String  property    =   canonicalProperty(link._property);
            if (property.empty())
            {
                if (result._axis.empty())
                    result._axis    =   canonicalAxis(link._property);
                continue;
            }
            result._node        =   cleanName(parent->stringAt(1));
            result._nodePath    =   modelPath(objects,parents,link._other,&paths);
            result._property    =   property;
            if (result._axis.empty())
                result._axis    =   canonicalAxis(link._property);
            break;
        }
        return  result;
    }

    /// <summary>
    /// 求 Geometry 连接的 Model 路径;多个候选时使用排序后的第一个
    /// </summary>
    /// <param name="objects">对象表</param>
    /// <param name="parents">父连接索引</param>
    /// <param name="geometryId">Geometry ID</param>
    /// <param name="paths">Model 路径缓存</param>
    /// <returns>完整 Model 路径;无法确定时为空</returns>
    String geometryModelPath( const ObjectMap& objects
                            , const ParentLinks& parents
                            , int64 geometryId
                            , PathMap& paths)
    {
        NameSet names;
        for (const auto& link : sortedParents(parents,geometryId))
        {
            const   FEFbxNode*  parent  =   objectAt(objects,link._other);
            if (parent != nullptr && parent->_name == "Model")
                names.insert(modelPath(objects,parents,link._other,&paths));
        }
        return  names.empty() ? String() : *names.begin();
    }

    /// <summary>
    /// 求 Cluster 所属 Skin->Geometry->Model 路径,失败时回退为 Geometry ID
    /// </summary>
    /// <param name="objects">对象表</param>
    /// <param name="parents">父连接索引</param>
    /// <param name="clusterId">Cluster ID</param>
    /// <param name="paths">Model 路径缓存</param>
    /// <returns>Model 路径或 Geometry ID 字符串</returns>
    String clusterMeshModel( const ObjectMap& objects
                           , const ParentLinks& parents
                           , int64 clusterId
                           , PathMap& paths)
    {
        int64   geometryId  =   0;
        for (const auto& clusterParent : sortedParents(parents,clusterId))
        {
            const   FEFbxNode*  skin    =   objectAt(objects,clusterParent._other);
            if (skin == nullptr || skin->_name != "Deformer" || skin->stringAt(2) != "Skin")
                continue;
            geometryId  =   firstParentOfType(objects,parents,clusterParent._other,"Geometry");
            if (geometryId != 0)
                break;
        }
        if (geometryId == 0)
            geometryId  =   firstParentOfType(objects,parents,clusterId,"Geometry");
        if (geometryId == 0)
            return  {};
        const   String  model   =   geometryModelPath(objects,parents,geometryId,paths);
        return  model.empty() ? std::to_string(geometryId) : model;
    }

    /// <summary>
    /// 求 Cluster 的 Link Model 路径
    /// </summary>
    /// <param name="objects">对象表</param>
    /// <param name="children">子连接索引</param>
    /// <param name="parents">父连接索引</param>
    /// <param name="clusterId">Cluster ID</param>
    /// <param name="paths">Model 路径缓存</param>
    /// <returns>骨骼 Model 路径;无法确定时为空</returns>
    String clusterBonePath( const ObjectMap& objects
                          , const ChildLinks& children
                          , const ParentLinks& parents
                          , int64 clusterId
                          , PathMap& paths)
    {
        NameSet names;
        const   auto    it  =   children.find(clusterId);
        if (it != children.end())
        {
            for (const auto& link : it->second)
            {
                if (link._objectConnection && objectAt(objects,link._other) != nullptr
                    && objectAt(objects,link._other)->_name == "Model")
                    names.insert(modelPath(objects,parents,link._other,&paths));
            }
        }
        if (names.empty())
        {
            for (const auto& link : sortedParents(parents,clusterId))
            {
                const   FEFbxNode*  parent  =   objectAt(objects,link._other);
                if (parent != nullptr && parent->_name == "Model")
                    names.insert(modelPath(objects,parents,link._other,&paths));
            }
        }
        return  names.empty() ? String() : *names.begin();
    }

    /// <summary>
    /// 写入 models 对象
    /// </summary>
    /// <param name="output">输出流</param>
    /// <param name="objects">对象表</param>
    /// <param name="parents">父连接索引</param>
    /// <param name="paths">Model 路径缓存</param>
    void    writeModels( std::ostream& output
                       , const ObjectMap& objects
                       , const ParentLinks& parents
                       , PathMap& paths)
    {
        output << "\"models\":{";
        NodePtrs    models;
        for (const auto& [id,node] : objects)
        {
            (void)id;
            if (node->_name == "Model")
                models.push_back(node);
        }
        std::sort(models.begin(),models.end(),[](const FEFbxNode* left,const FEFbxNode* right)
        {
            const   int64   leftId  =   left->int64At(0);
            const   int64   rightId =   right->int64At(0);
            return  leftId < rightId;
        });
        NameSet usedKeys;
        bool    first   =   true;
        for (const auto* model : models)
        {
            String  key =   cleanName(model->stringAt(1));
            if (!usedKeys.insert(key).second)
                key +=  "#" + std::to_string(model->int64At(0));
            usedKeys.insert(key);
            if (!first) output.put(',');
            first   =   false;
            jsonString(output,key);
            output << ":{";
            jsonField(output,"id",model->int64At(0));
            output.put(',');
            jsonField(output,"name",cleanName(model->stringAt(1)));
            output.put(',');
            jsonField(output,"path",modelPath(objects,parents,model->int64At(0),&paths));
            output.put(',');
            jsonVec3Field(output,"lclTranslation",readVec3(*model,"Lcl Translation"));
            output.put(',');
            jsonVec3Field(output,"lclRotation",readVec3(*model,"Lcl Rotation"));
            output.put(',');
            jsonVec3Field(output,"lclScaling",readVec3(*model,"Lcl Scaling"));
            output.put(',');
            jsonVec3Field(output,"preRotation",readVec3(*model,"PreRotation"));
            output.put(',');
            const   auto    order   =   readInt(*model,"RotationOrder");
            jsonString(output,"rotationOrder");
            output.put(':');
            if (order.has_value()) output << *order;
            else output << "null";
            output.put(',');
            jsonVec3Field(output,"geometricTranslation",readVec3(*model,"Geometric Translation"));
            output.put(',');
            jsonVec3Field(output,"geometricRotation",readVec3(*model,"Geometric Rotation"));
            output.put(',');
            jsonVec3Field(output,"geometricScaling",readVec3(*model,"Geometric Scaling"));
            output.put('}');
        }
        output.put('}');
    }

    /// <summary>
    /// 写入 geometries 数组
    /// </summary>
    /// <param name="output">输出流</param>
    /// <param name="objects">对象表</param>
    /// <param name="parents">父连接索引</param>
    /// <param name="paths">Model 路径缓存</param>
    void    writeGeometries( std::ostream& output
                           , const ObjectMap& objects
                           , const ParentLinks& parents
                           , PathMap& paths)
    {
        output << ",\"geometries\":[";
        NodePtrs    geometries;
        for (const auto& [id,node] : objects)
        {
            (void)id;
            if (node->_name == "Geometry" && (node->stringAt(2) == "Mesh" || node->find("Vertices") != nullptr))
                geometries.push_back(node);
        }
        std::sort(geometries.begin(),geometries.end(),[](const FEFbxNode* left,const FEFbxNode* right)
        {
            return  left->int64At(0) < right->int64At(0);
        });
        for (size_t index = 0; index < geometries.size(); ++index)
        {
            const   FEFbxNode&  geometry    =   *geometries[index];
            if (index != 0) output.put(',');
            output << "{\"id\":" << geometry.int64At(0) << ',';
            jsonField(output,"name",geometry.stringAt(1));
            output.put(',');
            jsonField(output,"cleanName",cleanName(geometry.stringAt(1)));
            output.put(',');
            const   String  modelPath   =   geometryModelPath(objects,parents,geometry.int64At(0),paths);
            jsonField(output,"model",modelPath);
            output.put(',');
            jsonField(output,"modelPath",modelPath);
            output.put(',');
            jsonDoubleNode(output,"vertices",geometry.find("Vertices"));
            output.put(',');
            jsonInt64Node(output,"polygonVertexIndex",geometry.find("PolygonVertexIndex"));
            output.put('}');
        }
        output.put(']');
    }

    /// <summary>
    /// 写入 clusters 数组
    /// </summary>
    /// <param name="output">输出流</param>
    /// <param name="objects">对象表</param>
    /// <param name="parents">父连接索引</param>
    /// <param name="children">子连接索引</param>
    /// <param name="paths">Model 路径缓存</param>
    void    writeClusters( std::ostream& output
                         , const ObjectMap& objects
                         , const ParentLinks& parents
                         , const ChildLinks& children
                         , PathMap& paths)
    {
        output << ",\"clusters\":[";
        NodePtrs    clusters;
        for (const auto& [id,node] : objects)
        {
            (void)id;
            if (node->_name == "Deformer" && node->stringAt(2) == "Cluster")
                clusters.push_back(node);
        }
        std::sort(clusters.begin(),clusters.end(),[&](const FEFbxNode* left,const FEFbxNode* right)
        {
            const   String  leftMesh    =   clusterMeshModel(objects,parents,left->int64At(0),paths);
            const   String  rightMesh   =   clusterMeshModel(objects,parents,right->int64At(0),paths);
            if (leftMesh != rightMesh) return  leftMesh < rightMesh;
            const   String  leftBone    =   clusterBonePath(objects,children,parents,left->int64At(0),paths);
            const   String  rightBone   =   clusterBonePath(objects,children,parents,right->int64At(0),paths);
            if (leftBone != rightBone) return  leftBone < rightBone;
            return  left->int64At(0) < right->int64At(0);
        });
        for (size_t index = 0; index < clusters.size(); ++index)
        {
            const   FEFbxNode&  cluster =   *clusters[index];
            const   int64       id      =   cluster.int64At(0);
            if (index != 0) output.put(',');
            output << "{\"id\":" << id << ',';
            const   String  meshPath    =   clusterMeshModel(objects,parents,id,paths);
            const   String  bonePath    =   clusterBonePath(objects,children,parents,id,paths);
            jsonField(output,"meshModel",meshPath);
            output.put(',');
            jsonField(output,"meshModelPath",meshPath);
            output.put(',');
            jsonField(output,"bone",bonePath);
            output.put(',');
            jsonField(output,"bonePath",bonePath);
            output.put(',');
            jsonInt64Node(output,"indexes",cluster.find("Indexes"));
            output.put(',');
            jsonDoubleNode(output,"weights",cluster.find("Weights"));
            output.put(',');
            jsonDoubleNode(output,"transform",cluster.find("Transform"));
            output.put(',');
            jsonDoubleNode(output,"transformLink",cluster.find("TransformLink"));
            output.put('}');
        }
        output.put(']');
    }

    /// <summary>
    /// 写入 curves 数组;无法映射的曲线也完整保留键时间、值和原始 flags
    /// </summary>
    /// <param name="output">输出流</param>
    /// <param name="objects">对象表</param>
    /// <param name="parents">父连接索引</param>
    /// <param name="paths">Model 路径缓存</param>
    void    writeCurves( std::ostream& output
                       , const ObjectMap& objects
                       , const ParentLinks& parents
                       , PathMap& paths)
    {
        output << ",\"curves\":[";
        struct CurveEntry
        {
            /// <summary>
            /// 曲线对象节点
            /// </summary>
            const FEFbxNode*    _node       =   nullptr;
            /// <summary>
            /// 稳定语义映射
            /// </summary>
            CurveMapping        _mapping;
        };
        using   CurveEntries    =   std::vector<CurveEntry>;
        CurveEntries    entries;
        for (const auto& [id,node] : objects)
        {
            if (node->_name == "AnimationCurve")
                entries.push_back({node,mapCurve(objects,parents,id,paths)});
        }
        std::sort(entries.begin(),entries.end(),[](const CurveEntry& left,const CurveEntry& right)
        {
            const   auto&   a   =   left._mapping;
            const   auto&   b   =   right._mapping;
            if (a._stack != b._stack) return a._stack < b._stack;
            if (a._nodePath != b._nodePath) return a._nodePath < b._nodePath;
            if (a._node != b._node) return a._node < b._node;
            if (a._property != b._property) return a._property < b._property;
            if (a._axis != b._axis) return a._axis < b._axis;
            return left._node->int64At(0) < right._node->int64At(0);
        });
        for (size_t index = 0; index < entries.size(); ++index)
        {
            const   FEFbxNode&  curve   =   *entries[index]._node;
            const   CurveMapping& mapping   =   entries[index]._mapping;
            if (index != 0) output.put(',');
            output << "{\"id\":" << curve.int64At(0) << ',';
            jsonField(output,"stack",mapping._stack);
            output.put(',');
            jsonField(output,"node",mapping._nodePath);
            output.put(',');
            jsonField(output,"nodePath",mapping._nodePath);
            output.put(',');
            jsonField(output,"property",mapping._property);
            output.put(',');
            jsonField(output,"axis",mapping._axis);
            output.put(',');
            jsonInt64Node(output,"times",curve.find("KeyTime"));
            output.put(',');
            const   FEFbxNode*  values  =   curve.find("KeyValueFloat");
            if (values == nullptr)
                values  =   curve.find("KeyValueDouble");
            jsonDoubleNode(output,"values",values);
            output.put(',');
            jsonInt64Node(output,"flags",curve.find("KeyAttrFlags"));
            output.put('}');
        }
        output.put(']');
    }
}

/// <summary>
/// 解析输入 FBX 并写出固定 schema 的 JSON
/// </summary>
/// <param name="argc">命令行参数数量</param>
/// <param name="argv">输入 FBX 与输出 JSON 路径</param>
/// <returns>成功为 0;参数、读写或解析失败为非 0</returns>
int main(int argc,char** argv)
{
    if (argc != 3)
    {
        std::cerr << "usage: fbx.dumpjson <input.fbx> <output.json>\n";
        return  1;
    }
    std::ifstream   input(argv[1],std::ios::binary | std::ios::ate);
    if (!input.is_open())
    {
        std::cerr << "open input failed: " << argv[1] << '\n';
        return  2;
    }
    const   std::streamoff  length  =   input.tellg();
    if (length < 0)
        return  2;
    input.seekg(0,std::ios::beg);
    uint8s  bytes(static_cast<size_t>(length));
    if (!bytes.empty())
        input.read(reinterpret_cast<char*>(bytes.data()),length);
    input.close();

    FEFbxDocument   document;
    FEFbxBinary     binary;
    if (!binary.parseDocument(document,bytes.data(),bytes.size()))
    {
        std::cerr << "parse failed: " << document._error << '\n';
        return  3;
    }
    ObjectMap   objects;
    ParentLinks parents;
    ChildLinks  children;
    PathMap     paths;
    indexConnections(document,objects,parents,children);

    std::ofstream   output(argv[2],std::ios::binary | std::ios::trunc);
    if (!output.is_open())
    {
        std::cerr << "open output failed: " << argv[2] << '\n';
        return  4;
    }
    output.imbue(std::locale::classic());
    output << "{\"version\":" << document._version << ',';
    writeModels(output,objects,parents,paths);
    writeGeometries(output,objects,parents,paths);
    writeClusters(output,objects,parents,children,paths);
    writeCurves(output,objects,parents,paths);
    output << "}\n";
    output.close();
    if (!output)
    {
        std::cerr << "write output failed\n";
        return  5;
    }
    std::cout << "version=" << document._version << " objects=" << objects.size() << '\n';
    return  0;
}
