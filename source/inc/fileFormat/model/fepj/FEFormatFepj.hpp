#pragma     once
#include    "../../../FEFileFormat.hpp"
#include    "../../../FEWriterHelper.hpp"
#include    "../../../FEReaderHelper.hpp"

namespace   FE
{
    /// <summary>
    /// fepj 文件头:提供魔数校验与整体读写
    /// 内容为固定布局的 Header,序列化时按字节整体写入
    /// </summary>
    struct  FEFepjHeader
    {
        /// <summary>
        /// 文件头字段:魔数、版本、时间与节点/对象计数
        /// </summary>
        struct  Header
        {
            /// <summary>
            /// 文件标识,固定为 "fepj"
            /// </summary>
            char    _magic[4]   =   {'f','e','p','j'};
            /// <summary>
            /// 文件版本(MAKE_VERSION 编码)
            /// </summary>
            uint    _version    =   MAKE_VERSION(1,0,0,0);
            /// <summary>
            /// 写入时间戳,保持 0 以保证同一场景保存结果可复现
            /// </summary>
            uint64  _datetime   =   0;
            /// <summary>
            /// 节点总数(根节点 + 内联子节点)
            /// </summary>
            uint64  _nodeCnt    =   0;
            /// <summary>
            /// 对象表条目总数
            /// </summary>
            uint64  _objectCnt  =   0;
        };
        /// <summary>
        /// 构造文件头
        /// </summary>
        /// <param name="cacheFromSystem">是否从系统缓存读取(当前未使用)</param>
        FEFepjHeader(bool cacheFromSystem )
        {
            UNUSED(cacheFromSystem);
        }
        /// <summary>
        /// 校验文件头魔数是否为 "fepj"
        /// </summary>
        /// <returns>true 表示文件头有效</returns>
        bool    isValid() const
        {
            return  strncmp(_header._magic,"fepj",4) == 0;
        }
        /// <summary>
        /// 将文件头写入写入器
        /// </summary>
        /// <param name="writer">输出写入器</param>
        /// <returns>写入的字节数</returns>
        size_t    write(FEWriter& writer)
        {
            return  writer.write(_header);
        }
        /// <summary>
        /// 从读取器读取文件头
        /// </summary>
        /// <param name="reader">输入读取器</param>
        /// <returns>读取的字节数</returns>
        size_t  read(FEReader& reader)
        {
            return  reader.read(_header);
        }
    public:
        /// <summary>
        /// 文件头数据
        /// </summary>
        Header  _header;
    };

    /// <summary>
    /// fepj 格式描述:向引擎注册 .fepj 扩展名、读写模式与数据类型
    /// </summary>
    class   FEFepjFormat
    {
    public:
        /// <summary>
        /// 构造 fepj 格式描述
        /// </summary>
        /// <param name="id">读写组件的 CLSId</param>
        /// <returns>只包含一个 .fepj 格式的列表</returns>
        static  Formats formats(const CLSId& id)
        {
            FEFileFormat    fmt(".fepj","1.0.0.0","FE Buildin Format!");
            fmt._loaderId   =   id;
            fmt._type       =   FEFileFormat::DT_Model;
            fmt._mode       =   FEFileFormat::SM_FILE|FEFileFormat::SM_MEMORY;
            return  {fmt};
        }
    };
}
