#pragma     once
#include    "../../../FEMath.hpp"

#include    <variant>

namespace   FE
{
    /// <summary>
    /// FBX 二进制属性类型,字符值与文件中的类型码一致
    /// </summary>
    enum class FEFbxPropertyType : uint8
    {
        /// <summary>
        /// 16 位有符号整数 Y
        /// </summary>
        Int16       =   'Y',
        /// <summary>
        /// 布尔值 C
        /// </summary>
        Bool        =   'C',
        /// <summary>
        /// 32 位有符号整数 I
        /// </summary>
        Int32       =   'I',
        /// <summary>
        /// 32 位浮点 F
        /// </summary>
        Float       =   'F',
        /// <summary>
        /// 64 位浮点 D
        /// </summary>
        Double      =   'D',
        /// <summary>
        /// 64 位有符号整数 L
        /// </summary>
        Int64       =   'L',
        /// <summary>
        /// 原始字节 R
        /// </summary>
        Raw         =   'R',
        /// <summary>
        /// UTF-8 字符串 S
        /// </summary>
        String      =   'S',
        /// <summary>
        /// 32 位浮点数组 f
        /// </summary>
        FloatArray  =   'f',
        /// <summary>
        /// 64 位浮点数组 d
        /// </summary>
        DoubleArray =   'd',
        /// <summary>
        /// 64 位整数数组 l
        /// </summary>
        Int64Array  =   'l',
        /// <summary>
        /// 32 位整数数组 i
        /// </summary>
        Int32Array  =   'i',
        /// <summary>
        /// 布尔数组 b
        /// </summary>
        BoolArray   =   'b'
    };

    class   FEFbxProperty;
    class   FEFbxNode;

    /// <summary>
    /// FBX 属性列表
    /// </summary>
    using   FEFbxProperties     =   std::vector<FEFbxProperty>;
    /// <summary>
    /// FBX 节点列表
    /// </summary>
    using   FEFbxNodes          =   std::vector<FEFbxNode>;
    /// <summary>
    /// FBX 64 位整数数组
    /// </summary>
    using   FEFbxInt64s         =   std::vector<int64>;
    /// <summary>
    /// FBX 双精度数组
    /// </summary>
    using   FEFbxDoubles        =   std::vector<double>;
    /// <summary>
    /// FBX 属性存储值:标量保留读取时的实际类型,数组保留原始数值精度
    /// </summary>
    using   FEFbxPropertyValue  =   std::variant< std::monostate
                                                , bool
                                                , int32
                                                , int64
                                                , float
                                                , double
                                                , String
                                                , uint8s
                                                , floats
                                                , FEFbxDoubles
                                                , uints
                                                , ints
                                                , FEFbxInt64s>;

    /// <summary>
    /// 一个 FBX 节点属性。原始类型码与值同时保留,导出时不做不必要的精度转换
    /// </summary>
    class   FE_API  FEFbxProperty
    {
    public:
        /// <summary>
        /// 属性原始类型码
        /// </summary>
        FEFbxPropertyType   _type   =   FEFbxPropertyType::Int32;
        /// <summary>
        /// 属性值
        /// </summary>
        FEFbxPropertyValue  _value;
    public:
        /// <summary>
        /// 判断属性是否保存指定类型的值
        /// </summary>
        /// <typeparam name="T">variant 中的值类型</typeparam>
        /// <returns>true 表示类型匹配</returns>
        template<typename T>
        bool    is() const
        {
            return  std::holds_alternative<T>(_value);
        }
        /// <summary>
        /// 以 64 位浮点读取标量;整数、布尔、float、double 均可无损转换到 double
        /// </summary>
        /// <param name="fallback">类型不匹配时返回的默认值</param>
        /// <returns>转换后的数值或默认值</returns>
        double  asDouble(double fallback = 0.0) const;
        /// <summary>
        /// 以 64 位有符号整数读取标量
        /// </summary>
        /// <param name="fallback">类型不匹配时返回的默认值</param>
        /// <returns>转换后的整数或默认值</returns>
        int64   asInt64(int64 fallback = 0) const;
        /// <summary>
        /// 以 32 位有符号整数读取标量
        /// </summary>
        /// <param name="fallback">类型不匹配时返回的默认值</param>
        /// <returns>转换后的整数或默认值</returns>
        int32   asInt32(int32 fallback = 0) const;
        /// <summary>
        /// 读取字符串属性;原始字节按 UTF-8 字节序列返回
        /// </summary>
        /// <param name="fallback">非字符串属性的默认值</param>
        /// <returns>字符串或默认值</returns>
        const String&  asString(const String& fallback = String()) const;
        /// <summary>
        /// 将数值数组转换为 double 数组;支持 f/d/i/l/b 数组
        /// </summary>
        /// <returns>转换后的数组;非标量数组属性返回空数组</returns>
        FEFbxDoubles    toDoubles() const;
        /// <summary>
        /// 将数值数组转换为 int64 数组;支持 i/l/b 数组,浮点值按静态转换截断
        /// </summary>
        /// <returns>转换后的数组;非数值数组返回空数组</returns>
        FEFbxInt64s     toInt64s() const;
    public:
        /// <summary>
        /// 创建原始字节属性
        /// </summary>
        /// <param name="value">字节值</param>
        /// <returns>属性对象</returns>
        static  FEFbxProperty  fromRaw(const uint8s& value)
        {
            FEFbxProperty   property;
            property._type     =   FEFbxPropertyType::Raw;
            property._value    =   value;
            return  property;
        }
        /// <summary>
        /// 创建字符串属性
        /// </summary>
        /// <param name="value">字符串值</param>
        /// <returns>属性对象</returns>
        static  FEFbxProperty  fromString(const String& value)
        {
            FEFbxProperty   property;
            property._type     =   FEFbxPropertyType::String;
            property._value    =   value;
            return  property;
        }
        /// <summary>
        /// 创建 int32 属性
        /// </summary>
        /// <param name="value">整数值</param>
        /// <returns>属性对象</returns>
        static  FEFbxProperty  fromInt32(int32 value)
        {
            FEFbxProperty   property;
            property._type     =   FEFbxPropertyType::Int32;
            property._value    =   value;
            return  property;
        }
        /// <summary>
        /// 创建 int64 属性
        /// </summary>
        /// <param name="value">整数值</param>
        /// <returns>属性对象</returns>
        static  FEFbxProperty  fromInt64(int64 value)
        {
            FEFbxProperty   property;
            property._type     =   FEFbxPropertyType::Int64;
            property._value    =   value;
            return  property;
        }
        /// <summary>
        /// 创建 double 属性
        /// </summary>
        /// <param name="value">数值</param>
        /// <returns>属性对象</returns>
        static  FEFbxProperty  number(double value)
        {
            FEFbxProperty   property;
            property._type     =   FEFbxPropertyType::Double;
            property._value    =   value;
            return  property;
        }
        /// <summary>
        /// 创建 double 数组属性
        /// </summary>
        /// <param name="value">数组值</param>
        /// <returns>属性对象</returns>
        static  FEFbxProperty  doubles(const FEFbxDoubles& value)
        {
            FEFbxProperty   property;
            property._type     =   FEFbxPropertyType::DoubleArray;
            property._value    =   value;
            return  property;
        }
        /// <summary>
        /// 创建 int32 数组属性
        /// </summary>
        /// <param name="value">数组值</param>
        /// <returns>属性对象</returns>
        static  FEFbxProperty  int32s(const ints& value)
        {
            FEFbxProperty   property;
            property._type     =   FEFbxPropertyType::Int32Array;
            property._value    =   value;
            return  property;
        }
        /// <summary>
        /// 创建 int64 数组属性
        /// </summary>
        /// <param name="value">数组值</param>
        /// <returns>属性对象</returns>
        static  FEFbxProperty  int64s(const FEFbxInt64s& value)
        {
            FEFbxProperty   property;
            property._type     =   FEFbxPropertyType::Int64Array;
            property._value    =   value;
            return  property;
        }
    };

    /// <summary>
    /// FBX 文件中的一个嵌套节点
    /// </summary>
    class   FE_API  FEFbxNode
    {
    public:
        /// <summary>
        /// 节点名称,如 Objects、Geometry、AnimationCurve
        /// </summary>
        String              _name;
        /// <summary>
        /// 节点直接属性列表
        /// </summary>
        FEFbxProperties     _properties;
        /// <summary>
        /// 子节点列表
        /// </summary>
        FEFbxNodes          _children;
        /// <summary>
        /// 是否显式写入子节点终止空记录;空容器也可能为 true
        /// </summary>
        bool                _hasChildTerminator =   false;
    public:
        /// <summary>
        /// 按名称查找第一个直接子节点
        /// </summary>
        /// <param name="name">节点名</param>
        /// <returns>子节点指针;不存在时返回 nullptr</returns>
        const FEFbxNode*    find(const char* name) const;
        /// <summary>
        /// 按名称查找第一个直接子节点(可写)
        /// </summary>
        /// <param name="name">节点名</param>
        /// <returns>子节点指针;不存在时返回 nullptr</returns>
        FEFbxNode*          find(const char* name);
        /// <summary>
        /// 获取指定索引的属性
        /// </summary>
        /// <param name="index">属性下标</param>
        /// <returns>属性指针;越界时返回 nullptr</returns>
        const FEFbxProperty* property(size_t index) const;
        /// <summary>
        /// 读取指定下标属性的字符串
        /// </summary>
        /// <param name="index">属性下标</param>
        /// <param name="fallback">缺省值</param>
        /// <returns>属性字符串或缺省值</returns>
        String              stringAt(size_t index,const String& fallback = String()) const;
        /// <summary>
        /// 读取指定下标属性的 64 位整数
        /// </summary>
        /// <param name="index">属性下标</param>
        /// <param name="fallback">缺省值</param>
        /// <returns>属性整数或缺省值</returns>
        int64               int64At(size_t index,int64 fallback = 0) const;
        /// <summary>
        /// 读取指定下标属性的 double 值
        /// </summary>
        /// <param name="index">属性下标</param>
        /// <param name="fallback">缺省值</param>
        /// <returns>属性数值或缺省值</returns>
        double              doubleAt(size_t index,double fallback = 0.0) const;
    };

    /// <summary>
    /// 完整 FBX 二进制文档的原始节点树。仅作为解析层数据,不进入渲染对象模型
    /// </summary>
    class   FE_API  FEFbxDocument
    {
    public:
        /// <summary>
        /// 文件版本,如 7400、7500、7700
        /// </summary>
        uint32              _version    =   0;
        /// <summary>
        /// 顶层节点
        /// </summary>
        FEFbxNodes          _roots;
        /// <summary>
        /// 最近一次错误的可读描述
        /// </summary>
        String              _error;
    public:
        /// <summary>
        /// 递归统计节点数量(含所有层级)
        /// </summary>
        /// <returns>节点总数</returns>
        size_t              nodeCount() const;
    };

    /// <summary>
    /// 自研 FBX 二进制读写器。不依赖 FBX SDK、Assimp、zlib 或其他外部代码
    /// </summary>
    class   FE_API  FEFbxBinary
    {
    public:
        /// <summary>
        /// 支持的最小主流二进制版本(FBX 6.x)
        /// </summary>
        static constexpr uint32 MinVersion  =   6000;
        /// <summary>
        /// 已验证的最高主流版本(FBX 2020)
        /// </summary>
        static constexpr uint32 MaxVersion  =   7700;
        /// <summary>
        /// 7500 起节点记录使用 64 位长度字段
        /// </summary>
        static constexpr uint32 LargeNodeVersion    =   7500;
    public:
        /// <summary>
        /// 从内存字节流解析完整 FBX 节点树
        /// </summary>
        /// <param name="document">输出文档;失败时内容为部分解析结果且 _error 有值</param>
        /// <param name="data">输入字节首地址</param>
        /// <param name="size">输入字节数</param>
        /// <returns>true 表示文件头、全部节点记录与属性均通过边界校验</returns>
        bool    parseDocument(FEFbxDocument& document,const uint8* data,size_t size);
        /// <summary>
        /// 读取并解析磁盘 FBX 文件
        /// </summary>
        /// <param name="document">输出文档</param>
        /// <param name="file">文件路径</param>
        /// <returns>true 表示成功</returns>
        bool    parseFile(FEFbxDocument& document,const String& file);
        /// <summary>
        /// 将文档序列化为未压缩的 FBX 7400 二进制字节流
        /// </summary>
        /// <param name="document">待写出的文档;_version 可指定 6000~7700</param>
        /// <param name="output">输出字节,追加写入</param>
        /// <returns>true 表示版本与节点大小可编码</returns>
        bool    write(const FEFbxDocument& document,uint8s& output);
        /// <summary>
        /// 将文档写入磁盘
        /// </summary>
        /// <param name="document">待写出的文档</param>
        /// <param name="file">目标路径</param>
        /// <returns>true 表示文件写入成功</returns>
        bool    writeFile(const FEFbxDocument& document,const String& file);
    };
}
