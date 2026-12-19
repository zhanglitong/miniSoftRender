#pragma     once

#include    "FEDefine.h"
#include    "FEObject.h"
#include    "FEMath.hpp"
#include    "FEVector.hpp"
#include    "FEResult.hpp"
#include    "stream/FEReader.hpp"
#include    "stream/FEWriter.hpp"

namespace   FE
{

    DEFINE_CLASS_UUID(FEBuffer,"{8C83A851-2A7C-4E26-AE03-83F554D1EB92}");
    /// <summary>
    /// 缓冲区对象:持有原始字节数据(内部数组或外部指针)及其偏移/长度,
    /// 是资源管理器与序列化系统读写二进制数据的统一载体
    /// </summary>
    class   FE_API  FEBuffer :public FEObject
    {
        IMPLEMENT_CLASS_REFLECT(FEBuffer)
    public:
        using   Buffer  =   SharedPtr<FEBuffer>;
    public:
        /// <summary>
        /// 缓冲区创建参数:描述数据来源(内部数组或外部指针)及引用区间
        /// </summary>
        struct  CreateInfo
        {
            /// <summary>
            /// 内部数据数组(与 _ref 二选一)
            /// </summary>
            uint8s  _buffer;
            /// <summary>
            /// 数据的起始偏移量
            /// </summary>
            uint64  _offset =   0;
            /// <summary>
            /// 引用数据的长度
            /// </summary>
            uint64  _range  =   ~0ULL;
            /// <summary>
            /// 引用外部的缓冲
            /// </summary>
            uint8*  _ref    =   nullptr;
            /// <summary>
            /// 如果引用外部数据，是否需要释放
            /// </summary>
            bool    _free   =   false;
        public:
            /// <summary>
            /// 析构:引用外部数据且 _free 为 true 时释放 _ref
            /// </summary>
            ~CreateInfo()
            {
                if (_ref && _free)
                {
                    delete  []_ref;
                }
            }
            /// <summary>
            /// 获取数据起始地址(只读)
            /// </summary>
            /// <returns>数据源起始地址加上 _offset</returns>
            const   uint8*  dataPtr() const
            {
                if (_buffer.data())
                    return  _buffer.data() +  _offset;
                else
                    return  _ref + _offset;
            }
            /// <summary>
            /// 获取数据起始地址(可写)
            /// </summary>
            /// <returns>数据源起始地址加上 _offset</returns>
            inline  uint8*  dataPtr()
            {
                if (_buffer.data())
                    return  _buffer.data() +  _offset;
                else
                    return  _ref + _offset;
            }
            /// <summary>
            /// 获取数据起始地址(可写,与 dataPtr 等价)
            /// </summary>
            /// <returns>数据源起始地址加上 _offset</returns>
            inline  uint8*  data()
            {
                if (_buffer.data())
                    return  _buffer.data() +  _offset;
                else
                    return  _ref + _offset;
            }
            /// <summary>
            /// 获取数据起始地址(只读,与 dataPtr 等价)
            /// </summary>
            /// <returns>数据源起始地址加上 _offset</returns>
            const   uint8*  data() const
            {
                if (_buffer.data())
                    return  _buffer.data() +  _offset;
                else
                    return  _ref + _offset;
            }
            /// <summary>
            /// 获取有效数据长度
            /// </summary>
            /// <returns>_range 为默认值时返回内部数组长度减偏移,否则返回 _range</returns>
            inline  auto    length() const
            {
                return  _range == ~0ULL ? _buffer.size() - _offset : _range;
            }
        };
    public:
        /// <summary>
        /// 构造缓冲区
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        FEBuffer(FEContext& ctx)
            :FEObject(ctx)
        {}

        /// <summary>
        /// 拷贝构造,复制创建参数
        /// </summary>
        /// <param name="other">源缓冲区</param>
        FEBuffer(const FEBuffer& other)
            :FEObject(other)
        {
            _cInfo  =   other._cInfo;
        }
        /// <summary>
        /// 析构
        /// </summary>
        virtual ~FEBuffer() =   default;
        /// <summary>
        /// 获取创建信息(读写)
        /// </summary>
        /// <returns>创建信息引用</returns>
        inline  auto&       cInfo()
        {
            return  _cInfo;
        }
        /// <summary>
        /// 获取创建信息(只读方式)
        /// </summary>
        /// <returns>创建信息常量引用</returns>
        const   auto&       cInfo() const
        {
            return  _cInfo;
        }
        /// <summary>
        /// 获取有效数据长度
        /// </summary>
        /// <returns>数据长度(字节)</returns>
        const   uint64      length() const
        {
            return  _cInfo.length();
        }
        /// <summary>
        /// 获取数据起始地址(只读)
        /// </summary>
        /// <returns>数据起始地址</returns>
        const   uint8*      data() const
        {
            return  _cInfo.dataPtr();
        }
        /// <summary>
        /// 获取数据起始地址(可写)
        /// </summary>
        /// <returns>数据起始地址</returns>
        inline  uint8*      data()
        {
            return  _cInfo.dataPtr();
        }
        /// <summary>
        /// 把数据按指定类型解释(只读)
        /// </summary>
        /// <typeparam name="TAsTo">目标数据类型</typeparam>
        /// <returns>指向数据的 TAsTo 类型只读指针</returns>
        template<typename TAsTo>
        const   TAsTo*      dataAs() const
        {
            return  (const TAsTo*)_cInfo.dataPtr();
        }
        /// <summary>
        /// 把数据按指定类型解释(可写)
        /// </summary>
        /// <typeparam name="TAsTo">目标数据类型</typeparam>
        /// <returns>指向数据的 TAsTo 类型指针</returns>
        template<typename TAsTo>
        inline  TAsTo*      dataAs()
        {
            return   (TAsTo*)_cInfo.dataPtr();
        }
        /// <summary>
        /// 创建
        /// </summary>
        /// <param name="infor">缓冲区创建参数</param>
        /// <returns>创建结果,默认实现总是成功</returns>
        virtual FEResult    create(const CreateInfo& infor)
        {
            _cInfo  =   infor;
            return  FEResult::ER_SUCCESS;
        }
        
    protected:
        /// <summary>
        /// 子类实现
        /// </summary>
        /// <param name="writer">序列化写入器</param>
        /// <param name="">子类的分块信息(序列化时由基类填写)</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">上下文对象</param>
        virtual void        serializeTraits(FEWriter& writer,FEChunkInf& ,uint version,FESerializeCtx& ctx) const override;
        /// <summary>
        /// 子类实现,只关注自己需要读取的数据
        /// </summary>
        /// <param name="reader">反序列化读取器</param>
        /// <param name="">子类的分块信息(反序列化时由基类传入)</param>
        /// <param name="version">版本号</param>
        /// <param name="ctx">上下文对象</param>
        virtual void        deserializeTraits(FEReader& reader,const FEChunkInf&,uint version,FESerializeCtx& ctx) override;
    protected:
        /// <summary>
        /// 缓冲区创建参数
        /// </summary>
        CreateInfo  _cInfo;
    public:
        /// <summary>
        /// 加载文件
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="fileName">文件路径</param>
        /// <param name="mode">打开模式,默认 "rb" 二进制只读</param>
        /// <returns>加载后的缓冲区,失败时为空</returns>
        static  Buffer     loadFile(FEContext& ctx,const char* fileName,const char* mode = "rb");

        /// <summary>
        /// 把字节数据转成十进制文本, 每个字节一个数值, 以逗号分隔(如 "11,33,44,66")
        /// </summary>
        /// <param name="p">字节数据起始地址</param>
        /// <param name="length">字节数</param>
        /// <returns>十进制文本;数据为空或 length 为 0 时返回空串</returns>
        static  String      toString(const uint8* p,size_t length) ;
        /// <summary>
        /// 把字节数据转成十六进制文本, 每字节固定两位小写字符, 字节之间不加分隔符
        /// (如 {0x11,0x33,0x44} → "113344")
        /// </summary>
        /// <param name="p">字节数据起始地址</param>
        /// <param name="length">字节数</param>
        /// <returns>十六进制文本;数据为空或 length 为 0 时返回空串</returns>
        static  String      toHexString(const uint8* p,size_t length) ;
        /// <summary>
        /// 把字节数据转成 Base64 文本(RFC 4648, 使用 '+' '/' 字符表并以 '=' 补齐)
        /// </summary>
        /// <param name="p">字节数据起始地址</param>
        /// <param name="length">字节数</param>
        /// <returns>Base64 文本;数据为空或 length 为 0 时返回空串</returns>
        static  String      toBase64(const uint8* p,size_t length) ;    

        /// <summary>
        /// 把 toString 生成的十进制文本还原成字节数据, 数值之间以逗号/空白分隔
        /// </summary>
        /// <param name="str">十进制文本, 如 "11,33,44,66"</param>
        /// <returns>解析出的字节数据(超范围数值按 uint8 截断);文本为空时返回空数组</returns>
        static  uint8s      fromString(const String& str);
        /// <summary>
        /// 把 toHexString 生成的十六进制文本还原成字节数据, 每两个字符组成一个字节,
        /// 非法字符与落单的尾部字符会被跳过
        /// </summary>
        /// <param name="hexStr">十六进制文本, 如 "113344"</param>
        /// <returns>解析出的字节数据;文本为空时返回空数组</returns>
        static  uint8s      fromHexString(const String& hexStr);
        /// <summary>
        /// 把 toBase64 生成的 Base64 文本还原成字节数据(RFC 4648),
        /// 遇到 '=' 补齐符即停止, 空白与非法字符会被跳过
        /// </summary>
        /// <param name="base64">Base64 文本</param>
        /// <returns>解析出的字节数据;文本为空时返回空数组</returns>
        static  uint8s      fromBase64(const String& base64);

        /// <summary>
        /// 把 toString 生成的十进制文本还原到调用方提供的缓冲区, 数值之间以逗号/空白分隔
        /// </summary>
        /// <param name="str">十进制文本, 如 "11,33,44,66"</param>
        /// <param name="pOut">输出缓冲区起始地址</param>
        /// <param name="length">输出缓冲区可容纳的最大字节数</param>
        /// <returns>实际写入的字节数;缓冲区写满后的剩余数值不再解析</returns>
        static  size_t      fromString(const String& str,uint8* pOut,size_t length);
        /// <summary>
        /// 把 toHexString 生成的十六进制文本还原到调用方提供的缓冲区, 每两个字符组成一个字节,
        /// 非法字符与落单的尾部字符会被跳过
        /// </summary>
        /// <param name="str">十六进制文本, 如 "113344"</param>
        /// <param name="pOut">输出缓冲区起始地址</param>
        /// <param name="length">输出缓冲区可容纳的最大字节数</param>
        /// <returns>实际写入的字节数;缓冲区写满后的剩余字符不再解析</returns>
        static  size_t      fromHexString(const String& str,uint8* pOut,size_t length);
        /// <summary>
        /// 把 toBase64 生成的 Base64 文本还原到调用方提供的缓冲区(RFC 4648),
        /// 遇到 '=' 补齐符即停止, 空白与非法字符会被跳过
        /// </summary>
        /// <param name="str">Base64 文本</param>
        /// <param name="pOut">输出缓冲区起始地址</param>
        /// <param name="length">输出缓冲区可容纳的最大字节数</param>
        /// <returns>实际写入的字节数;缓冲区写满后的剩余字符不再解析</returns>
        static  size_t      fromBase64(const String& str,uint8* pOut,size_t length);
        
    };
    using   BufferCreateInfo    =   FEBuffer::CreateInfo;
    using   Buffer              =   SharedPtr<FEBuffer>;
    using   Buffers             =   std::vector<Buffer>;
    using   BufferPtr           =   SharedPtr<FEBuffer>;


}
