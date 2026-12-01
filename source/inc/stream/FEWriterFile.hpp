#pragma     once
#include    "FEWriter.hpp"
namespace   FE
{
    /// <summary>
    /// 文件写入器: 将序列化数据以二进制方式写入磁盘文件
    /// </summary>
    class   FEWriterFile :public FEWriter
    {
    protected:
        /// <summary>
        /// 目标文件句柄, 打开成功时非空
        /// </summary>
        FILE*   _file   =   nullptr;
    public:
        /// <summary>
        /// 构造文件写入器, 以二进制写模式打开文件
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="fileName">目标文件路径</param>
        FEWriterFile(FEContext& ctx,const char* fileName)
            :FEWriter(ctx)
        {
            _file   =   fopen(fileName,"wb");
        }
        /// <summary>
        /// 析构时关闭文件
        /// </summary>
        ~FEWriterFile()
        {
            if (_file)
            {
                fclose(_file);
            }
        }
        /// <summary>
        /// 放弃文件所有权(置空句柄), 析构时不再关闭文件
        /// </summary>
        inline  void    detach()
        {
            _file   =   nullptr;
        }

        /// <summary>
        /// 是否有效
        /// </summary>
        /// <returns>true 表示文件已成功打开</returns>
        inline  bool    isValid() const
        {
            return  _file != nullptr;
        }
        /// <summary>
        /// 写缓冲区
        /// </summary>
        /// <param name="data">数据地址 </param>
        /// <param name="len">数据长度</param>
        /// <param name="tag">数据标签</param>
        /// <returns>写入大小,0失败</returns>
        virtual uint64  writeBuffer(const void*data,uint64 len ,const Tag& tag = {}) override
        {
            UNUSED(tag);
            assert(_file != nullptr);
            if (_file == nullptr || data == nullptr || len == 0)
                return  0;
            else
                return  fwrite(data,1,len,_file);
        }
        /// <summary>
        /// 获取位置
        /// </summary>
        /// <returns>当前写游标位置(字节)</returns>
        virtual uint64  tell() const    override
        {
            assert(_file != nullptr);
            if (_file == nullptr)
                return  0;
            else
                return  _ftelli64(_file);
        }
        /// <summary>
        /// 设置位置
        /// </summary>
        /// <param name="pos">目标位置(字节)</param>
        /// <returns>上一次的位置</returns>
        virtual uint64  seek(uint64_t pos) override
        {
            assert(_file != nullptr);
            if (_file == nullptr)
                return  0;
            auto    old =   tell();
            _fseeki64(_file,pos,SEEK_SET);
            return  old;
        }
        /// <summary>
        /// 关闭
        /// </summary>
        virtual  void    close()
        {
            if (_file)
            {
                fclose(_file);
                _file   =   nullptr;
            }
        }
    };
}

