/// test.stream.memory
/// FEMemoryStd 测试(纯 CPU,不需要显卡):
///   1. FEMemoryStreamBuf 基础游标: position/remaining/sgetc/sbumpc/sgetn
///   2. seekoff/seekpos: beg/cur/end 与越界失败
///   3. FEMemoryIStream 读满/短读(gcount/eof/fail)
///   4. seekg 定位与越界失败
///   5. 空缓冲区 / 负长度缓冲区
///   6. 内嵌 '\0' 的二进制数据
///   7. in_avail / readsome
///   8. getline 与格式化 >>

#include    <cstdio>
#include    <cstring>
#include    <ios>
#include    <string>

#include    "../../inc/stream/FEMemoryStd.hpp"

using   namespace   FE;

namespace
{
    int     g_pass  =   0;
    int     g_fail  =   0;

    void    check(bool ok,const char* label)
    {
        if (ok)     {   ++  g_pass;     printf("[PASS] %s\n",label);    }
        else        {   ++  g_fail;     printf("[FAIL] %s\n",label);    }
        fflush(stdout);
    }

    /// <summary>
    /// 判断 seek 返回值是否为"无效位置"(-1)
    /// </summary>
    bool    badPos(std::streampos p)
    {
        return  static_cast<std::streamoff>(p) == -1;
    }
}

int main()
{
    // ---- 1. 底层缓冲区: 游标与逐字符/批量读 ----
    {
        const char* data    =   "0123456789";   // 10 字节
        FEMemoryStreamBuf<char> buf(data, 10);
        check(buf.position() == 0 && buf.remaining() == 10, "buf: 初始游标 0, 剩余 10");

        check(buf.sgetc() == '0' && buf.position() == 0, "buf: sgetc 返回当前字符且不前进");
        check(buf.sbumpc() == '0' && buf.position() == 1, "buf: sbumpc 取走并前进");
        check(buf.snextc() == '2' && buf.position() == 2, "buf: snextc 跳过后返回下一字符");

        char    tmp[8]  =   {0};
        check(buf.sgetn(tmp, 4) == 4 && std::memcmp(tmp, "2345", 4) == 0, "buf: sgetn 批量读 4 字节");
        check(buf.position() == 6 && buf.remaining() == 4, "buf: sgetn 后游标为 6");

        check(buf.sgetn(tmp, 8) == 4, "buf: 剩余不足时 sgetn 只读 4 字节");
        check(buf.position() == 10 && buf.remaining() == 0, "buf: 读空后剩余为 0");
        check(buf.sgetc() == std::char_traits<char>::eof(), "buf: 末尾 sgetc 返回 eof");
        check(buf.snextc() == std::char_traits<char>::eof(), "buf: 末尾 snextc 返回 eof");
        check(buf.sputc('x') == std::char_traits<char>::eof(), "buf: 只读, sputc 返回 eof");
    }

    // ---- 2. seekoff / seekpos ----
    {
        const char* data    =   "0123456789";
        FEMemoryStreamBuf<char> buf(data, 10);
        check(buf.pubseekoff(3, std::ios_base::beg, std::ios_base::in) == 3 && buf.position() == 3, "seekoff: beg 定位到 3");
        check(buf.pubseekoff(-2, std::ios_base::end, std::ios_base::in) == 8 && buf.position() == 8, "seekoff: end-2 定位到 8");
        check(buf.pubseekoff(-6, std::ios_base::cur, std::ios_base::in) == 2 && buf.position() == 2, "seekoff: cur-6 定位到 2");
        check(buf.pubseekpos(5, std::ios_base::in) == 5 && buf.position() == 5, "seekpos: 绝对定位到 5");

        check(badPos(buf.pubseekoff(11, std::ios_base::beg, std::ios_base::in)), "seekoff: 越界返回 -1");
        check(badPos(buf.pubseekoff(-1, std::ios_base::beg, std::ios_base::in)), "seekoff: 负位置返回 -1");
        check(badPos(buf.pubseekoff(0, std::ios_base::cur, std::ios_base::out)), "seekoff: 非输入模式返回 -1");
        check(badPos(buf.pubseekpos(11, std::ios_base::in)), "seekpos: 越界返回 -1");
        check(buf.position() == 5, "seek 失败后游标保持不变");

        check(buf.pubseekoff(5, std::ios_base::cur, std::ios_base::in) == 10, "seekoff: 允许定位到末尾");
        check(buf.remaining() == 0, "seekoff: 定位到末尾后剩余为 0");
    }

    // ---- 3. 读满 / 短读 ----
    {
        const char* data    =   "0123456789";
        FEMemoryIStream s(data, 10);
        char    tmp[16] =   {0};
        s.read(tmp, 10);
        check(s.gcount() == 10 && std::memcmp(tmp, data, 10) == 0, "istream: read 读满 10 字节");
        check(!s.eof() && !s.fail() && s.good(), "istream: 读满后状态正常");
        check(s.peek() == std::char_traits<char>::eof() && s.eof(), "istream: 末尾 peek 置 eofbit");

        FEMemoryIStream shortRead(data, 10);
        std::memset(tmp, 0, sizeof(tmp));
        shortRead.read(tmp, 15);
        check(shortRead.gcount() == 10 && shortRead.eof() && shortRead.fail(), "istream: 短读置 eofbit|failbit");
        check(std::memcmp(tmp, data, 10) == 0, "istream: 短读内容正确");

        FEMemoryIStream one(data, 10);
        check(one.get() == '0' && one.gcount() == 1, "istream: get 读取单字符");
    }

    // ---- 4. seekg ----
    {
        const char* data    =   "0123456789";
        FEMemoryIStream s(data, 10);
        s.seekg(3);
        check(s.good() && s.get() == '3', "seekg: beg 定位后读取");
        s.seekg(-2, std::ios::end);
        check(s.get() == '8', "seekg: end-2 定位后读取");
        s.seekg(-6, std::ios::cur);
        check(s.get() == '3', "seekg: cur-6 定位后读取");
        check(s.tellg() == std::streampos(4), "seekg: tellg 返回当前游标");

        s.seekg(11);
        check(s.fail(), "seekg: 越界置 failbit");
        s.clear();
        s.seekg(0);
        check(s.good(), "seekg: clear 后可继续使用");
    }

    // ---- 5. 空缓冲区 / 负长度 ----
    {
        FEMemoryIStream empty(nullptr, 0);
        check(empty.rdbuf()->in_avail() == 0, "空流: in_avail 为 0");
        char    c   =   0;
        empty.read(&c, 1);
        check(empty.gcount() == 0 && empty.eof() && empty.fail(), "空流: read 短读置 eofbit|failbit");

        FEMemoryIStream negative("abc", -5);
        check(negative.rdbuf()->in_avail() == 0, "负长度: 按空流处理");
        check(negative.peek() == std::char_traits<char>::eof(), "负长度: peek 返回 eof");

        FEMemoryStreamBuf<char> nbuf(nullptr, -1);
        check(nbuf.position() == 0 && nbuf.remaining() == 0, "负长度缓冲区: 大小钳到 0");
    }

    // ---- 6. 内嵌 '\0' 的二进制数据 ----
    {
        const char  bin[]   =   {'A', '\0', 'B', '\0', 'C'};
        FEMemoryIStream s(bin, sizeof(bin));
        char    out[8]  =   {0};
        s.read(out, sizeof(bin));
        check(s.gcount() == 5 && std::memcmp(out, bin, 5) == 0, "二进制: 内嵌 '\\0' 完整读出");
    }

    // ---- 7. in_avail / readsome ----
    {
        const char* data    =   "0123456789";
        FEMemoryIStream s(data, 10);
        check(s.rdbuf()->in_avail() == 10, "in_avail: 初始为 10");
        char    tmp[4]  =   {0};
        check(s.readsome(tmp, 4) == 4, "readsome: 读到 4 字节");
        check(s.rdbuf()->in_avail() == 6, "in_avail: 读 4 字节后剩 6");

        FEMemoryIStream empty(nullptr, 0);
        check(empty.readsome(tmp, 4) == 0, "readsome: 空流返回 0");
    }

    // ---- 8. getline / 格式化 >> ----
    {
        const char* text    =   "line1\nline2\n";
        FEMemoryIStream s(text, 12);
        char    line[16]    =   {0};
        s.getline(line, sizeof(line));
        check(s.good() && std::strcmp(line, "line1") == 0, "getline: 第一行");
        s.getline(line, sizeof(line));
        check(std::strcmp(line, "line2") == 0, "getline: 第二行");

        FEMemoryIStream nums("123 456", 7);
        int     a   =   0;
        int     b   =   0;
        nums >> a >> b;
        check(!nums.fail() && a == 123 && b == 456, "operator>>: 格式化读取两个整数");
    }

    printf("\n==== test.stream.memory: %d passed, %d failed ====\n", g_pass, g_fail);
    return  g_fail == 0 ? 0 : 1;
}
