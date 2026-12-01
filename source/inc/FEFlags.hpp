#pragma     once
#include    <initializer_list>
#include    <cstddef>

namespace   FE
{
    /// <summary>
    /// EnumType:枚举类型
    /// DataType:保存标志的数据类型(通常为int)
    /// eg:
    ///     enum MyFlag
    ///     {
    ///         MF_value0 = 1 << 0,
    ///         MF_value1 = 1 << 1,
    ///         MF_value2 = 1 << 2,
    ///     }
    ///     using MyFlags = FEFlags<MyFlag, int>;
    /// </summary>
    /// <typeparam name="EnumType">标志枚举类型,每个枚举值对应一个二进制位</typeparam>
    /// <typeparam name="DataType">存放标志位的整数类型(如 int、uint16_t)</typeparam>
    template<class EnumType, class DataType>
    class   FEFlags
    {
    public:
        using EnumFlags = std::initializer_list<EnumType>;
        using DataFlags = std::initializer_list<DataType>;
    private:
        /// <summary>
        /// 标志位数据,每个二进制位对应一个标志
        /// </summary>
        DataType _flags;
    public:
        /// <summary>
        /// 构造空标志集,所有位清零
        /// </summary>
        inline FEFlags()
        {
            _flags = DataType(0);
        }
        /// <summary>
        /// 用单个枚举标志构造
        /// </summary>
        /// <param name="flag">初始标志值</param>
        inline FEFlags(EnumType flag)
        {
            _flags = (DataType)flag;
        }
        /// <summary>
        /// 用原始数据类型值构造
        /// </summary>
        /// <param name="flag">初始标志位数据</param>
        inline FEFlags(DataType flag)
        {
            _flags = flag;
        }
        /// <summary>
        /// 拷贝构造
        /// </summary>
        /// <param name="other">被拷贝的标志集</param>
        inline FEFlags(const FEFlags& other)
        {
            _flags = other._flags;
        }
        /// <summary>
        /// 用枚举标志列表构造,列表内各项按位或合并
        /// </summary>
        /// <param name="flags">初始枚举标志列表</param>
        FEFlags(const EnumFlags& flags)
        {
            _flags = DataType(0);
            for (auto itr = flags.begin(); itr != flags.end(); ++itr)
            {
                _flags |= (*itr);
            }
        }
        /// <summary>
        /// 用原始数据标志列表构造,列表内各项按位或合并
        /// </summary>
        /// <param name="flags">初始标志位数据列表</param>
        FEFlags(const DataFlags& flags)
        {
            _flags = DataType(0);
            for (auto itr = flags.begin(); itr != flags.end(); ++itr)
            {
                _flags |= (*itr);
            }
        }
        /// <summary>
        /// 赋值运算,复制标志位数据
        /// </summary>
        /// <param name="other">被赋值的标志集</param>
        /// <returns>this 引用</returns>
        inline auto&    operator=(const FEFlags& other)
        {
            _flags = other._flags;
            return *this;
        }
        /// <summary>
        /// 析构函数
        /// </summary>
        inline ~FEFlags()
        {}
    public:
        /// <summary>
        /// 获取 flags
        /// </summary>
        /// <returns>标志位原始数据</returns>
        inline  auto    data() const
        {
            return _flags;
        }
        /// <summary>
        /// 添加flag
        /// </summary>
        /// <param name="flag">要添加的枚举标志</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   addFlag(EnumType flag)
        {
            _flags |= flag;
            return *this;
        }
        /// <summary>
        /// 添加flag
        /// </summary>
        /// <param name="flag">要添加的标志位数据</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   addFlag(DataType flag)
        {
            _flags |= flag;
            return *this;
        }
        /// <summary>
        /// 添加标志位数据(按位或)
        /// </summary>
        /// <param name="flag">要添加的标志位数据</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   addFlags(DataType flag)
        {
            _flags |= flag;
            return *this;
        }
        /// <summary>
        /// 移除flag
        /// </summary>
        /// <param name="flag">要移除的枚举标志</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   removeFlag(EnumType flag)
        {
            _flags &= ~flag;
            return *this;
        }
        /// <summary>
        /// 移除flag
        /// </summary>
        /// <param name="flag">要移除的标志位数据</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   removeFlag(DataType flag)
        {
            _flags &= ~flag;
            return *this;
        }
        /// <summary>
        /// 设置标记
        /// </summary>
        /// <param name="flag">要设置的枚举标志</param>
        /// <param name="bOn">bOn 如果为true，添加flag，否则移除flag</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   setFlag(EnumType flag, bool bOn = true)
        {
            if (bOn)
                return addFlag(flag);
            else
                return removeFlag(flag);
        }
        /// <summary>
        /// bOn 如果为true，添加flag，否则移除flag
        /// </summary>
        /// <param name="flag">要设置的标志位数据</param>
        /// <param name="bOn">如果为true，添加flag，否则移除flag</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto    setFlag(DataType flag, bool bOn = true)
        {
            if (bOn)
                return addFlag(flag);
            else
                return removeFlag(flag);
        }
        /// <summary>
        /// 是否包含某个 flag
        /// </summary>
        /// <param name="flag">要检测的枚举标志</param>
        /// <returns>true 表示该标志位已全部置位</returns>
        inline  bool    hasFlag(EnumType flag) const
        {
            return  (_flags & flag) == DataType(flag);
        }
        /// <summary>
        /// 是否包含某个 flag
        /// </summary>
        /// <param name="flag">要检测的标志位数据</param>
        /// <returns>true 表示该标志位已全部置位</returns>
        inline  bool    hasFlag(DataType flag) const
        {
            return  (_flags & flag) == DataType(flag);
        }
        /// <summary>
        /// 是否包含任意一个 flag
        /// </summary>
        /// <param name="flag">要检测的标志位数据</param>
        /// <returns>true 表示至少有一个位被置位</returns>
        inline  bool    containFlag(DataType flag) const
        {
            return  (_flags & flag) != 0;
        }
        /// <summary>
        /// 添加 flags
        /// </summary>
        /// <param name="flags">要添加的枚举标志列表</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   addFlags(const EnumFlags& flags)
        {
            for (auto itr = flags.begin(); itr != flags.end(); ++itr)
            {
                this->addFlag(*itr);
            }
            return *this;
        }
        /// <summary>
        /// 添加 flags
        /// </summary>
        /// <param name="flags">要添加的标志位数据列表</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   addFlags(const DataFlags& flags)
        {
            for (auto itr = flags.begin(); itr != flags.end(); ++itr)
            {
                this->addFlag(*itr);
            }
            return *this;
        }
        /// <summary>
        /// 移除flags
        /// </summary>
        /// <param name="flags">要移除的枚举标志列表</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   removeFlags(const EnumFlags& flags)
        {
            for (auto itr = flags.begin(); itr != flags.end(); ++itr)
            {
                this->removeFlag(*itr);
            }
            return *this;
        }
        /// <summary>
        /// 移除flags
        /// </summary>
        /// <param name="flags">要移除的标志位数据列表</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   removeFlags(const DataFlags& flags)
        {
            for (auto itr = flags.begin(); itr != flags.end(); ++itr)
            {
                this->removeFlag(*itr);
            }
            return *this;
        }
        /// <summary>
        /// 移除标志位数据(按位与非)
        /// </summary>
        /// <param name="flags">要移除的标志位数据</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   removeFlags(DataType flags)
        {
            _flags &= ~flags;
            return *this;
        }
        /// <summary>
        /// 批量设置枚举标志: bOn 为 true 时全部添加,否则全部移除
        /// </summary>
        /// <param name="flags">要设置的枚举标志列表</param>
        /// <param name="bOn">bOn 如果为true，添加flag，否则移除flag</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   setFlags(EnumFlags flags, bool bOn = true)
        {
            if (bOn)
                return addFlags(flags);
            else
                return removeFlags(flags);
        }
        /// <summary>
        /// bOn 如果为true，添加flag，否则移除flag
        /// </summary>
        /// <param name="flags">要设置的标志位数据列表</param>
        /// <param name="bOn">如果为true，添加flag，否则移除flag</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   setFlags(DataFlags flags, bool bOn = true)
        {
            if (bOn)
                return addFlags(flags);
            else
                return removeFlags(flags);
        }
        /// <summary>
        /// 是否包含任意一个标志位
        /// </summary>
        /// <param name="flags">要检测的标志位数据</param>
        /// <returns>true 表示至少有一个位被置位</returns>
        inline  bool   hasFlags(DataType flags)
        {
            return  (_flags & flags) ? true : false;
        }
        /// <summary>
        /// 所有的 flag 均被包含时返回 true, 否则返回false
        /// </summary>
        /// <param name="flags">要检测的枚举标志列表</param>
        /// <returns>true 表示列表中每个标志位都已置位</returns>
        inline  bool    hasFlags(const EnumFlags& flags) const
        {
            for (auto itr = flags.begin(); itr != flags.end(); ++itr)
            {
                if (!this->hasFlag(*itr))
                    return false;
            }
            return true;
        }
        /// <summary>
        /// 是否包含 flags
        /// 所有的 flag 均被包含时返回 true, 否则返回false
        /// </summary>
        /// <param name="flags">要检测的标志位数据列表</param>
        /// <returns>true 表示列表中每个标志位都已置位</returns>
        inline  bool    hasFlags(const DataFlags& flags) const
        {
            for (auto itr = flags.begin(); itr != flags.end(); ++itr)
            {
                if (!this->hasFlag(*itr))
                    return false;
            }
            return true;
        }
        /// <summary>
        /// 获取已设置标记位的个数
        /// </summary>
        /// <returns>置位的二进制位数量</returns>
        inline  size_t  flagCount() const
        {
            size_t dataSize = sizeof(DataType) * 8;
            size_t flagCount = 0;
            for (size_t i = 0; i < dataSize; ++i)
            {
                DataType d = 1 << i;
                if (hasFlag(d))
                    flagCount++;
            }
            return flagCount;
        }
        /// <summary>
        /// 定义到bool的隐式转换
        /// </summary>
        /// <returns>true 表示没有任何标志位被置位</returns>
        inline  bool    operator !() const
        {
            return _flags == DataType(0);
        }
        /// <summary>
        /// ~ 运算
        /// </summary>
        /// <returns>所有位取反后的新标志集</returns>
        inline  auto    operator~() const
        {
            return FEFlags<EnumType, DataType>(~_flags);
        }
        /// <summary>
        /// &运算
        /// </summary>
        /// <param name="flag">参与与运算的枚举标志</param>
        /// <returns>与运算结果的新标志集</returns>
        inline  FEFlags operator&(EnumType flag) const
        {
            return FEFlags(this->_flags & flag);
        }
        /// <summary>
        /// & 运算
        /// </summary>
        /// <param name="flag">参与与运算的标志位数据</param>
        /// <returns>与运算结果的新标志集</returns>
        inline  FEFlags operator&(DataType flag) const
        {
            return FEFlags(this->_flags & flag);
        }
        /// <summary>
        /// & 运算
        /// </summary>
        /// <param name="other">参与与运算的另一个标志集</param>
        /// <returns>与运算结果的新标志集</returns>
        inline  FEFlags operator&(const FEFlags& other) const
        {
            return FEFlags(this->_flags & other._flags);
        }
        /// <summary>
        /// &= 运算
        /// </summary>
        /// <param name="flag">参与与运算的枚举标志</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   operator&=(EnumType flag)
        {
            this->_flags &= flag;
            return *this;
        }
        /// <summary>
        /// &= 运算
        /// </summary>
        /// <param name="flag">参与与运算的标志位数据</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   operator&=(DataType flag)
        {
            this->_flags &= flag;
            return *this;
        }
        /// <summary>
        /// &= 运算
        /// </summary>
        /// <param name="other">参与与运算的另一个标志集</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   operator&=(const FEFlags& other)
        {
            this->_flags &= other._flags;
            return *this;
        }
        /// <summary>
        /// | 运算
        /// </summary>
        /// <param name="flag">参与或运算的枚举标志</param>
        /// <returns>或运算结果的新标志集</returns>
        inline  FEFlags operator|(EnumType flag) const
        {
            return  FEFlags(this->_flags | flag);
        }
        /// <summary>
        /// | 运算
        /// </summary>
        /// <param name="flag">参与或运算的标志位数据</param>
        /// <returns>或运算结果的新标志集</returns>
        inline  FEFlags operator|(DataType flag) const
        {
            return  FEFlags(this->_flags | flag);
        }
        /// <summary>
        /// | 运算
        /// </summary>
        /// <param name="other">参与或运算的另一个标志集</param>
        /// <returns>或运算结果的新标志集</returns>
        inline  FEFlags operator|(const FEFlags& other) const
        {
            return FEFlags(this->_flags | other._flags);
        }
        /// <summary>
        /// |= 运算
        /// </summary>
        /// <param name="flag">参与或运算的枚举标志</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   operator|=(EnumType flag)
        {
            this->_flags |= flag;
            return *this;
        }
        /// <summary>
        /// |= 运算
        /// </summary>
        /// <param name="flag">参与或运算的标志位数据</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   operator|=(DataType flag)
        {
            this->_flags |= flag;
            return *this;
        }
        /// <summary>
        /// |= 运算
        /// </summary>
        /// <param name="other">参与或运算的另一个标志集</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   operator|=(const FEFlags& other)
        {
            this->_flags |= other._flags;
            return *this;
        }
        /// <summary>
        /// ^ 运算
        /// </summary>
        /// <param name="flag">参与异或运算的枚举标志</param>
        /// <returns>异或运算结果的新标志集</returns>
        inline  FEFlags operator^(EnumType flag) const
        {
            return  FEFlags(this->_flags ^ flag);
        }
        /// <summary>
        /// ^ 运算
        /// </summary>
        /// <param name="flag">参与异或运算的标志位数据</param>
        /// <returns>异或运算结果的新标志集</returns>
        inline  FEFlags operator^(DataType flag) const
        {
            return FEFlags(this->_flags ^ flag);
        }
        /// <summary>
        /// ^ 运算
        /// </summary>
        /// <param name="other">参与异或运算的另一个标志集</param>
        /// <returns>异或运算结果的新标志集</returns>
        inline  FEFlags operator^(const FEFlags<EnumType, DataType>& other) const
        {
            return  FEFlags(this->_flags ^ other._flags);
        }
        /// <summary>
        /// ^ 运算
        /// </summary>
        /// <param name="flag">参与异或运算的枚举标志</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   operator^=(EnumType flag)
        {
            this->_flags ^= flag;
            return *this;
        }
        /// <summary>
        /// ^ 运算
        /// </summary>
        /// <param name="flag">参与异或运算的标志位数据</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   operator^=(DataType flag)
        {
            this->_flags ^= flag;
            return *this;
        }
        /// <summary>
        /// ^ 运算
        /// </summary>
        /// <param name="other">参与异或运算的另一个标志集</param>
        /// <returns>this 引用,支持链式调用</returns>
        inline  auto&   operator^=(const FEFlags<EnumType, DataType>& other)
        {
            this->_flags ^= other._flags;
            return *this;
        }
        /// <summary>
        /// == 运算
        /// </summary>
        /// <param name="flag">参与比较的枚举标志</param>
        /// <returns>true 表示标志位数据与该标志相等</returns>
        inline  bool    operator==(EnumType flag) const
        {
            return this->_flags == (DataType)(flag);
        }
        /// <summary>
        /// == 运算
        /// </summary>
        /// <param name="flag">参与比较的标志位数据</param>
        /// <returns>true 表示标志位数据相等</returns>
        inline  bool    operator==(DataType flag) const
        {
            return this->_flags == flag;
        }
        /// <summary>
        ///  == 运算
        /// </summary>
        /// <param name="other">参与比较的另一个标志集</param>
        /// <returns>true 表示两个标志集完全相同</returns>
        inline  bool    operator==(const FEFlags<EnumType, DataType>& other) const
        {
            return this->_flags == other._flags;
        }
        /// <summary>
        /// != 运算
        /// </summary>
        /// <param name="flag">参与比较的枚举标志</param>
        /// <returns>true 表示标志位数据与该标志不相等</returns>
        inline  bool    operator!=(EnumType flag) const
        {
            return this->_flags != (DataType)(flag);
        }
        /// <summary>
        /// != 运算
        /// </summary>
        /// <param name="flag">参与比较的标志位数据</param>
        /// <returns>true 表示标志位数据不相等</returns>
        inline  bool    operator!=(DataType flag) const
        {
            return this->_flags != flag;
        }
        /// <summary>
        /// != 运算
        /// </summary>
        /// <param name="other">参与比较的另一个标志集</param>
        /// <returns>true 表示两个标志集不完全相同</returns>
        inline  bool    operator!=(const FEFlags& other) const
        {
            return this->_flags != other._flags;
        }
    };
}

