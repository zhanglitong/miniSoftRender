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
    };
    using   BufferCreateInfo    =   FEBuffer::CreateInfo;
    using   Buffer              =   SharedPtr<FEBuffer>;
    using   Buffers             =   std::vector<Buffer>;
    using   BufferPtr           =   SharedPtr<FEBuffer>;


}
