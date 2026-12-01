#pragma     once
#include    "FEDefine.h"
namespace   FE
{
    /// <summary>
    /// 128 位 MD5 摘要键:内部以两个 uint64(或 4 个 uint32)存储,
    /// 支持比较与哈希,常用于资源、文件等内容的唯一标识
    /// </summary>
    class   FEMd5Key
    {
    public:
        /// <summary>
        /// 构造全零键(空键)
        /// </summary>
        FEMd5Key()
        {
            _uint64[0]      =   0ULL;
            _uint64[1]      =   0ULL;
        }
        /// <summary>
        /// 由 4 个 32 位分量的数组构造键
        /// </summary>
        /// <param name="buffer">4 个 32 位摘要分量</param>
        FEMd5Key(unsigned buffer[4])
        {
            _bufferInt[0]   =   buffer[0];
            _bufferInt[1]   =   buffer[1];
            _bufferInt[2]   =   buffer[2];
            _bufferInt[3]   =   buffer[3];
        }
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="right">源键</param>
        FEMd5Key(const FEMd5Key& right)
        {
            _uint64[0]      =   right._uint64[0];
            _uint64[1]      =   right._uint64[1];
        }
        /// <summary>
        /// 判断两个键是否相等
        /// </summary>
        /// <param name="right">比较对象</param>
        /// <returns>true 表示 128 位完全相同</returns>
        inline  bool    operator == (const FEMd5Key& right) const
        {
            return  _uint64[0] == right._uint64[0] && _uint64[1] == right._uint64[1] ;
        }
        /// <summary>
        /// 判断两个键是否不相等
        /// </summary>
        /// <param name="right">比较对象</param>
        /// <returns>true 表示任意一位不同</returns>
        inline  bool    operator != (const FEMd5Key& right) const
        {
            return  _uint64[0] != right._uint64[0] || _uint64[1] != right._uint64[1] ;
        }

        /// <summary>
        /// 小于比较:先比低 64 位,再比高 64 位,用于有序容器
        /// </summary>
        /// <param name="left">左操作数</param>
        /// <param name="right">右操作数</param>
        /// <returns>true 表示 left 字典序小于 right</returns>
        friend  bool    operator < (const FEMd5Key& left,const FEMd5Key& right)
        {
            if (left._uint64[0] != right._uint64[0])
                return  left._uint64[0] < right._uint64[0];
            else
                return  left._uint64[1] < right._uint64[1];
        }

        /// <summary>
        /// 大于比较:先比低 64 位,再比高 64 位,用于有序容器
        /// </summary>
        /// <param name="left">左操作数</param>
        /// <param name="right">右操作数</param>
        /// <returns>true 表示 left 字典序大于 right</returns>
        friend  bool    operator > (const FEMd5Key& left,const FEMd5Key& right)
        {
            if (left._uint64[0] != right._uint64[0])
                return  left._uint64[0] > right._uint64[0];
            else
                return  left._uint64[1] > right._uint64[1];
        }
        /// <summary>
        /// 输出为 32 位十六进制字符串(不含结尾 0)
        /// </summary>
        /// <param name="buf">输出缓冲,至少 36 字节</param>
        /// <returns>传入的 buf 指针</returns>
        inline  char*   toString2(char buf[36]) const
        {
            sprintf(buf
                , "%02hhx%02hhx%02hhx%02hhx%02hhx%02hhx%02hhx%02hhx%02hhx%02hhx%02hhx%02hhx%02hhx%02hhx%02hhx%02hhx"
                , _chBuf[0]
                , _chBuf[1]
                , _chBuf[2]
                , _chBuf[3]
                , _chBuf[4]
                , _chBuf[5]
                , _chBuf[6]
                , _chBuf[7]
                , _chBuf[8]
                , _chBuf[9]
                , _chBuf[10]
                , _chBuf[11]
                , _chBuf[12]
                , _chBuf[13]
                , _chBuf[14]
                , _chBuf[15]
                );
            return  buf;
        }
        /// <summary>
        /// 键是否为空(等价 isNull)
        /// </summary>
        /// <returns>true 表示 128 位全为 0</returns>
        inline  bool    isEmpty() const
        {
            return  isNull();
        }
        /// <summary>
        /// 键是否为全零
        /// </summary>
        /// <returns>true 表示 128 位全为 0</returns>
        inline  bool    isNull() const
        {
            return  _uint64[0] == 0ULL &&  _uint64[1] == 0ULL;
        }
        /// <summary>
        /// 只读访问内部 4 个 32 位分量
        /// </summary>
        /// <returns>指向 _bufferInt 的只读指针</returns>
        inline  auto    data() const
        {
            return  _bufferInt;
        }
        /// <summary>
        /// 可写访问内部 4 个 32 位分量
        /// </summary>
        /// <returns>指向 _bufferInt 的可写指针</returns>
        inline  void*   data()
        {
            return  _bufferInt;
        }

    public:
        /// <summary>
        /// 从 16 字节原始缓冲直接拷贝构造键
        /// </summary>
        /// <param name="buffer">指向至少 16 字节摘要数据</param>
        /// <returns>拷贝得到的键</returns>
        static  FEMd5Key  from(const void* buffer)
        {
            FEMd5Key  id;
            memcpy(id.data(),buffer,sizeof(FEMd5Key));
            return      id;
        }
        union
        {
            /// <summary>
            /// 按 4 个 32 位分量访问摘要
            /// </summary>
            uint32      _bufferInt[4];
            /// <summary>
            /// 按 2 个 64 位分量访问摘要(用于比较/哈希)
            /// </summary>
            uint64      _uint64[2];
            /// <summary>
            /// 按 16 个字节访问摘要(用于格式化输出)
            /// </summary>
            uint8_t     _chBuf[16];
        };
    };

    using   MD5Key  =   FEMd5Key;

    /// <summary>
    /// MD5 计算器:按 init → update/update64 → finalize 的流程增量计算摘要,
    /// 也可用 fromString/fromBuffer/fromFile 一次性得到 FEMd5Key
    /// </summary>
    class   FEMD5
    {
    protected:
        /// <summary>
        /// MD5 各轮循环左移位数常量:S&lt;轮次&gt;&lt;步&gt; 对应 RFC 1321 的定义
        /// </summary>
        enum
        {
            /// <summary>
            /// 第 1 轮第 1 步左移位数
            /// </summary>
            S11 =   7,
            /// <summary>
            /// 第 1 轮第 2 步左移位数
            /// </summary>
            S12 =   12,
            /// <summary>
            /// 第 1 轮第 3 步左移位数
            /// </summary>
            S13 =   17,
            /// <summary>
            /// 第 1 轮第 4 步左移位数
            /// </summary>
            S14 =   22,
            /// <summary>
            /// 第 2 轮第 1 步左移位数
            /// </summary>
            S21 =   5,
            /// <summary>
            /// 第 2 轮第 2 步左移位数
            /// </summary>
            S22 =   9,
            /// <summary>
            /// 第 2 轮第 3 步左移位数
            /// </summary>
            S23 =   14,
            /// <summary>
            /// 第 2 轮第 4 步左移位数
            /// </summary>
            S24 =   20,
            /// <summary>
            /// 第 3 轮第 1 步左移位数
            /// </summary>
            S31 =   4,
            /// <summary>
            /// 第 3 轮第 2 步左移位数
            /// </summary>
            S32 =   11,
            /// <summary>
            /// 第 3 轮第 3 步左移位数
            /// </summary>
            S33 =   16,
            /// <summary>
            /// 第 3 轮第 4 步左移位数
            /// </summary>
            S34 =   23,
            /// <summary>
            /// 第 4 轮第 1 步左移位数
            /// </summary>
            S41 =   6,
            /// <summary>
            /// 第 4 轮第 2 步左移位数
            /// </summary>
            S42 =   10,
            /// <summary>
            /// 第 4 轮第 3 步左移位数
            /// </summary>
            S43 =   15,
            /// <summary>
            /// 第 4 轮第 4 步左移位数
            /// </summary>
            S44 =   21,
        };
        /// <summary>
        /// 分块大小常量
        /// </summary>
        enum
        {
            /// <summary>
            /// MD5 以 64 字节为一个处理块
            /// </summary>
            blocksize = 64
        };
    public:
        typedef unsigned char   uint1;      //  8bit
        typedef unsigned int    uint4;      // 32bit
    public:
        /// <summary>
        /// 构造 MD5 计算器(需先调用 init 才能 update)
        /// </summary>
        FEMD5()
        {
        }

        /// <summary>
        /// 一次性计算缓冲区内容的 MD5(内部依次 init/update64/finalize)
        /// </summary>
        /// <param name="pStr">待计算的数据</param>
        /// <param name="length">数据字节数</param>
        /// <returns>计算得到的 128 位键</returns>
        auto    md5(const char* pStr,size_t length)
        {
            init();
            update64((uint8*)pStr, length);
            finalize();
            return  FEMd5Key((unsigned*)_digest);
        }

        /// <summary>
        /// 初始化各状态量,准备开始一次新的摘要计算
        /// </summary>
        void    init()
        {
            unsigned*   data   =   (unsigned*)_buffer;
            data[0 ]    =   0;
            data[1 ]    =   0;
            data[2 ]    =   0;
            data[3 ]    =   0;
            data[4 ]    =   0;
            data[5 ]    =   0;
            data[6 ]    =   0;
            data[7 ]    =   0;
            data[8 ]    =   0;
            data[9 ]    =   0;
            data[10]    =   0;
            data[11]    =   0;
            data[12]    =   0;
            data[13]    =   0;
            data[14]    =   0;
            data[15]    =   0;

            _count[0]   =   0;
            _count[1]   =   0;

            _state[0]   =   0x67452301;
            _state[1]   =   0xefcdab89;
            _state[2]   =   0x98badcfe;
            _state[3]   =   0x10325476;
        }

        /// <summary>
        /// 增量更新:把 input 的前 length 字节加入摘要计算
        /// </summary>
        /// <param name="input">输入数据</param>
        /// <param name="length">字节数</param>
        void    update(const unsigned char input[], unsigned length)
        {
            // compute number of bytes mod 64
            unsigned index = _count[0] / 8 % blocksize;

            // Update number of bits
            if ((_count[0] += (length << 3)) < (length << 3))
                _count[1]++;
            _count[1] += (length >> 29);

            // number of bytes we need to fill in buffer
            unsigned firstpart = 64 - index;

            unsigned i;

            // transform as many times as possible.
            if (length >= firstpart)
            {
                // fill buffer first, transform
                memcpy(&_buffer[index], input, firstpart);
                transform(_buffer);
                // transform chunks of blocksize (64 bytes)
                for (i = firstpart; i + blocksize <= length; i += blocksize)
                {
                    transform(&input[i]);
                }
                index = 0;
            }
            else
            {
                i = 0;
            }
            memcpy(&_buffer[index], &input[i], length-i);
        }

        /// <summary>
        /// 增量更新:把字符串前 length 字节加入摘要计算
        /// </summary>
        /// <param name="input">输入字符串</param>
        /// <param name="length">字节数</param>
        void    update(const char input[], unsigned length)
        {
            update((const unsigned char*)input, length);
        }
        /// <summary>
        /// 增量更新:把任意缓冲前 length 字节加入摘要计算
        /// </summary>
        /// <param name="input">输入缓冲</param>
        /// <param name="length">字节数</param>
        void    update(const void* input, unsigned length)
        {
            update((const unsigned char*)input, length);
        }
        /// <summary>
        /// 支持超过 4G 的数据:按 1G 分块循环调用 update
        /// </summary>
        /// <param name="input">输入数据</param>
        /// <param name="length">字节数(64 位)</param>
        void    update64(const unsigned char input[], size_t length)
        {
            /// <summary>
            /// 支持内存超过4G的情况
            /// 每次最大1G内存计算
            /// </summary>
            constexpr   uint  BLOCK   =   1024 * 1024 * 1024;
            /// <summary>
            /// 块数
            /// </summary>
            size_t      nBlock  =   length/BLOCK;
            /// <summary>
            /// 剩余字节
            /// </summary>
            size_t      nLast   =   length - nBlock * BLOCK;
            uint8*      pBuf    =   (uint8*)input;
            for (size_t i = 0; i < nBlock; i++)
                update(pBuf + i * BLOCK,BLOCK);
            if(nLast != 0)
                update(pBuf + nBlock * BLOCK,(uint)nLast);
        }
        /// <summary>
        /// 收尾:填充长度字段并输出摘要到 _digest
        /// </summary>
        /// <returns>自身引用,支持链式调用</returns>
        FEMD5&  finalize()
        {
            static unsigned char padding[64] =
            {
                0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            };
            unsigned char bits[8];
            encode(bits, _count, 8);
            unsigned index  =   _count[0] / 8 % 64;
            unsigned padLen =   (index < 56) ? (56 - index) : (120 - index);
            update(padding, padLen);
            update(bits, 8);
            encode(_digest, _state, 16);
            return *this;
        }

        /// <summary>
        /// 取当前已计算的摘要键
        /// </summary>
        /// <returns>由 _digest 构造的 128 位键</returns>
        auto    getKey()
        {
            return  FEMd5Key((unsigned*)_digest);
        }
    public:
        /// <summary>
        /// 根据字符串产生key
        /// </summary>
        /// <param name="source">以 0 结尾的字符串</param>
        /// <returns>字符串内容的 MD5 键</returns>
        static  FEMd5Key  fromString(const char* source)
        {
            return  fromBuffer(source,(unsigned)strlen(source));
        }
        /// <summary>
        /// 根据缓冲区产生key
        /// </summary>
        /// <param name="buffer">数据缓冲</param>
        /// <param name="length">字节数</param>
        /// <returns>缓冲内容的 MD5 键</returns>
        static  FEMd5Key  fromBuffer(const void* buffer,unsigned length)
        {
            FEMD5   sInstance;
            return  sInstance.md5((const char*)buffer,length);
        }
        /// <summary>
        /// 计算文件的MD5;按 4KB 分块读取,避免一次性载入大文件
        /// </summary>
        /// <param name="fileName">文件路径</param>
        /// <returns>文件内容的 MD5 键,打开失败时返回空键</returns>
        static  FEMd5Key  fromFile(const char* fileName)
        {
            FILE*   pFile   =   fopen(fileName,"rb");
            if (pFile == nullptr)
                return  FEMd5Key();
            /// <summary>
            /// 每次读取的大小
            /// </summary>
            char    szTemp[4096]    =   {};
            /// <summary>
            /// 获取文件大小
            /// </summary>
            _fseeki64(pFile,0,  SEEK_END);
            uint64_t    nFile   =   _ftelli64(pFile);
            _fseeki64(pFile,0,  SEEK_SET);

            uint64_t    nBlock  =   nFile/sizeof(szTemp);
            uint64_t    nLast   =   nFile - nBlock * sizeof(szTemp);

            FEMD5   md5;
            md5.init();

            for (size_t i = 0; i < nBlock; i++)
            {
                fread(szTemp,1,sizeof(szTemp),pFile);
                md5.update(szTemp, sizeof(szTemp));
            }
            if (nLast > 0)
            {
                fread(szTemp,1,nLast,pFile);
                md5.update(szTemp, sizeof(szTemp));
            }
            fclose(pFile);

            md5.finalize();
            return  md5.getKey();
        }
    protected:
        /// <summary>
        /// 非线性函数 F(x,y,z) = (x &amp; y) | (~x &amp; z),第 1 轮使用
        /// </summary>
        /// <param name="x">操作数 x</param>
        /// <param name="y">操作数 y</param>
        /// <param name="z">操作数 z</param>
        /// <returns>运算结果</returns>
        static  inline uint4 F(uint4 x, uint4 y, uint4 z) {return (x & y) | ((~x) & z);}

        /// <summary>
        /// 非线性函数 G(x,y,z) = (x &amp; z) | (y &amp; ~z),第 2 轮使用
        /// </summary>
        /// <param name="x">操作数 x</param>
        /// <param name="y">操作数 y</param>
        /// <param name="z">操作数 z</param>
        /// <returns>运算结果</returns>
        static  inline uint4 G(uint4 x, uint4 y, uint4 z) {return (x&z) | (y&~z);}

        /// <summary>
        /// 非线性函数 H(x,y,z) = x ^ y ^ z,第 3 轮使用
        /// </summary>
        /// <param name="x">操作数 x</param>
        /// <param name="y">操作数 y</param>
        /// <param name="z">操作数 z</param>
        /// <returns>运算结果</returns>
        static  inline uint4 H(uint4 x, uint4 y, uint4 z) {return x^y^z;}

        /// <summary>
        /// 非线性函数 I(x,y,z) = y ^ (x | ~z),第 4 轮使用
        /// </summary>
        /// <param name="x">操作数 x</param>
        /// <param name="y">操作数 y</param>
        /// <param name="z">操作数 z</param>
        /// <returns>运算结果</returns>
        static  inline uint4 I(uint4 x, uint4 y, uint4 z) {return y ^ (x | ~z);}

        /// <summary>
        /// 32 位循环左移
        /// </summary>
        /// <param name="x">待移位值</param>
        /// <param name="n">左移位数</param>
        /// <returns>循环左移后的值</returns>
        static  inline uint4 rotate_left(uint4 x, int n) { return (x << n) | (x >> (32-n));}

        /// <summary>
        /// 第 1 轮运算:a = b + 左移(a + F(b,c,d) + x + ac, s)
        /// </summary>
        /// <param name="a">累加器(输入输出)</param>
        /// <param name="b">状态 b</param>
        /// <param name="c">状态 c</param>
        /// <param name="d">状态 d</param>
        /// <param name="x">当前消息字</param>
        /// <param name="s">左移位数</param>
        /// <param name="ac">轮次常量</param>
        static  inline void FF(uint4 &a, uint4 b, uint4 c, uint4 d, uint4 x, uint4 s, uint4 ac) { a = rotate_left(a+ F(b,c,d) + x + ac, s) + b;}

        /// <summary>
        /// 第 2 轮运算:a = b + 左移(a + G(b,c,d) + x + ac, s)
        /// </summary>
        /// <param name="a">累加器(输入输出)</param>
        /// <param name="b">状态 b</param>
        /// <param name="c">状态 c</param>
        /// <param name="d">状态 d</param>
        /// <param name="x">当前消息字</param>
        /// <param name="s">左移位数</param>
        /// <param name="ac">轮次常量</param>
        static  inline void GG(uint4 &a, uint4 b, uint4 c, uint4 d, uint4 x, uint4 s, uint4 ac) { a = rotate_left(a + G(b,c,d) + x + ac, s) + b;}

        /// <summary>
        /// 第 3 轮运算:a = b + 左移(a + H(b,c,d) + x + ac, s)
        /// </summary>
        /// <param name="a">累加器(输入输出)</param>
        /// <param name="b">状态 b</param>
        /// <param name="c">状态 c</param>
        /// <param name="d">状态 d</param>
        /// <param name="x">当前消息字</param>
        /// <param name="s">左移位数</param>
        /// <param name="ac">轮次常量</param>
        static  inline void HH(uint4 &a, uint4 b, uint4 c, uint4 d, uint4 x, uint4 s, uint4 ac) { a = rotate_left(a + H(b,c,d) + x + ac, s) + b;}

        /// <summary>
        /// 第 4 轮运算:a = b + 左移(a + I(b,c,d) + x + ac, s)
        /// </summary>
        /// <param name="a">累加器(输入输出)</param>
        /// <param name="b">状态 b</param>
        /// <param name="c">状态 c</param>
        /// <param name="d">状态 d</param>
        /// <param name="x">当前消息字</param>
        /// <param name="s">左移位数</param>
        /// <param name="ac">轮次常量</param>
        static  inline void II(uint4 &a, uint4 b, uint4 c, uint4 d, uint4 x, uint4 s, uint4 ac) {a = rotate_left(a + I(b,c,d) + x + ac, s) + b;}

    protected:
        /// <summary>
        /// 把小端字节流解码为 32 位字数组
        /// </summary>
        /// <param name="output">输出字数组</param>
        /// <param name="input">输入字节流</param>
        /// <param name="len">输入字节数</param>
        void    decode(uint4 output[], const uint1 input[], unsigned len)
        {
            for (unsigned i = 0, j = 0; j < len; i++, j += 4)
                output[i] = ((unsigned)input[j]) | (((unsigned)input[j+1]) << 8) |(((unsigned)input[j+2]) << 16) | (((unsigned)input[j+3]) << 24);
        }
        /// <summary>
        /// 把 32 位字数组编码为小端字节流
        /// </summary>
        /// <param name="output">输出字节流</param>
        /// <param name="input">输入字数组</param>
        /// <param name="len">输出字节数</param>
        void    encode(uint1 output[], const unsigned input[], unsigned len)
        {
            for (unsigned i = 0, j = 0; j < len; i++, j += 4)
            {
                output[j]   = input[i] & 0xff;
                output[j+1] = (input[i] >> 8) & 0xff;
                output[j+2] = (input[i] >> 16) & 0xff;
                output[j+3] = (input[i] >> 24) & 0xff;
            }
        }

        /// <summary>
        /// 处理一个 64 字节块:执行 4 轮共 64 步运算并更新 _state
        /// </summary>
        /// <param name="block">待处理的 64 字节数据块</param>
        void    transform(const uint1 block[blocksize])
        {
            uint4   a = _state[0];
            uint4   b = _state[1];
            uint4   c = _state[2];
            uint4   d = _state[3];
            uint4   x[16];
            decode (x, block, blocksize);

            /* Round 1 */
            FF (a, b, c, d, x[ 0], S11, 0xd76aa478); /* 1 */
            FF (d, a, b, c, x[ 1], S12, 0xe8c7b756); /* 2 */
            FF (c, d, a, b, x[ 2], S13, 0x242070db); /* 3 */
            FF (b, c, d, a, x[ 3], S14, 0xc1bdceee); /* 4 */
            FF (a, b, c, d, x[ 4], S11, 0xf57c0faf); /* 5 */
            FF (d, a, b, c, x[ 5], S12, 0x4787c62a); /* 6 */
            FF (c, d, a, b, x[ 6], S13, 0xa8304613); /* 7 */
            FF (b, c, d, a, x[ 7], S14, 0xfd469501); /* 8 */
            FF (a, b, c, d, x[ 8], S11, 0x698098d8); /* 9 */
            FF (d, a, b, c, x[ 9], S12, 0x8b44f7af); /* 10 */
            FF (c, d, a, b, x[10], S13, 0xffff5bb1); /* 11 */
            FF (b, c, d, a, x[11], S14, 0x895cd7be); /* 12 */
            FF (a, b, c, d, x[12], S11, 0x6b901122); /* 13 */
            FF (d, a, b, c, x[13], S12, 0xfd987193); /* 14 */
            FF (c, d, a, b, x[14], S13, 0xa679438e); /* 15 */
            FF (b, c, d, a, x[15], S14, 0x49b40821); /* 16 */

            /* Round 2 */
            GG (a, b, c, d, x[ 1], S21, 0xf61e2562); /* 17 */
            GG (d, a, b, c, x[ 6], S22, 0xc040b340); /* 18 */
            GG (c, d, a, b, x[11], S23, 0x265e5a51); /* 19 */
            GG (b, c, d, a, x[ 0], S24, 0xe9b6c7aa); /* 20 */
            GG (a, b, c, d, x[ 5], S21, 0xd62f105d); /* 21 */
            GG (d, a, b, c, x[10], S22,  0x2441453); /* 22 */
            GG (c, d, a, b, x[15], S23, 0xd8a1e681); /* 23 */
            GG (b, c, d, a, x[ 4], S24, 0xe7d3fbc8); /* 24 */
            GG (a, b, c, d, x[ 9], S21, 0x21e1cde6); /* 25 */
            GG (d, a, b, c, x[14], S22, 0xc33707d6); /* 26 */
            GG (c, d, a, b, x[ 3], S23, 0xf4d50d87); /* 27 */
            GG (b, c, d, a, x[ 8], S24, 0x455a14ed); /* 28 */
            GG (a, b, c, d, x[13], S21, 0xa9e3e905); /* 29 */
            GG (d, a, b, c, x[ 2], S22, 0xfcefa3f8); /* 30 */
            GG (c, d, a, b, x[ 7], S23, 0x676f02d9); /* 31 */
            GG (b, c, d, a, x[12], S24, 0x8d2a4c8a); /* 32 */

            /* Round 3 */
            HH (a, b, c, d, x[ 5], S31, 0xfffa3942); /* 33 */
            HH (d, a, b, c, x[ 8], S32, 0x8771f681); /* 34 */
            HH (c, d, a, b, x[11], S33, 0x6d9d6122); /* 35 */
            HH (b, c, d, a, x[14], S34, 0xfde5380c); /* 36 */
            HH (a, b, c, d, x[ 1], S31, 0xa4beea44); /* 37 */
            HH (d, a, b, c, x[ 4], S32, 0x4bdecfa9); /* 38 */
            HH (c, d, a, b, x[ 7], S33, 0xf6bb4b60); /* 39 */
            HH (b, c, d, a, x[10], S34, 0xbebfbc70); /* 40 */
            HH (a, b, c, d, x[13], S31, 0x289b7ec6); /* 41 */
            HH (d, a, b, c, x[ 0], S32, 0xeaa127fa); /* 42 */
            HH (c, d, a, b, x[ 3], S33, 0xd4ef3085); /* 43 */
            HH (b, c, d, a, x[ 6], S34,  0x4881d05); /* 44 */
            HH (a, b, c, d, x[ 9], S31, 0xd9d4d039); /* 45 */
            HH (d, a, b, c, x[12], S32, 0xe6db99e5); /* 46 */
            HH (c, d, a, b, x[15], S33, 0x1fa27cf8); /* 47 */
            HH (b, c, d, a, x[ 2], S34, 0xc4ac5665); /* 48 */

            /* Round 4 */
            II (a, b, c, d, x[ 0], S41, 0xf4292244); /* 49 */
            II (d, a, b, c, x[ 7], S42, 0x432aff97); /* 50 */
            II (c, d, a, b, x[14], S43, 0xab9423a7); /* 51 */
            II (b, c, d, a, x[ 5], S44, 0xfc93a039); /* 52 */
            II (a, b, c, d, x[12], S41, 0x655b59c3); /* 53 */
            II (d, a, b, c, x[ 3], S42, 0x8f0ccc92); /* 54 */
            II (c, d, a, b, x[10], S43, 0xffeff47d); /* 55 */
            II (b, c, d, a, x[ 1], S44, 0x85845dd1); /* 56 */
            II (a, b, c, d, x[ 8], S41, 0x6fa87e4f); /* 57 */
            II (d, a, b, c, x[15], S42, 0xfe2ce6e0); /* 58 */
            II (c, d, a, b, x[ 6], S43, 0xa3014314); /* 59 */
            II (b, c, d, a, x[13], S44, 0x4e0811a1); /* 60 */
            II (a, b, c, d, x[ 4], S41, 0xf7537e82); /* 61 */
            II (d, a, b, c, x[11], S42, 0xbd3af235); /* 62 */
            II (c, d, a, b, x[ 2], S43, 0x2ad7d2bb); /* 63 */
            II (b, c, d, a, x[ 9], S44, 0xeb86d391); /* 64 */

            _state[0]    +=  a;
            _state[1]    +=  b;
            _state[2]    +=  c;
            _state[3]    +=  d;
        }

    protected:
        /// <summary>
        /// 待处理的数据块缓冲(64 字节)
        /// </summary>
        uint1   _buffer[blocksize];
        /// <summary>
        /// 已处理的比特数计数器(低 32 位/高 32 位)
        /// </summary>
        uint4   _count[2];   // 64bit counter for number of bits (lo, hi)
        /// <summary>
        /// 当前摘要状态(A/B/C/D)
        /// </summary>
        uint4   _state[4];   // digest so far
        /// <summary>
        /// 最终输出的 16 字节摘要
        /// </summary>
        uint1   _digest[16];

    };
}

namespace   std
{
    /// <summary>
    /// FEMd5Key 的哈希函数特化:用 FNV-1a 把 4 个 32 位分量混合为 64 位哈希值,
    /// 使其可作为 unordered_map/unordered_set 的键
    /// </summary>
    template<>
    class   hash<FE::FEMd5Key>
    {
    public:
        /// <summary>
        /// 计算键的哈希值
        /// </summary>
        /// <param name="key">待哈希的 MD5 键</param>
        /// <returns>64 位 FNV-1a 哈希值</returns>
        uint64_t operator()(const FE::FEMd5Key& key) const noexcept
        {
            constexpr uint64_t _FNV_offset_basis = 14695981039346656037ULL;
            constexpr uint64_t _FNV_prime        = 1099511628211ULL;
            uint64_t  val    =   _FNV_offset_basis;
            for (uint64_t i = 0; i < 4; ++i)
            {
                val ^= static_cast<uint64_t>(key._bufferInt[i]);
                val *= _FNV_prime;
            }
            return val;
        }
    };
}
