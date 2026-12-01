#pragma     once
#include    "../FEChunkInf.hpp"
#include    "../FEObject.h"
#include    "../FEDefine.h"
#include    "../FEAssetsMgr.h"
namespace   FE
{
    /// <summary>
    /// 文件读取器: 优先直接读取磁盘文件, 打开失败时回退到资产库的内存缓冲区
    /// </summary>
    class   FEReaderFile :public FEReader
    {
    protected:
        /// <summary>
        /// 文件句柄, 成功打开磁盘文件时非空
        /// </summary>
        FILE*       _file   =   nullptr;
        /// <summary>
        /// 内存缓冲区, 从资产库命中时使用
        /// </summary>
        Buffer      _memory =   nullptr;
        /// <summary>
        /// 内存缓冲区的当前读游标
        /// </summary>
        size_t      _cur    =   0;
        /// <summary>
        /// 内存缓冲区的总长度
        /// </summary>
        size_t      _size   =   0;
    public:
        /// <summary>
        /// 构造文件读取器, 按路径与模式打开文件
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="filePathName">文件路径</param>
        /// <param name="mode">fopen 打开模式, 默认 "rb" 二进制读</param>
        FEReaderFile(FEContext& ctx,const char* filePathName,const char* mode = "rb")
            :FEReader(ctx)
        {
            _file   =   fopen(filePathName,mode);
        }
        /// <summary>
        /// 析构时关闭文件
        /// </summary>
        ~FEReaderFile()
        {
            close();
        }
    public:
        /// <summary>
        /// 通过资源Id构造文件对象
        /// </summary>
        /// <param name="relPath">资源名称，相对路径</param>
        /// <returns>true 表示打开成功(磁盘文件或内存缓冲区可用)</returns>
        inline  bool    open(const char* relPath)
        {
            /// <summary>
            /// 关闭已经打开的文件或者内存对象
            /// </summary>
            close();
            /// 优先读取磁盘文件
            /// 方便外部排查问题，以及本地更新
            _file   =   fopen(relPath,"rb");
            if (_file)
            {
                _fseeki64(_file,0,  SEEK_END);
                _size           =   _ftelli64(_file);
                _fseeki64(_file,0,  SEEK_SET);
                _cur    =   0;
                _memory =   nullptr;
                _size   =   0;
                return  true;
            }
            else
            {
                /// 说明不是系统目录，按照常规文件处理
                if (relPath != nullptr)
                {
                    /// 查询相对目录，如果有缓冲区，则使用缓冲区
                    auto    buffer  =   FEAssetsMgr::instance().queryBuffer(relPath);
                    _file   =   nullptr;
                    _cur    =   0;
                    _memory =   buffer;
                    _size   =   buffer ? buffer->length() : 0;
                    return  buffer ? true : false;
                }
                else
                {
                    _file   =   nullptr;
                    _memory =   nullptr;
                    _cur    =   0;
                    _size   =   0;
                    return  false;
                }
            }
        }
        /// <summary>
        /// 是否是资产对象
        /// </summary>
        /// <returns>true 表示数据来自内存缓冲区</returns>
        inline  bool    isAssets() const
        {
            return  _memory != nullptr;
        }
        /// <summary>
        /// 是否有效
        /// </summary>
        /// <returns>true 表示文件或内存缓冲区至少有一个可用</returns>
        virtual bool    isValid() const override
        {
            return  _file != nullptr || _memory != nullptr;
        }
        /// <summary>
        /// 从文件或内存缓冲区读取指定字节数
        /// </summary>
        /// <param name="dst">输出缓冲区, 接收读出的数据</param>
        /// <param name="len">要读取的字节数</param>
        /// <returns>实际读取的字节数</returns>
        virtual uint64  readBuffer(void* dst,uint64 len) override
        {
            if (_file)
                return  fread(dst,1,len,_file);
            else if(_memory == nullptr)
                return  0;
            assert(_cur + len <= _size);
            if (_cur + len <= _size)
            {
                memcpy(dst,(char*)(_memory->data())+ _cur,len);
                _cur    +=  len;
                return  len;
            }
            else
            {
                memcpy(dst,(char*)(_memory->data())+ _cur,(_cur + len) - _size);
                _cur    =  _size;
                return  (_cur + len) - _size;
            }
        }

        /// <summary>
        /// 获取位置
        /// </summary>
        /// <returns>当前读游标位置(文件用 ftell, 内存用 _cur)</returns>
        virtual uint64  tell() const override
        {
            if (_file != nullptr)
                return  _ftelli64(_file);
            else
                return  _cur;
        }
        /// <summary>
        /// 设置位置
        /// </summary>
        /// <param name="pos">目标位置(字节)</param>
        /// <returns>上一次的位置</returns>
        virtual uint64  seek(uint64 pos) override
        {
            assert(_file!=nullptr);
            if (_file )
            {
                uint64  old =   tell();
                _fseeki64(_file,pos,SEEK_SET);
                return  old;
            }
            else
            {
                uint64  old =   _cur;
                _cur        =   pos;
                return  old;
            }
        }
        /// <summary>
        /// 跳过
        /// </summary>
        /// <param name="pos">相对当前游标的偏移字节数(可为负)</param>
        /// <returns>上一次的位置</returns>
        virtual uint64  skip(int64 pos) override
        {
           return   seek(tell() + pos);
        }
        /// <summary>
        /// 获取长度
        /// </summary>
        /// <returns>数据总长度(字节)</returns>
        virtual uint64  length() const override
        {
            if (_file == nullptr)
                return  _size;
            _fseeki64(_file,0,SEEK_END);
            auto    len =   _ftelli64(_file);
            _fseeki64(_file,0,SEEK_SET);
            return  len;
        }

        /// <summary>
        /// 关闭文件并复位内存缓冲状态
        /// </summary>
        virtual void    close() override
        {
            if (_file)
            {
                fclose(_file);
                _file   =   nullptr;
            }
            _memory =   nullptr;
            _cur    =   0;
            _size   =   0;
        }
        /// <summary>
        /// 是否已到达数据末尾
        /// </summary>
        /// <returns>true 表示已读到末尾</returns>
        virtual bool    end()
        {
            if (_file)
                return  feof(_file) != 0;
            else
                return  _cur >= _size;
        }
    };

    using   FEReaderPtr     =   SharedPtr<FEReader>;
}

