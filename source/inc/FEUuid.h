#pragma     once

#include    "FEDefine.h"
#include    <cstring>

#ifndef GUID_DEFINED
#define GUID_DEFINED 1
    typedef struct _GUID
    {
        unsigned int   Data1;
        unsigned short Data2;
        unsigned short Data3;
        unsigned char  Data4[ 8 ];
    } GUID;
    const GUID  GUID_NULL   =   {0,0,0,{0,0,0,0,0,0,0,0}};

#endif

namespace   FE
{
    class   FE_API  FEUuid
    {
    public:
        union
        {
            uint64  _64[2];
            uint32  _32[4];
            uint16  _16[8];
            uint8   _8[16];
            GUID    _guid;
        };
    public:
        /// <summary>
        /// 构造全零 UUID
        /// </summary>
        FEUuid()
        {
            _64[0]  =   0;
            _64[1]  =   0;
        }
        /// <summary>
        /// 由 GUID 构造 UUID
        /// </summary>
        /// <param name="guid">源 GUID</param>
        explicit    FEUuid(const GUID& guid)
        {
            _guid   =   guid;
        }
        /// <summary>
        /// 赋值运算
        /// </summary>
        /// <param name="right">源 UUID</param>
        /// <returns>自身引用</returns>
        inline  auto&   operator = (const FEUuid& right)
        {
            if (this == &right)
                return *this;
            _64[0]   =   right._64[0];
            _64[1]   =   right._64[1];
            return *this;
        }
        /// <summary>
        /// 相等比较
        /// </summary>
        /// <param name="right">源 UUID</param>
        /// <returns>true 表示相等</returns>
        inline  bool    operator ==(const FEUuid& right) const
        {
            return  _64[0] == right._64[0] && _64[1] == right._64[1] ;
        }
        /// <summary>
        /// 不相等比较
        /// </summary>
        /// <param name="right">源 UUID</param>
        /// <returns>true 表示不相等</returns>
        inline  bool    operator !=(const FEUuid& right) const
        {
            return  _64[0] != right._64[0] || _64[1] != right._64[1] ;
        }
        /// <summary>
        /// 与 GUID 的相等比较
        /// </summary>
        /// <param name="guid">源 GUID</param>
        /// <returns>true 表示相等</returns>
        inline  bool    operator ==(const GUID& guid) const
        {
            return ((*this) == FEUuid(guid));
        }
        /// <summary>
        /// 与 GUID 的不相等比较
        /// </summary>
        /// <param name="guid">源 GUID</param>
        /// <returns>true 表示不相等</returns>
        inline  bool    operator !=(const GUID& guid) const
        {
            return !((*this) != FEUuid(guid));
        }
        /// <summary>
        /// 是否为零 UUID(与静态 zero() 对应)
        /// </summary>
        /// <returns>true 表示全零</returns>
        inline  bool    isZero() const
        {
            return  _64[0] == 0 && _64[1] == 0;
        }
        /// <summary>
        /// 大小比较,大于
        /// </summary>
        /// <param name="right">源 UUID</param>
        /// <returns>true 表示大于</returns>
        inline  bool    operator > (const FEUuid& right) const
        {
            if (_64[0] != right._64[0])
                return  _64[0] > right._64[0];
            else
                return  _64[1] > right._64[1];
        }
        /// <summary>
        /// 大小比较,小于(用于排序与有序容器)
        /// </summary>
        /// <param name="right">源 UUID</param>
        /// <returns>true 表示小于</returns>
        inline  bool    operator < (const FEUuid& right) const
        {
            if (_64[0] != right._64[0])
                return  _64[0] < right._64[0];
            else
                return  _64[1] < right._64[1];
        }
        /// <summary>
        /// 与GUID的赋值运算
        /// </summary>
        /// <param name="guid">源 GUID</param>
        /// <returns>自身引用</returns>
        inline  auto&   operator = (const GUID& guid)
        {
            _guid   =   guid;
            return *this;
        }

        /// <summary>
        /// 隐式转换为 GUID
        /// </summary>
        /// <returns>对应的 GUID 值</returns>
        inline  operator    GUID() const
        {
            return  _guid;
        }
        /// <summary>
        /// 转为标准大括号格式的字符串,如 {XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX}
        /// </summary>
        /// <returns>UUID 字符串</returns>
        inline  String  toString() const
        {
            char    szBuf[64]   =   {0};
            sprintf_s(szBuf, sizeof(szBuf)
                , "{%08X-%04hX-%04hX-%02hhX%02hhX-%02hhX%02hhX%02hhX%02hhX%02hhX%02hhX}"
                , _guid.Data1
                , _guid.Data2
                , _guid.Data3
                , _guid.Data4[0], _guid.Data4[1]
                , _guid.Data4[2], _guid.Data4[3]
                , _guid.Data4[4], _guid.Data4[5]
                , _guid.Data4[6], _guid.Data4[7]);
            return  szBuf;
        }
    public:
        /// <summary>
        /// 生成一个新的随机 UUID
        /// </summary>
        /// <returns>新生成的 UUID</returns>
        static  FEUuid  create();
        /// <summary>
        /// 由字符串解析 UUID
        /// </summary>
        /// <param name="uuid">UUID 字符串</param>
        /// <param name="pResult">解析结果,nullptr 表示不关心</param>
        /// <returns>解析出的 UUID,失败时为零值</returns>
        static  FEUuid  from(const char* uuid,bool* pResult = nullptr);
        /// <summary>
        /// 由原始字节缓冲构造 UUID
        /// </summary>
        /// <param name="buffer">至少 16 字节的缓冲</param>
        /// <returns>构造出的 UUID</returns>
        static  FEUuid  fromBuffer(const void* buffer)
        {
            FEUuid  uuid;
            memcpy(&uuid._64,buffer,sizeof(uuid._64));
            return  uuid;
        }
        /// <summary>
        /// 获取全零 UUID 的只读引用
        /// </summary>
        /// <returns>全零 UUID</returns>
        static  auto&   zero()
        {
            static const FEUuid nullUuid;
            return  nullUuid;
        }
    };

    using   Uuids   =   std::vector<FEUuid>;
}


namespace   std
{
    template<>
    class   hash<FE::FEUuid>
    {
    public:
        /// <summary>
        /// 计算 UUID 的哈希值(FNV-1a)
        /// </summary>
        /// <param name="key">待哈希的 UUID</param>
        /// <returns>哈希值</returns>
        inline  uint64_t operator()(const FE::FEUuid& key) const noexcept
        {
            constexpr uint64_t _FNV_offset_basis = 14695981039346656037ULL;
            constexpr uint64_t _FNV_prime        = 1099511628211ULL;
            uint64_t    val    =   _FNV_offset_basis;
            for (size_t i = 0; i < 4; ++i)
            {
                val ^=  static_cast<uint64_t>(key._32[i]);
                val *=  _FNV_prime;
            }
            return val;
        }
    };
}

