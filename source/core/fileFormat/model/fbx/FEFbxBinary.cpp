#include    "../../../../inc/fileFormat/model/fbx/FEFbxBinary.hpp"

#include    <algorithm>
#include    <array>
#include    <cstring>
#include    <fstream>
#include    <limits>
#include    <stdexcept>

namespace   FE
{
    namespace
    {
        /// <summary>
        /// 通用数值数组别名,保留 decodeArray 的元素类型
        /// </summary>
        template<typename T>
        using   ArrayValues =   std::vector<T>;
        /// <summary>
        /// 霍夫曼码长计数数组
        /// </summary>
        using   HuffmanCodeCounts   =   std::array<uint32,16>;
        /// <summary>
        /// 节点树深度优先遍历栈
        /// </summary>
        using   FEFbxNodeStack      =   std::vector<const FEFbxNode*>;

        /// <summary>
        /// FBX 二进制文件头魔术串(含两个空格与结尾 0x00 前的固定布局)
        /// </summary>
        constexpr   uint8   kMagic[21] =
        {
            'K','a','y','d','a','r','a',' ','F','B','X',' ','B','i','n','a','r','y',' ',' ',0x00
        };
        /// <summary>
        /// 单个数组属性允许展开的最大字节数,防止伪造长度导致巨额分配
        /// </summary>
        constexpr   size_t  kMaxArrayBytes   =   512ull * 1024ull * 1024ull;
        /// <summary>
        /// 递归节点最大深度,防止损坏文件造成栈溢出
        /// </summary>
        constexpr   uint32  kMaxNodeDepth    =   512;

        /// <summary>
        /// 小端字节读取器。所有读取均先检查剩余长度,不暴露无边界指针运算
        /// </summary>
        class   FEFbxReader
        {
        public:
            /// <summary>
            /// 构造读取器
            /// </summary>
            /// <param name="data">数据首地址</param>
            /// <param name="size">数据长度</param>
            FEFbxReader(const uint8* data,size_t size)
                :_data(data),_size(size)
            {}
            /// <summary>
            /// 获取当前偏移
            /// </summary>
            /// <returns>当前偏移</returns>
            size_t  position() const    { return  _pos; }
            /// <summary>
            /// 获取总长度
            /// </summary>
            /// <returns>总长度</returns>
            size_t  size() const        { return  _size; }
            /// <summary>
            /// 判断剩余字节数
            /// </summary>
            /// <param name="count">需要的字节数</param>
            /// <returns>true 表示可安全读取</returns>
            bool    available(size_t count) const
            {
                return  count <= _size && _pos <= _size - count;
            }
            /// <summary>
            /// 读取无符号小端整数
            /// </summary>
            /// <typeparam name="T">整数类型</typeparam>
            /// <param name="value">输出值</param>
            /// <returns>true 表示读取成功</returns>
            template<typename T>
            bool    readLE(T& value)
            {
                static_assert(std::is_integral<T>::value,"integer required");
                if (!available(sizeof(T)))
                    return  false;
                using   U   =   typename std::make_unsigned<T>::type;
                U   result  =   0;
                for (size_t i = 0; i < sizeof(T); ++i)
                    result  |=  U(_data[_pos + i]) << (i * 8);
                std::memcpy(&value,&result,sizeof(T));
                _pos    +=  sizeof(T);
                return  true;
            }
            /// <summary>
            /// 读取 IEEE-754 单/双精度浮点(文件规定小端)
            /// </summary>
            /// <typeparam name="T">float 或 double</typeparam>
            /// <param name="value">输出值</param>
            /// <returns>true 表示读取成功</returns>
            template<typename T>
            bool    readFloat(T& value)
            {
                static_assert(std::is_floating_point<T>::value,"floating point required");
                using   U   =   typename std::conditional<sizeof(T) == 8,uint64,uint32>::type;
                U   bits    =   0;
                if (!readLE(bits))
                    return  false;
                std::memcpy(&value,&bits,sizeof(T));
                return  true;
            }
            /// <summary>
            /// 读取原始字节
            /// </summary>
            /// <param name="output">输出缓冲区,可为 nullptr 仅跳过</param>
            /// <param name="count">字节数</param>
            /// <returns>true 表示读取成功</returns>
            bool    readBytes(void* output,size_t count)
            {
                if (!available(count))
                    return  false;
                if (output != nullptr && count != 0)
                    std::memcpy(output,_data + _pos,count);
                _pos    +=  count;
                return  true;
            }
            /// <summary>
            /// 读取字符串字节
            /// </summary>
            /// <param name="length">字节长度</param>
            /// <param name="value">输出字符串</param>
            /// <returns>true 表示读取成功</returns>
            bool    readString(size_t length,String& value)
            {
                if (!available(length))
                    return  false;
                value.assign(reinterpret_cast<const char*>(_data + _pos),length);
                _pos    +=  length;
                return  true;
            }
            /// <summary>
            /// 跳到指定绝对偏移
            /// </summary>
            /// <param name="position">目标偏移</param>
            /// <returns>true 表示目标位于数据范围内</returns>
            bool    seek(size_t position)
            {
                if (position > _size)
                    return  false;
                _pos    =   position;
                return  true;
            }
        private:
            /// <summary>
            /// 数据首地址
            /// </summary>
            const uint8*   _data   =   nullptr;
            /// <summary>
            /// 数据总长度
            /// </summary>
            size_t          _size   =   0;
            /// <summary>
            /// 当前读取位置
            /// </summary>
            size_t          _pos    =   0;
        };

        /// <summary>
        /// 位序为 LSB 的 Deflate 比特读取器
        /// </summary>
        class   FEFbxBitReader
        {
        public:
            /// <summary>
            /// 构造比特读取器
            /// </summary>
            /// <param name="data">Deflate 数据</param>
            /// <param name="size">数据长度</param>
            FEFbxBitReader(const uint8* data,size_t size)
                :_data(data),_size(size)
            {}
            /// <summary>
            /// 读取至多 32 位
            /// </summary>
            /// <param name="count">位数(0~32)</param>
            /// <returns>按读取顺序组成的整数值</returns>
            uint32  readBits(uint32 count)
            {
                uint32  value   =   0;
                for (uint32 i = 0; i < count; ++i)
                    value |= readBit() << i;
                return  value;
            }
            /// <summary>
            /// 读取一个比特
            /// </summary>
            /// <returns>0 或 1;越界时抛出异常</returns>
            uint32  readBit()
            {
                if (_bits == 0)
                {
                    if (_pos >= _size)
                        throw   std::runtime_error("deflate: unexpected end of stream");
                    _current    =   _data[_pos++];
                    _bits       =   8;
                }
                const   uint32  result  =   _current & 1u;
                _current    >>=  1;
                --_bits;
                return  result;
            }
            /// <summary>
            /// 对齐到下一个字节边界
            /// </summary>
            void    alignByte()
            {
                _current    =   0;
                _bits       =   0;
            }
            /// <summary>
            /// 获取当前字节位置(仅在 alignByte 后用于存储块)
            /// </summary>
            /// <returns>字节偏移</returns>
            size_t  bytePosition() const { return  _pos; }
            /// <summary>
            /// 读取一个已对齐字节
            /// </summary>
            /// <returns>字节值</returns>
            uint8   readByte()
            {
                if (_pos >= _size)
                    throw   std::runtime_error("deflate: unexpected stored block");
                return  _data[_pos++];
            }
        private:
            /// <summary>
            /// 压缩数据
            /// </summary>
            const uint8*   _data   =   nullptr;
            /// <summary>
            /// 数据长度
            /// </summary>
            size_t          _size   =   0;
            /// <summary>
            /// 下一字节位置
            /// </summary>
            size_t          _pos    =   0;
            /// <summary>
            /// 当前字节剩余位
            /// </summary>
            uint32          _current    =   0;
            /// <summary>
            /// 剩余位数
            /// </summary>
            uint32          _bits       =   0;
        };

        /// <summary>
        /// Deflate 霍夫曼解码树。码字按传输位序插入,解码时每读一位走一层
        /// </summary>
        class   FEFbxHuffman
        {
        public:
            /// <summary>
            /// 树节点:两个孩子或一个符号
            /// </summary>
            struct  Entry
            {
                /// <summary>
                /// 孩子下标,-1 表示不存在
                /// </summary>
                int     _child[2]   =   {-1,-1};
                /// <summary>
                /// 叶子符号,-1 表示内部节点
                /// </summary>
                int     _symbol     =   -1;
            };
            /// <summary>
            /// 根据每个符号的码长构造树
            /// </summary>
            /// <param name="lengths">符号码长,0 表示不使用</param>
            /// <returns>true 表示是完整或允许的不完整霍夫曼码</returns>
            bool    build(const uint8s& lengths)
            {
                _entries.clear();
                _entries.emplace_back();
                HuffmanCodeCounts   counts{};
                for (uint8 length : lengths)
                {
                    if (length > 15)
                        return  false;
                    if (length != 0)
                        ++counts[length];
                }
                HuffmanCodeCounts   nextCode{};
                uint32  code    =   0;
                for (uint32 bits = 1; bits <= 15; ++bits)
                {
                    code    =   (code + counts[bits - 1]) << 1;
                    nextCode[bits]  =   code;
                }
                for (size_t symbol = 0; symbol < lengths.size(); ++symbol)
                {
                    const   uint32  length  =   lengths[symbol];
                    if (length == 0)
                        continue;
                    uint32  value   =   nextCode[length]++;
                    int     index   =   0;
                    /// Deflate 规范码字从 MSB 开始,而比特读取器先读到它的 MSB;
                    /// 因此这里按常规码字从高位到低位插入。
                    for (uint32 bit = 0; bit < length; ++bit)
                    {
                        const   uint32  direction   =   (value >> (length - bit - 1)) & 1u;
                        int     next    =   _entries[index]._child[direction];
                        if (next < 0)
                        {
                            next    =   int(_entries.size());
                            _entries[index]._child[direction]    =   next;
                            _entries.emplace_back();
                        }
                        index   =   next;
                    }
                    if (_entries[index]._symbol >= 0)
                        return  false;
                    _entries[index]._symbol =   int(symbol);
                }
                return  true;
            }
            /// <summary>
            /// 从比特流解码一个符号
            /// </summary>
            /// <param name="reader">比特读取器</param>
            /// <returns>解码得到的符号</returns>
            int     decode(FEFbxBitReader& reader) const
            {
                int index   =   0;
                for (uint32 depth = 0; depth < 16; ++depth)
                {
                    if (_entries[index]._symbol >= 0)
                        return  _entries[index]._symbol;
                    const   uint32  bit     =   reader.readBit();
                    const   int     next    =   _entries[index]._child[bit];
                    if (next < 0)
                        throw   std::runtime_error("deflate: invalid huffman code");
                    index   =   next;
                }
                if (_entries[index]._symbol >= 0)
                    return  _entries[index]._symbol;
                throw   std::runtime_error("deflate: huffman code too long");
            }
        private:
            /// <summary>
            /// 霍夫曼树节点列表
            /// </summary>
            using   Entries =   std::vector<Entry>;

            /// <summary>
            /// 树节点数组,下标 0 为根
            /// </summary>
            Entries         _entries;
        };

        /// <summary>
        /// 长度码 29 个的基础长度
        /// </summary>
        constexpr   uint32  kLengthBase[29] =
        {
            3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258
        };
        /// <summary>
        /// 长度码额外位数
        /// </summary>
        constexpr   uint32  kLengthExtra[29] =
        {
            0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
        };
        /// <summary>
        /// 距离码 30 个的基础距离
        /// </summary>
        constexpr   uint32  kDistanceBase[30] =
        {
            1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,
            4097,6145,8193,12289,16385,24577
        };
        /// <summary>
        /// 距离码额外位数
        /// </summary>
        constexpr   uint32  kDistanceExtra[30] =
        {
            0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13
        };

        /// <summary>
        /// 解压一段 raw DEFLATE 数据
        /// </summary>
        /// <param name="data">压缩数据</param>
        /// <param name="size">压缩字节数</param>
        /// <param name="expected">预期解压字节数</param>
        /// <returns>解压后的字节数组</returns>
        uint8s  inflateRaw(const uint8* data,size_t size,size_t expected)
        {
            if (expected > kMaxArrayBytes)
                throw   std::runtime_error("fbx: array exceeds safety limit");
            uint8s  output(expected,0);
            size_t  written =   0;
            FEFbxBitReader  reader(data,size);
            bool    final   =   false;
            while (!final)
            {
                final   =   reader.readBits(1) != 0;
                const   uint32  type    =   reader.readBits(2);
                if (type == 0)
                {
                    reader.alignByte();
                    const   uint16  length  =   uint16(reader.readByte() | (reader.readByte() << 8));
                    const   uint16  inverse =   uint16(reader.readByte() | (reader.readByte() << 8));
                    if (uint16(~length) != inverse)
                        throw   std::runtime_error("deflate: stored length mismatch");
                    for (uint32 i = 0; i < length; ++i)
                    {
                        if (written >= expected)
                            throw   std::runtime_error("deflate: output exceeds expected size");
                        output[written++]   =   reader.readByte();
                    }
                    continue;
                }

                FEFbxHuffman    literalTree;
                FEFbxHuffman    distanceTree;
                if (type == 1)
                {
                    uint8s  literalLengths(288,0);
                    for (uint32 i = 0; i <= 143; ++i) literalLengths[i] = 8;
                    for (uint32 i = 144; i <= 255; ++i) literalLengths[i] = 9;
                    for (uint32 i = 256; i <= 279; ++i) literalLengths[i] = 7;
                    for (uint32 i = 280; i <= 287; ++i) literalLengths[i] = 8;
                    if (!literalTree.build(literalLengths))
                        throw   std::runtime_error("deflate: invalid fixed literal tree");
                    uint8s  distanceLengths(32,5);
                    if (!distanceTree.build(distanceLengths))
                        throw   std::runtime_error("deflate: invalid fixed distance tree");
                }
                else if (type == 2)
                {
                    const   uint32  literalCount    =   reader.readBits(5) + 257;
                    const   uint32  distanceCount   =   reader.readBits(5) + 1;
                    const   uint32  codeCount       =   reader.readBits(4) + 4;
                    if (literalCount > 286 || distanceCount > 30 || codeCount > 19)
                        throw   std::runtime_error("deflate: dynamic table count invalid");
                    static constexpr uint32 kOrder[19] =
                    {
                        16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
                    };
                    uint8s  codeLengths(19,0);
                    for (uint32 i = 0; i < codeCount; ++i)
                        codeLengths[kOrder[i]] = uint8(reader.readBits(3));
                    FEFbxHuffman    codeTree;
                    if (!codeTree.build(codeLengths))
                        throw   std::runtime_error("deflate: invalid code-length tree");
                    uint8s  allLengths(literalCount + distanceCount,0);
                    for (uint32 i = 0; i < allLengths.size();)
                    {
                        const   int symbol  =   codeTree.decode(reader);
                        if (symbol >= 0 && symbol <= 15)
                        {
                            if (i >= allLengths.size())
                                throw   std::runtime_error("deflate: too many code lengths");
                            allLengths[i++] =   uint8(symbol);
                        }
                        else if (symbol == 16)
                        {
                            if (i == 0)
                                throw   std::runtime_error("deflate: repeat without previous code");
                            const   uint32  repeat  =   reader.readBits(2) + 3;
                            const   uint8   value   =   allLengths[i - 1];
                            for (uint32 r = 0; r < repeat && i < allLengths.size(); ++r)
                                allLengths[i++] =   value;
                        }
                        else if (symbol == 17)
                        {
                            const   uint32  repeat  =   reader.readBits(3) + 3;
                            for (uint32 r = 0; r < repeat && i < allLengths.size(); ++r)
                                allLengths[i++] =   0;
                        }
                        else if (symbol == 18)
                        {
                            const   uint32  repeat  =   reader.readBits(7) + 11;
                            for (uint32 r = 0; r < repeat && i < allLengths.size(); ++r)
                                allLengths[i++] =   0;
                        }
                        else
                        {
                            throw   std::runtime_error("deflate: invalid code-length symbol");
                        }
                    }
                    uint8s  literalLengths(allLengths.begin(),allLengths.begin() + literalCount);
                    uint8s  distanceLengths(allLengths.begin() + literalCount,allLengths.end());
                    if (!literalTree.build(literalLengths) || !distanceTree.build(distanceLengths))
                        throw   std::runtime_error("deflate: invalid dynamic tree");
                }
                else
                {
                    throw   std::runtime_error("deflate: reserved block type");
                }

                while (true)
                {
                    const   int symbol  =   literalTree.decode(reader);
                    if (symbol < 256)
                    {
                        if (written >= expected)
                            throw   std::runtime_error("deflate: output exceeds expected size");
                        output[written++]   =   uint8(symbol);
                        continue;
                    }
                    if (symbol == 256)
                        break;
                    if (symbol < 257 || symbol >= 286)
                        throw   std::runtime_error("deflate: invalid length symbol");
                    const   uint32  lengthIndex =   uint32(symbol - 257);
                    uint32  length  =   kLengthBase[lengthIndex]
                                    +   reader.readBits(kLengthExtra[lengthIndex]);
                    const   int distanceSymbol =   distanceTree.decode(reader);
                    if (distanceSymbol < 0 || distanceSymbol >= 30)
                        throw   std::runtime_error("deflate: invalid distance symbol");
                    const   uint32  distance    =   kDistanceBase[distanceSymbol]
                                                +   reader.readBits(kDistanceExtra[distanceSymbol]);
                    if (distance == 0 || distance > written)
                        throw   std::runtime_error("deflate: invalid back reference");
                    for (uint32 i = 0; i < length; ++i)
                    {
                        if (written >= expected)
                            throw   std::runtime_error("deflate: output exceeds expected size");
                        output[written] =   output[written - distance];
                        ++written;
                    }
                }
            }
            if (written != expected)
                throw   std::runtime_error("deflate: output size mismatch");
            return  output;
        }

        /// <summary>
        /// 计算 Zlib Adler-32 校验值
        /// </summary>
        /// <param name="data">数据</param>
        /// <param name="size">长度</param>
        /// <returns>Adler-32 值</returns>
        uint32  adler32(const uint8* data,size_t size)
        {
            uint32  a   =   1;
            uint32  b   =   0;
            for (size_t i = 0; i < size; ++i)
            {
                a   =   (a + data[i]) % 65521;
                b   =   (b + a) % 65521;
            }
            return  (b << 16) | a;
        }

        /// <summary>
        /// 从 Zlib 流解压数组属性
        /// </summary>
        /// <param name="compressed">压缩字节</param>
        /// <param name="expected">预期输出字节数</param>
        /// <returns>解压后的原始小端数据</returns>
        uint8s  inflateZlib(const uint8s& compressed,size_t expected)
        {
            if (compressed.size() < 6)
                throw   std::runtime_error("fbx: zlib stream too short");
            const   uint32  header  =   (uint32(compressed[0]) << 8) | compressed[1];
            if ((compressed[0] & 0x0f) != 8 || (compressed[0] >> 4) > 7
                || (header % 31) != 0 || (compressed[1] & 0x20) != 0)
            {
                throw   std::runtime_error("fbx: unsupported zlib header");
            }
            uint8s  result  =   inflateRaw(compressed.data() + 2,compressed.size() - 6,expected);
            const   size_t  tail    =   compressed.size() - 4;
            const   uint32  stored  =   (uint32(compressed[tail]) << 24)
                                    |   (uint32(compressed[tail + 1]) << 16)
                                    |   (uint32(compressed[tail + 2]) << 8)
                                    |   uint32(compressed[tail + 3]);
            if (stored != adler32(result.data(),result.size()))
                throw   std::runtime_error("fbx: zlib adler32 mismatch");
            return  result;
        }

        /// <summary>
        /// 从原始小端字节构造数值数组属性
        /// </summary>
        /// <typeparam name="T">元素类型</typeparam>
        /// <param name="bytes">原始字节</param>
        /// <param name="count">元素数量</param>
        /// <returns>转换后的元素数组</returns>
        template<typename T>
        ArrayValues<T>  decodeArray(const uint8s& bytes,size_t count)
        {
            if (count > bytes.size() / sizeof(T))
                throw   std::runtime_error("fbx: truncated numeric array");
            ArrayValues<T>  values(count);
            if (count != 0)
                std::memcpy(values.data(),bytes.data(),count * sizeof(T));
            return  values;
        }

        /// <summary>
        /// 解析一个属性
        /// </summary>
        /// <param name="reader">文件读取器</param>
        /// <param name="property">输出属性</param>
        /// <returns>true 表示成功;false 仅用于无法继续的边界错误</returns>
        bool    readProperty(FEFbxReader& reader,FEFbxProperty& property)
        {
            char    typeCode    =   0;
            if (!reader.readBytes(&typeCode,1))
                return  false;
            property._type  =   static_cast<FEFbxPropertyType>(typeCode);
            switch (property._type)
            {
            case FEFbxPropertyType::Int16:
                {
                    int16   value   =   0;
                    if (!reader.readLE(value)) return false;
                    property._value =   int32(value);
                }
                return  true;
            case FEFbxPropertyType::Bool:
                {
                    uint8   value   =   0;
                    if (!reader.readLE(value)) return false;
                    property._value =   value != 0;
                }
                return  true;
            case FEFbxPropertyType::Int32:
                {
                    int32   value   =   0;
                    if (!reader.readLE(value)) return false;
                    property._value =   value;
                }
                return  true;
            case FEFbxPropertyType::Float:
                {
                    float   value   =   0;
                    if (!reader.readFloat(value)) return false;
                    property._value =   value;
                }
                return  true;
            case FEFbxPropertyType::Double:
                {
                    double  value   =   0;
                    if (!reader.readFloat(value)) return false;
                    property._value =   value;
                }
                return  true;
            case FEFbxPropertyType::Int64:
                {
                    int64   value   =   0;
                    if (!reader.readLE(value)) return false;
                    property._value =   value;
                }
                return  true;
            case FEFbxPropertyType::Raw:
            case FEFbxPropertyType::String:
                {
                    uint32  length  =   0;
                    if (!reader.readLE(length) || !reader.available(length))
                        return  false;
                    if (property._type == FEFbxPropertyType::String)
                    {
                        String  value;
                        if (!reader.readString(length,value)) return false;
                        property._value =   std::move(value);
                    }
                    else
                    {
                        uint8s  value(length);
                        if (!reader.readBytes(value.data(),length)) return false;
                        property._value =   std::move(value);
                    }
                }
                return  true;
            case FEFbxPropertyType::FloatArray:
            case FEFbxPropertyType::DoubleArray:
            case FEFbxPropertyType::Int64Array:
            case FEFbxPropertyType::Int32Array:
            case FEFbxPropertyType::BoolArray:
                break;
            default:
                return  false;
            }

            uint32  count       =   0;
            uint32  encoding    =   0;
            uint32  compressedLength   =   0;
            if (!reader.readLE(count) || !reader.readLE(encoding) || !reader.readLE(compressedLength))
                return  false;
            size_t  elementSize =   0;
            switch (property._type)
            {
            case FEFbxPropertyType::FloatArray:    elementSize =   4;  break;
            case FEFbxPropertyType::DoubleArray:   elementSize =   8;  break;
            case FEFbxPropertyType::Int64Array:    elementSize =   8;  break;
            case FEFbxPropertyType::Int32Array:    elementSize =   4;  break;
            case FEFbxPropertyType::BoolArray:     elementSize =   1;  break;
            default:    return  false;
            }
            if (count > kMaxArrayBytes / elementSize)
                return  false;
            const   size_t  rawSize =   size_t(count) * elementSize;
            if (encoding > 1 || (encoding == 0 && compressedLength != rawSize))
                return  false;
            uint8s  bytes;
            if (encoding == 0)
            {
                bytes.resize(rawSize);
                if (!reader.readBytes(bytes.data(),rawSize))
                    return  false;
            }
            else
            {
                if (compressedLength > kMaxArrayBytes || !reader.available(compressedLength))
                    return  false;
                uint8s  compressed(compressedLength);
                if (!reader.readBytes(compressed.data(),compressedLength))
                    return  false;
                try
                {
                    bytes   =   inflateZlib(compressed,rawSize);
                }
                catch (const std::exception&)
                {
                    return  false;
                }
            }
            try
            {
            switch (property._type)
            {
            case FEFbxPropertyType::FloatArray:
                property._value =   decodeArray<float>(bytes,count);
                break;
            case FEFbxPropertyType::DoubleArray:
                property._value =   decodeArray<double>(bytes,count);
                break;
            case FEFbxPropertyType::Int64Array:
                property._value =   decodeArray<int64>(bytes,count);
                break;
            case FEFbxPropertyType::Int32Array:
                property._value =   decodeArray<int>(bytes,count);
                break;
            case FEFbxPropertyType::BoolArray:
                {
                    uints   values(count);
                    for (uint32 i = 0; i < count; ++i)
                        values[i]   =   bytes[i] != 0 ? 1u : 0u;
                    property._value =   std::move(values);
                }
                break;
            default:
                return  false;
            }
            }
            catch (const std::exception&)
            {
                return  false;
            }
            return  true;
        }

        /// <summary>
        /// 递归读取节点记录
        /// </summary>
        /// <param name="reader">文件读取器</param>
        /// <param name="version">FBX 版本</param>
        /// <param name="depth">当前深度</param>
        /// <param name="node">输出节点</param>
        /// <param name="isNull">是否为终止空记录</param>
        /// <returns>true 表示成功</returns>
        bool    readNode(FEFbxReader& reader,uint32 version,uint32 depth,FEFbxNode& node,bool& isNull)
        {
            if (depth > kMaxNodeDepth)
                return  false;
            const   size_t  start   =   reader.position();
            uint64  endOffset   =   0;
            uint64  propertyCount   =   0;
            uint64  propertyLength  =   0;
            if (version >= FEFbxBinary::LargeNodeVersion)
            {
                if (!reader.readLE(endOffset) || !reader.readLE(propertyCount) || !reader.readLE(propertyLength))
                    return  false;
            }
            else
            {
                uint32  end32   =   0;
                uint32  count32 =   0;
                uint32  length32    =   0;
                if (!reader.readLE(end32) || !reader.readLE(count32) || !reader.readLE(length32))
                    return  false;
                endOffset   =   end32;
                propertyCount   =   count32;
                propertyLength  =   length32;
            }
            uint8   nameLength  =   0;
            if (!reader.readLE(nameLength))
                return  false;
            isNull  =   endOffset == 0 && propertyCount == 0 && propertyLength == 0 && nameLength == 0;
            if (isNull)
            {
                node    =   FEFbxNode();
                return  true;
            }
            if (endOffset <= start || endOffset > reader.size()
                || propertyCount > 1000000 || propertyLength > reader.size())
            {
                return  false;
            }
            if (!reader.readString(nameLength,node._name))
                return  false;
            const   size_t  propertiesStart =   reader.position();
            if (propertyLength > reader.size() - propertiesStart)
                return  false;
            for (uint64 i = 0; i < propertyCount; ++i)
            {
                FEFbxProperty   property;
                if (!readProperty(reader,property))
                    return  false;
                node._properties.push_back(std::move(property));
            }
            if (reader.position() != propertiesStart + size_t(propertyLength))
                return  false;
            while (reader.position() < endOffset)
            {
                FEFbxNode   child;
                bool        childNull   =   false;
                if (!readNode(reader,version,depth + 1,child,childNull))
                    return  false;
                if (childNull)
                {
                    node._hasChildTerminator    =   true;
                    break;
                }
                node._children.push_back(std::move(child));
            }
            return  reader.position() == size_t(endOffset);
        }

        /// <summary>
        /// 向字节流追加小端值
        /// </summary>
        /// <typeparam name="T">整数或浮点类型</typeparam>
        /// <param name="output">输出字节</param>
        /// <param name="value">待写入值</param>
        template<typename T>
        void    appendLE(uint8s& output,T value)
        {
            using   U   =   typename std::conditional<std::is_floating_point<T>::value,
                                    typename std::conditional<sizeof(T) == 8,uint64,uint32>::type,T>::type;
            U   bits;
            std::memcpy(&bits,&value,sizeof(T));
            for (size_t i = 0; i < sizeof(T); ++i)
                output.push_back(uint8((bits >> (i * 8)) & 0xff));
        }

        /// <summary>
        /// 追加字符串原始字节
        /// </summary>
        /// <param name="output">输出字节</param>
        /// <param name="text">字符串</param>
        void    appendBytes(uint8s& output,const String& text)
        {
            output.insert(output.end(),text.begin(),text.end());
        }

        /// <summary>
        /// 计算节点终止记录长度
        /// </summary>
        /// <param name="version">FBX 版本</param>
        /// <returns>空记录字节数</returns>
        size_t  nullRecordSize(uint32 version)
        {
            return  version >= FEFbxBinary::LargeNodeVersion ? 25u : 13u;
        }

        /// <summary>
        /// 写入一个属性
        /// </summary>
        /// <param name="output">输出字节</param>
        /// <param name="property">待写属性</param>
        /// <returns>true 表示 variant 与类型码匹配</returns>
        bool    writeProperty(uint8s& output,const FEFbxProperty& property)
        {
            output.push_back(uint8(property._type));
            switch (property._type)
            {
            case FEFbxPropertyType::Int16:
                appendLE<int16>(output,int16(property.asInt32()));
                return  true;
            case FEFbxPropertyType::Bool:
                output.push_back(property.asInt64() != 0 ? 1 : 0);
                return  true;
            case FEFbxPropertyType::Int32:
                appendLE(output,property.asInt32());
                return  true;
            case FEFbxPropertyType::Float:
                appendLE(output,float(property.asDouble()));
                return  true;
            case FEFbxPropertyType::Double:
                appendLE(output,property.asDouble());
                return  true;
            case FEFbxPropertyType::Int64:
                appendLE(output,property.asInt64());
                return  true;
            case FEFbxPropertyType::String:
            case FEFbxPropertyType::Raw:
                {
                    if (property._type == FEFbxPropertyType::String)
                    {
                        const   String& text    =   property.asString();
                        appendLE(output,uint32(text.size()));
                        appendBytes(output,text);
                    }
                    else
                    {
                        const   auto* bytes =   std::get_if<uint8s>(&property._value);
                        const   uint32  length  =   bytes == nullptr ? 0 : uint32(bytes->size());
                        appendLE(output,length);
                        if (bytes != nullptr)
                            output.insert(output.end(),bytes->begin(),bytes->end());
                    }
                    return  true;
                }
            case FEFbxPropertyType::FloatArray:
            case FEFbxPropertyType::DoubleArray:
            case FEFbxPropertyType::Int64Array:
            case FEFbxPropertyType::Int32Array:
            case FEFbxPropertyType::BoolArray:
                break;
            default:
                return  false;
            }

            FEFbxDoubles    doubles;
            FEFbxInt64s     integers;
            size_t          elementSize =   0;
            bool            useIntegers =   false;
            switch (property._type)
            {
            case FEFbxPropertyType::FloatArray:
                doubles =   property.toDoubles();  elementSize = 4; break;
            case FEFbxPropertyType::DoubleArray:
                doubles =   property.toDoubles();  elementSize = 8; break;
            case FEFbxPropertyType::Int64Array:
                integers    =   property.toInt64s(); elementSize = 8; useIntegers = true; break;
            case FEFbxPropertyType::Int32Array:
                integers    =   property.toInt64s(); elementSize = 4; useIntegers = true; break;
            case FEFbxPropertyType::BoolArray:
                integers    =   property.toInt64s(); elementSize = 1; useIntegers = true; break;
            default:
                return  false;
            }
            const   size_t  count   =   useIntegers ? integers.size() : doubles.size();
            if (count > std::numeric_limits<uint32>::max()
                || count * elementSize > std::numeric_limits<uint32>::max())
            {
                return  false;
            }
            appendLE(output,uint32(count));
            appendLE(output,uint32(0));
            appendLE(output,uint32(count * elementSize));
            for (size_t i = 0; i < count; ++i)
            {
                if (useIntegers)
                {
                    if (elementSize == 8)      appendLE(output,int64(integers[i]));
                    else if (elementSize == 4) appendLE(output,int32(integers[i]));
                    else                       output.push_back(uint8(integers[i] ? 1 : 0));
                }
                else if (elementSize == 4)
                {
                    appendLE(output,float(doubles[i]));
                }
                else
                {
                    appendLE(output,double(doubles[i]));
                }
            }
            return  true;
        }

        /// <summary>
        /// 递归写入节点,完成后回填结束偏移与属性长度
        /// </summary>
        /// <param name="output">输出字节</param>
        /// <param name="node">待写节点</param>
        /// <param name="version">FBX 版本</param>
        /// <returns>true 表示成功</returns>
        bool    writeNode(uint8s& output,const FEFbxNode& node,uint32 version)
        {
            if (node._name.size() > 255)
                return  false;
            const   size_t  start   =   output.size();
            const   bool    large   =   version >= FEFbxBinary::LargeNodeVersion;
            const   size_t  header  =   large ? 25u : 13u;
            output.resize(output.size() + header);
            output[start + (large ? 24u : 12u)] =   uint8(node._name.size());
            appendBytes(output,node._name);
            const   size_t  propertiesStart =   output.size();
            for (const auto& property : node._properties)
            {
                if (!writeProperty(output,property))
                    return  false;
            }
            const   size_t  propertiesEnd   =   output.size();
            for (const auto& child : node._children)
            {
                if (!writeNode(output,child,version))
                    return  false;
            }
            if (!node._children.empty() || node._hasChildTerminator)
                output.resize(output.size() + nullRecordSize(version),0);
            const   uint64  endOffset   =   output.size();
            const   uint64  propertyLength =   propertiesEnd - propertiesStart;
            if (large)
            {
                for (uint32 i = 0; i < 8; ++i)
                {
                    output[start + i]   =   uint8((endOffset >> (i * 8)) & 0xff);
                    output[start + 8 + i]   =   uint8((node._properties.size() >> (i * 8)) & 0xff);
                    output[start + 16 + i]  =   uint8((propertyLength >> (i * 8)) & 0xff);
                }
            }
            else
            {
                if (endOffset > std::numeric_limits<uint32>::max()
                    || node._properties.size() > std::numeric_limits<uint32>::max()
                    || propertyLength > std::numeric_limits<uint32>::max())
                {
                    return  false;
                }
                const   uint32  end32   =   uint32(endOffset);
                const   uint32  count32 =   uint32(node._properties.size());
                const   uint32  length32    =   uint32(propertyLength);
                for (uint32 i = 0; i < 4; ++i)
                {
                    output[start + i]   =   uint8((end32 >> (i * 8)) & 0xff);
                    output[start + 4 + i]   =   uint8((count32 >> (i * 8)) & 0xff);
                    output[start + 8 + i]   =   uint8((length32 >> (i * 8)) & 0xff);
                }
            }
            return  true;
        }
    }

    /// <summary>
    /// 以 64 位浮点读取标量属性
    /// </summary>
    /// <param name="fallback">类型不匹配时返回的默认值</param>
    /// <returns>转换后的数值或默认值</returns>
    double  FEFbxProperty::asDouble(double fallback) const
    {
        if (const auto* v = std::get_if<bool>(&_value)) return *v ? 1.0 : 0.0;
        if (const auto* v = std::get_if<int32>(&_value)) return double(*v);
        if (const auto* v = std::get_if<int64>(&_value)) return double(*v);
        if (const auto* v = std::get_if<float>(&_value)) return double(*v);
        if (const auto* v = std::get_if<double>(&_value)) return *v;
        return  fallback;
    }

    /// <summary>
    /// 以 64 位有符号整数读取标量属性
    /// </summary>
    /// <param name="fallback">类型不匹配时返回的默认值</param>
    /// <returns>转换后的整数或默认值</returns>
    int64   FEFbxProperty::asInt64(int64 fallback) const
    {
        if (const auto* v = std::get_if<bool>(&_value)) return *v ? 1 : 0;
        if (const auto* v = std::get_if<int32>(&_value)) return *v;
        if (const auto* v = std::get_if<int64>(&_value)) return *v;
        if (const auto* v = std::get_if<float>(&_value)) return int64(*v);
        if (const auto* v = std::get_if<double>(&_value)) return int64(*v);
        return  fallback;
    }

    /// <summary>
    /// 以 32 位有符号整数读取标量属性
    /// </summary>
    /// <param name="fallback">类型不匹配时返回的默认值</param>
    /// <returns>转换后的整数或默认值</returns>
    int32   FEFbxProperty::asInt32(int32 fallback) const
    {
        return  int32(asInt64(fallback));
    }

    /// <summary>
    /// 读取字符串属性值
    /// </summary>
    /// <param name="fallback">非字符串属性的默认值</param>
    /// <returns>字符串常量引用或默认值</returns>
    const String&  FEFbxProperty::asString(const String& fallback) const
    {
        if (const auto* value = std::get_if<String>(&_value))
            return  *value;
        return  fallback;
    }

    /// <summary>
    /// 将数值数组转换为 double 数组
    /// </summary>
    /// <returns>转换后的数组;非数值数组返回空数组</returns>
    FEFbxDoubles    FEFbxProperty::toDoubles() const
    {
        FEFbxDoubles    result;
        if (const auto* pFloats = std::get_if<floats>(&_value))
        {
            result.reserve(pFloats->size());
            for (float v : *pFloats) result.push_back(v);
        }
        else if (const auto* pDouble = std::get_if<FEFbxDoubles>(&_value))
        {
            result  =   *pDouble;
        }
        else if (const auto* pUints = std::get_if<uints>(&_value))
        {
            result.reserve(pUints->size());
            for (uint32 v : *pUints) result.push_back(v != 0 ? 1.0 : 0.0);
        }
        else if (const auto* pInt32Values = std::get_if<ints>(&_value))
        {
            result.reserve(pInt32Values->size());
            for (int v : *pInt32Values) result.push_back(v);
        }
        else if (const auto* pInt64Values = std::get_if<FEFbxInt64s>(&_value))
        {
            result.reserve(pInt64Values->size());
            for (int64 v : *pInt64Values) result.push_back(double(v));
        }
        return  result;
    }

    /// <summary>
    /// 将数值数组转换为 int64 数组
    /// </summary>
    /// <returns>转换后的数组;非数值数组返回空数组</returns>
    FEFbxInt64s FEFbxProperty::toInt64s() const
    {
        FEFbxInt64s result;
        if (const auto* values = std::get_if<FEFbxInt64s>(&_value))
        {
            return  *values;
        }
        if (const auto* values = std::get_if<uints>(&_value))
        {
            result.reserve(values->size());
            for (uint32 v : *values) result.push_back(v);
        }
        else if (const auto* int32Values = std::get_if<ints>(&_value))
        {
            result.reserve(int32Values->size());
            for (int v : *int32Values) result.push_back(v);
        }
        else
        {
            const   FEFbxDoubles    doubles =   toDoubles();
            result.reserve(doubles.size());
            for (double v : doubles) result.push_back(int64(v));
        }
        return  result;
    }

    /// <summary>
    /// 按名称查找第一个直接子节点
    /// </summary>
    /// <param name="name">节点名</param>
    /// <returns>只读子节点指针;不存在时返回 nullptr</returns>
    const FEFbxNode*    FEFbxNode::find(const char* name) const
    {
        for (const auto& child : _children)
        {
            if (child._name == name)
                return  &child;
        }
        return  nullptr;
    }

    /// <summary>
    /// 按名称查找第一个可写直接子节点
    /// </summary>
    /// <param name="name">节点名</param>
    /// <returns>子节点指针;不存在时返回 nullptr</returns>
    FEFbxNode*  FEFbxNode::find(const char* name)
    {
        for (auto& child : _children)
        {
            if (child._name == name)
                return  &child;
        }
        return  nullptr;
    }

    /// <summary>
    /// 获取指定索引的属性
    /// </summary>
    /// <param name="index">属性下标</param>
    /// <returns>属性指针;越界时返回 nullptr</returns>
    const FEFbxProperty*    FEFbxNode::property(size_t index) const
    {
        return  index < _properties.size() ? &_properties[index] : nullptr;
    }

    /// <summary>
    /// 读取指定下标属性的字符串
    /// </summary>
    /// <param name="index">属性下标</param>
    /// <param name="fallback">缺省值</param>
    /// <returns>属性字符串或缺省值</returns>
    String  FEFbxNode::stringAt(size_t index,const String& fallback) const
    {
        const   auto*   prop    =   property(index);
        return  prop == nullptr ? fallback : prop->asString(fallback);
    }

    /// <summary>
    /// 读取指定下标属性的 64 位整数
    /// </summary>
    /// <param name="index">属性下标</param>
    /// <param name="fallback">缺省值</param>
    /// <returns>属性整数或缺省值</returns>
    int64   FEFbxNode::int64At(size_t index,int64 fallback) const
    {
        const   auto*   prop    =   property(index);
        return  prop == nullptr ? fallback : prop->asInt64(fallback);
    }

    /// <summary>
    /// 读取指定下标属性的 double 值
    /// </summary>
    /// <param name="index">属性下标</param>
    /// <param name="fallback">缺省值</param>
    /// <returns>属性数值或缺省值</returns>
    double  FEFbxNode::doubleAt(size_t index,double fallback) const
    {
        const   auto*   prop    =   property(index);
        return  prop == nullptr ? fallback : prop->asDouble(fallback);
    }

    /// <summary>
    /// 递归统计全部层级的节点数量
    /// </summary>
    /// <returns>节点总数</returns>
    size_t  FEFbxDocument::nodeCount() const
    {
        size_t  count   =   0;
        for (const auto& root : _roots)
        {
            FEFbxNodeStack  stack{&root};
            while (!stack.empty())
            {
                const   FEFbxNode*  node    =   stack.back();
                stack.pop_back();
                ++count;
                for (const auto& child : node->_children)
                    stack.push_back(&child);
            }
        }
        return  count;
    }

    /// <summary>
    /// 从内存字节流解析完整 FBX 节点树
    /// </summary>
    /// <param name="document">输出文档,失败时保留错误描述</param>
    /// <param name="data">输入字节首地址</param>
    /// <param name="size">输入字节数</param>
    /// <returns>true 表示文件头、节点和属性均通过校验</returns>
    bool    FEFbxBinary::parseDocument(FEFbxDocument& document,const uint8* data,size_t size)
    {
        document    =   FEFbxDocument();
        if (data == nullptr || size < 27 + nullRecordSize(7400))
        {
            document._error =   "file too short";
            return  false;
        }
        if (std::memcmp(data,kMagic,sizeof(kMagic)) != 0)
        {
            document._error =   "invalid Kaydara FBX binary header";
            return  false;
        }
        FEFbxReader reader(data,size);
        if (!reader.seek(23))
        {
            document._error =   "missing FBX version";
            return  false;
        }
        if (!reader.readLE(document._version))
        {
            document._error =   "cannot read FBX version";
            return  false;
        }
        if (document._version < MinVersion || document._version > MaxVersion)
        {
            document._error =   "unsupported FBX version: " + std::to_string(document._version);
            return  false;
        }
        bool    terminated  =   false;
        try
        {
            while (reader.available(document._version >= LargeNodeVersion ? 25 : 13))
            {
                FEFbxNode   root;
                bool        isNull  =   false;
                if (!readNode(reader,document._version,0,root,isNull))
                {
                    document._error =   "invalid node record at byte " + std::to_string(reader.position());
                    return  false;
                }
                if (isNull)
                {
                    terminated  =   true;
                    break;
                }
                document._roots.push_back(std::move(root));
            }
        }
        catch (const std::exception& e)
        {
            document._error =   e.what();
            return  false;
        }
        if (!terminated)
        {
            document._error =   "missing top-level null record";
            return  false;
        }
        return  true;
    }

    /// <summary>
    /// 读取并解析磁盘 FBX 文件
    /// </summary>
    /// <param name="document">输出文档</param>
    /// <param name="file">文件路径</param>
    /// <returns>true 表示成功</returns>
    bool    FEFbxBinary::parseFile(FEFbxDocument& document,const String& file)
    {
        std::ifstream   stream(file,std::ios::binary | std::ios::ate);
        if (!stream.is_open())
        {
            document._error =   "cannot open file: " + file;
            return  false;
        }
        const   std::streamoff  length  =   stream.tellg();
        if (length < 0)
        {
            document._error =   "cannot determine file size";
            return  false;
        }
        stream.seekg(0,std::ios::beg);
        uint8s  bytes(static_cast<size_t>(length),0);
        if (!bytes.empty() && !stream.read(reinterpret_cast<char*>(bytes.data()),length))
        {
            document._error =   "cannot read file: " + file;
            return  false;
        }
        return  parseDocument(document,bytes.data(),bytes.size());
    }

    /// <summary>
    /// 将文档序列化为未压缩的 FBX 二进制字节流
    /// </summary>
    /// <param name="document">待写出的文档</param>
    /// <param name="output">输出字节,追加写入</param>
    /// <returns>true 表示版本与节点大小可编码</returns>
    bool    FEFbxBinary::write(const FEFbxDocument& document,uint8s& output)
    {
        const   uint32  version =   document._version == 0 ? 7400 : document._version;
        if (version < MinVersion || version > MaxVersion)
            return  false;
        output.insert(output.end(),kMagic,kMagic + sizeof(kMagic));
        output.push_back(0x1a);
        output.push_back(0x00);
        appendLE(output,version);
        for (const auto& root : document._roots)
        {
            if (!writeNode(output,root,version))
                return  false;
        }
        output.resize(output.size() + nullRecordSize(version),0);
        static constexpr uint8 kFooterId[16] =
        {
            0xfa,0xbc,0xab,0x09,0xd0,0xc8,0xd4,0x66,
            0xb1,0x76,0xfb,0x83,0x1c,0xf7,0x26,0x7e
        };
        output.insert(output.end(),kFooterId,kFooterId + sizeof(kFooterId));
        const   size_t  alignment   =   16 - output.size() % 16;
        output.resize(output.size() + alignment,0);
        output.resize(output.size() + 4,0);
        appendLE(output,version);
        output.resize(output.size() + 120,0);
        static constexpr uint8 kFooterMagic[16] =
        {
            0xf8,0x5a,0x8c,0x6a,0xde,0xf5,0xd9,0x7e,
            0xec,0xe9,0x0c,0xe3,0x75,0x8f,0x29,0x0b
        };
        output.insert(output.end(),kFooterMagic,kFooterMagic + sizeof(kFooterMagic));
        return  true;
    }

    /// <summary>
    /// 将 FBX 文档写入磁盘
    /// </summary>
    /// <param name="document">待写出的文档</param>
    /// <param name="file">目标路径</param>
    /// <returns>true 表示文件写入成功</returns>
    bool    FEFbxBinary::writeFile(const FEFbxDocument& document,const String& file)
    {
        uint8s  bytes;
        if (!write(document,bytes))
            return  false;
        std::ofstream   stream(file,std::ios::binary | std::ios::trunc);
        if (!stream.is_open())
            return  false;
        stream.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));
        return  stream.good();
    }
}
