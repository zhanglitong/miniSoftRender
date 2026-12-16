#include    "../../inc/gis/FEGisTileSource.hpp"

#include    <cstring>

namespace   FE
{
    namespace
    {
        /// <summary>
        /// LSB 优先的位读取器
        /// </summary>
        struct  GisBitReader
        {
            const   uint8*    _src    =   nullptr;
            size_t              _size   =   0;
            size_t              _pos    =   0;
            uint32            _bits   =   0;
            int                 _count  =   0;

            /// <summary>
            /// 读取 n 位(LSB 优先),越界返回 -1
            /// </summary>
            int     get(int n)
            {
                while (_count < n)
                {
                    if (_pos >= _size)
                        return  -1;
                    _bits   |=  uint32(_src[_pos++]) << _count;
                    _count  +=  8;
                }
                const   int value   =   int(_bits & ((uint32(1) << n) - 1));
                _bits   >>= n;
                _count  -=  n;
                return  value;
            }
            /// <summary>
            /// 丢弃当前字节内剩余位
            /// </summary>
            void    align()
            {
                _bits   =   0;
                _count  =   0;
            }
        };

        /// <summary>
        /// 规范 Huffman 表
        /// </summary>
        struct  GisHuffman
        {
            uint16    _count[16]  =   {};
            uint16    _symbol[288] =  {};

            /// <summary>
            /// 由码长构建规范 Huffman 表
            /// </summary>
            /// <param name="lengths">码长数组</param>
            /// <param name="n">码字数量</param>
            /// <returns>码表是否合法</returns>
            bool    build(const uint8* lengths,int n)
            {
                memset(_count,0,sizeof(_count));
                for (int i = 0; i < n; ++i)
                    _count[lengths[i]]++;
                if (_count[0] == n)
                    return  true;
                int     left    =   1;
                for (int len = 1; len <= 15; ++len)
                {
                    left    <<= 1;
                    left    -=  _count[len];
                    if (left < 0)
                        return  false;
                }
                uint16    offs[16]    =   {};
                for (int len = 1; len < 15; ++len)
                    offs[len + 1]   =   uint16(offs[len] + _count[len]);
                for (int i = 0; i < n; ++i)
                {
                    if (lengths[i] != 0)
                        _symbol[offs[lengths[i]]++]  =   uint16(i);
                }
                return  true;
            }
            /// <summary>
            /// 解码一个符号,失败返回 -1
            /// </summary>
            int     decode(GisBitReader& reader) const
            {
                int     code    =   0;
                int     first   =   0;
                int     index   =   0;
                for (int len = 1; len <= 15; ++len)
                {
                    const   int bit =   reader.get(1);
                    if (bit < 0)
                        return  -1;
                    code    |=  bit;
                    const   int count   =   int(_count[len]);
                    if (code - first < count)
                        return  int(_symbol[index + (code - first)]);
                    index   +=  count;
                    first   =   (first + count) << 1;
                    code    <<= 1;
                }
                return  -1;
            }
        };

        const   uint16    kLenBase[29]    =
        {
            3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258
        };
        const   uint8     kLenExtra[29]   =
        {
            0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
        };
        const   uint16    kDistBase[30]   =
        {
            1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
        };
        const   uint8     kDistExtra[30]  =
        {
            0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13
        };
        const   uint8     kCodeOrder[19]  =
        {
            16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
        };

        /// <summary>
        /// 解码单个 DEFLATE 块流
        /// </summary>
        bool    gisInflateRaw(GisBitReader& reader,std::vector<uint8>& out)
        {
            GisHuffman  lit;
            GisHuffman  dist;
            for (;;)
            {
                const   int final   =   reader.get(1);
                const   int type    =   reader.get(2);
                if (final < 0 || type < 0)
                    return  false;
                if (type == 0)
                {
                    /// 存储块
                    reader.align();
                    const   int len =   reader.get(16);
                    const   int nlen=   reader.get(16);
                    if (len < 0 || nlen < 0 || (len ^ 0xFFFF) != nlen)
                        return  false;
                    for (int i = 0; i < len; ++i)
                    {
                        const   int b   =   reader.get(8);
                        if (b < 0)
                            return  false;
                        out.push_back(uint8(b));
                    }
                }
                else if (type == 1)
                {
                    /// 固定 Huffman
                    uint8 lengths[288];
                    for (int i = 0; i < 144; ++i) lengths[i] = 8;
                    for (int i = 144; i < 256; ++i) lengths[i] = 9;
                    for (int i = 256; i < 280; ++i) lengths[i] = 7;
                    for (int i = 280; i < 288; ++i) lengths[i] = 8;
                    if (!lit.build(lengths,288))
                        return  false;
                    uint8 dl[30];
                    for (int i = 0; i < 30; ++i) dl[i] = 5;
                    if (!dist.build(dl,30))
                        return  false;
                }
                else if (type == 2)
                {
                    /// 动态 Huffman
                    const   int nlen    =   reader.get(5);
                    const   int ndist   =   reader.get(5);
                    const   int ncode   =   reader.get(4);
                    if (nlen < 0 || ndist < 0 || ncode < 0)
                        return  false;
                    const   int hlit    =   nlen + 257;
                    const   int hdist   =   ndist + 1;
                    const   int hclen   =   ncode + 4;
                    if (hlit > 286 || hdist > 30)
                        return  false;
                    uint8 clen[19]    =   {};
                    for (int i = 0; i < hclen; ++i)
                    {
                        const   int v   =   reader.get(3);
                        if (v < 0)
                            return  false;
                        clen[kCodeOrder[i]] =   uint8(v);
                    }
                    GisHuffman  cl;
                    if (!cl.build(clen,19))
                        return  false;
                    uint8 lengths[320]    =   {};
                    int     i   =   0;
                    while (i < hlit + hdist)
                    {
                        const   int sym =   cl.decode(reader);
                        if (sym < 0)
                            return  false;
                        if (sym < 16)
                        {
                            lengths[i++]    =   uint8(sym);
                        }
                        else if (sym == 16)
                        {
                            if (i == 0)
                                return  false;
                            const   int rep =   reader.get(2);
                            if (rep < 0)
                                return  false;
                            const   uint8 v   =   lengths[i - 1];
                            for (int k = 0; k < 3 + rep && i < hlit + hdist; ++k)
                                lengths[i++]    =   v;
                        }
                        else if (sym == 17)
                        {
                            const   int rep =   reader.get(3);
                            if (rep < 0)
                                return  false;
                            for (int k = 0; k < 3 + rep && i < hlit + hdist; ++k)
                                lengths[i++]    =   0;
                        }
                        else if (sym == 18)
                        {
                            const   int rep =   reader.get(7);
                            if (rep < 0)
                                return  false;
                            for (int k = 0; k < 11 + rep && i < hlit + hdist; ++k)
                                lengths[i++]    =   0;
                        }
                        else
                        {
                            return  false;
                        }
                    }
                    if (!lit.build(lengths,hlit))
                        return  false;
                    if (!dist.build(lengths + hlit,hdist))
                        return  false;
                }
                else
                {
                    return  false;
                }

                if (type != 0)
                {
                    /// 解码长度/距离对
                    for (;;)
                    {
                        const   int sym =   lit.decode(reader);
                        if (sym < 0)
                            return  false;
                        if (sym < 256)
                        {
                            out.push_back(uint8(sym));
                            continue;
                        }
                        if (sym == 256)
                            break;
                        const   int li  =   sym - 257;
                        if (li >= 29)
                            return  false;
                        int     length  =   int(kLenBase[li]);
                        if (kLenExtra[li] != 0)
                        {
                            const   int extra   =   reader.get(kLenExtra[li]);
                            if (extra < 0)
                                return  false;
                            length  +=  extra;
                        }
                        const   int dsym    =   dist.decode(reader);
                        if (dsym < 0 || dsym >= 30)
                            return  false;
                        int     d   =   int(kDistBase[dsym]);
                        if (kDistExtra[dsym] != 0)
                        {
                            const   int extra   =   reader.get(kDistExtra[dsym]);
                            if (extra < 0)
                                return  false;
                            d   +=  extra;
                        }
                        if (size_t(d) > out.size())
                            return  false;
                        const   size_t  start   =   out.size() - size_t(d);
                        for (int k = 0; k < length; ++k)
                            out.push_back(out[start + size_t(k)]);
                    }
                }
                if (final != 0)
                    break;
            }
            return  true;
        }
    }

    bool    gisGunzip(const uint8* src,size_t size,std::vector<uint8>& out)
    {
        out.clear();
        if (src == nullptr || size < 18)
            return  false;
        /// gzip 固定头:magic(2) method(1) flags(1) mtime(4) xfl(1) os(1)
        if (src[0] != 0x1F || src[1] != 0x8B || src[2] != 8)
            return  false;
        const   uint8 flags   =   src[3];
        size_t  pos             =   10;
        if (flags & 0x04)
        {
            if (pos + 2 > size)
                return  false;
            const   size_t  xlen    =   size_t(src[pos]) | (size_t(src[pos + 1]) << 8);
            pos += 2 + xlen;
        }
        if (flags & 0x08)
        {
            while (pos < size && src[pos] != 0) ++pos;
            ++pos;
        }
        if (flags & 0x10)
        {
            while (pos < size && src[pos] != 0) ++pos;
            ++pos;
        }
        if (flags & 0x02)
            pos += 2;
        if (pos >= size)
            return  false;

        GisBitReader    reader;
        reader._src     =   src + pos;
        reader._size    =   size - pos;
        /// 常见 .terrain 解压后约 8KB,预留降低扩容次数
        out.reserve(65536);
        return  gisInflateRaw(reader,out);
    }
}
