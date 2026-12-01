#pragma     once

#include    <streambuf>
#include    <istream>
#include    <cstddef>
#include    <algorithm>

namespace   FE
{
    /// <summary>
    /// 内存流缓冲区: 把一段外部只读内存包装成 std::basic_streambuf, 不做任何数据拷贝
    /// </summary>
    /// <typeparam name="CharT">字符类型</typeparam>
    /// <typeparam name="Traits">字符特性</typeparam>
    template <typename CharT = char,typename Traits = std::char_traits<CharT>>
    class   FEMemoryStreamBuf :public std::basic_streambuf<CharT, Traits>
    {
    public:
        using typename std::basic_streambuf<CharT, Traits>::int_type;
        using typename std::basic_streambuf<CharT, Traits>::pos_type;
        using typename std::basic_streambuf<CharT, Traits>::off_type;
        using typename std::basic_streambuf<CharT, Traits>::char_type;
        using typename std::basic_streambuf<CharT, Traits>::traits_type;

        /// <summary>
        /// 用外部内存构造缓冲区
        /// </summary>
        /// <param name="data">内存起始地址, 生命周期需覆盖本对象</param>
        /// <param name="size">内存字节数, 小于 0 时按 0 处理</param>
        FEMemoryStreamBuf(const CharT* data,std::ptrdiff_t size)
            :_base(data)
            ,_size(size > 0 ? size : 0)
            ,_pos(0)
        {
            /// 关键: 故意不调用 setg()。
            /// eback/gptr/egptr 保持空区间, 所有读操作都会落到下面重写的虚函数里。
        }

        /// <summary>
        /// 获取当前读游标位置
        /// </summary>
        /// <returns>相对内存起始地址的字节偏移</returns>
        std::ptrdiff_t  position() const
        {
            return  _pos;
        }

        /// <summary>
        /// 获取剩余可读字节数
        /// </summary>
        /// <returns>游标之后尚未读取的字节数</returns>
        std::ptrdiff_t  remaining() const
        {
            return  _size - _pos;
        }

    protected:
        /// <summary>
        /// 返回当前字符但不前进(供 sgetc/peek 使用)
        /// </summary>
        /// <returns>当前字符; 已到末尾返回 eof</returns>
        int_type    underflow() override
        {
            if (_pos >= _size)
                return  traits_type::eof();
            return  traits_type::to_int_type(_base[_pos]);
        }

        /// <summary>
        /// 取当前字符并前进一格(供 sbumpc/snextc/逐字符读使用)
        /// </summary>
        /// <returns>取出的字符; 已到末尾返回 eof</returns>
        int_type    uflow() override
        {
            if (_pos >= _size)
                return  traits_type::eof();
            return  traits_type::to_int_type(_base[_pos++]);
        }

        /// <summary>
        /// 批量读取, 是 read()/sgetn() 的快路径
        /// </summary>
        /// <param name="s">输出缓冲区</param>
        /// <param name="n">期望读取的字符数</param>
        /// <returns>实际读取的字符数</returns>
        std::streamsize     xsgetn(char_type* s,std::streamsize n) override
        {
            if (n <= 0)
                return  0;
            const   std::ptrdiff_t  avail   =   _size - _pos;
            const   std::streamsize toCopy  =   std::min<std::streamsize>(n,static_cast<std::streamsize>(avail));
            if (toCopy > 0)
            {
                traits_type::copy(s,_base + _pos,static_cast<std::size_t>(toCopy));
                _pos    +=  static_cast<std::ptrdiff_t>(toCopy);
            }
            return  toCopy;
        }

        /// <summary>
        /// 告知上层还有多少可读(供 in_avail 等使用)
        /// </summary>
        /// <returns>剩余可读字节数</returns>
        std::streamsize     showmanyc() override
        {
            return  static_cast<std::streamsize>(_size - _pos);
        }

        /// <summary>
        /// 相对定位(seekg)
        /// </summary>
        /// <param name="off">偏移量</param>
        /// <param name="dir">偏移基准</param>
        /// <param name="which">打开模式, 仅支持输入</param>
        /// <returns>新位置; 参数非法时返回 -1</returns>
        pos_type    seekoff(off_type off,std::ios_base::seekdir dir,std::ios_base::openmode which) override
        {
            if (!(which & std::ios_base::in))
                return  pos_type(off_type(-1));
            std::ptrdiff_t  np  =   0;
            switch (dir)
            {
            case std::ios_base::beg:    np  =   off;            break;
            case std::ios_base::cur:    np  =   _pos + off;     break;
            case std::ios_base::end:    np  =   _size + off;    break;
            default:                    return  pos_type(off_type(-1));
            }
            if (np < 0 || np > _size)
                return  pos_type(off_type(-1));
            _pos    =   np;
            return  pos_type(off_type(np));
        }

        /// <summary>
        /// 绝对定位(seekg)
        /// </summary>
        /// <param name="sp">目标位置</param>
        /// <param name="which">打开模式, 仅支持输入</param>
        /// <returns>新位置; 参数非法时返回 -1</returns>
        pos_type    seekpos(pos_type sp,std::ios_base::openmode which) override
        {
            if (!(which & std::ios_base::in))
                return  pos_type(off_type(-1));
            const   std::ptrdiff_t  np  =   static_cast<std::ptrdiff_t>(sp);
            if (np < 0 || np > _size)
                return  pos_type(off_type(-1));
            _pos    =   np;
            return  pos_type(off_type(np));
        }

    private:
        /// <summary>
        /// 内存起始地址(不拥有)
        /// </summary>
        const   CharT*          _base;
        /// <summary>
        /// 内存总字节数
        /// </summary>
        std::ptrdiff_t          _size;
        /// <summary>
        /// 当前读游标(字节偏移)
        /// </summary>
        std::ptrdiff_t          _pos;
    };

    /// <summary>
    /// 内存输入流: 对 FEMemoryStreamBuf 的便捷封装, 用法类似 std::istringstream
    /// </summary>
    class   FEMemoryIStream :public std::istream
    {
    public:
        /// <summary>
        /// 用一段外部内存构造输入流, 不拷贝数据
        /// </summary>
        /// <param name="data">数据起始地址, 生命周期需覆盖本对象</param>
        /// <param name="size">数据字节数</param>
        FEMemoryIStream(const char* data,std::ptrdiff_t size)
            :std::istream(nullptr)
            ,_buf(data,size)
        {
            rdbuf(&_buf);
            clear();
        }

    private:
        /// <summary>
        /// 底层内存缓冲区
        /// </summary>
        FEMemoryStreamBuf<char>     _buf;
    };

    /// <summary>
    /// 典型用法流程:
    /// <code>
    /// // 1. 准备一段只读内存(文件内容 / 网络包 / 解码后的资源块均可)
    /// const char*     data = ...;
    /// std::ptrdiff_t  size = ...;
    ///
    /// // 2. 用 FEMemoryIStream 包装, 不拷贝数据, 用法与 std::istringstream 一致
    /// FE::FEMemoryIStream in(data, size);
    ///
    /// // 3. 先读文件头, 用 gcount() 判断是否读够
    /// char    magic[4];
    /// in.read(magic, 4);
    /// if (in.gcount() != 4)
    ///     return false;                       // 数据不足
    ///
    /// // 4. 按需定位: 跳到末尾取总长度, 再回到头部之后
    /// in.seekg(0, std::ios::end);
    /// std::streamoff  total = in.tellg();
    /// in.seekg(4, std::ios::beg);
    ///
    /// // 5. 读取负载; read 短读会置 eofbit|failbit, 用 gcount() 取实际字节数
    /// std::vector<char>   payload(static_cast<std::size_t>(total) - 4);
    /// in.read(payload.data(), static_cast<std::streamsize>(payload.size()));
    /// if (!in)
    ///     return false;                       // 失败处理
    ///
    /// // 6. 也可以当作普通文本流使用
    /// std::string line;
    /// std::getline(in, line);
    ///
    /// // 若只需要底层缓冲区(自定义解析), 直接用 FEMemoryStreamBuf
    /// FE::FEMemoryStreamBuf<char> buf(data, size);
    /// buf.in_avail();                                  // 剩余可读字节数
    /// buf.pubseekoff(0, std::ios::end, std::ios::in);  // 定位到末尾
    /// </code>
    /// 注意: 传入的内存必须在本流对象的整个生命周期内保持有效;
    ///       本类不做任何拷贝, 也不负责释放该内存。
    /// </summary>
}
