#pragma     once

namespace   FE
{
    /// <summary>
    /// 操作结果:封装错误码,并支持与 ErrorCode 直接比较
    /// </summary>
    class   FEResult
    {
    public:
        /// <summary>
        /// 错误码:操作结果状态
        /// </summary>
        enum    ErrorCode
        {
            /// <summary>
            /// 成功
            /// </summary>
            ER_SUCCESS,
            /// <summary>
            /// 失败
            /// </summary>
            ER_FAILED,
        };
    public:
        /// <summary>
        /// 用错误码构造结果
        /// </summary>
        /// <param name="code">错误码</param>
        FEResult(ErrorCode code)
            :_code(code)
        {}
        /// <summary>
        /// 获取错误码
        /// </summary>
        /// <returns>当前错误码</returns>
        ErrorCode   errorCode() const
        {
            return  _code;
        }
        /// <summary>
        /// 与错误码比较是否相等
        /// </summary>
        /// <param name="code">待比较的错误码</param>
        /// <returns>相等返回 true</returns>
        bool    operator ==(ErrorCode code) const
        {
            return  _code == code;
        }
        /// <summary>
        /// 与错误码比较是否不等
        /// </summary>
        /// <param name="code">待比较的错误码</param>
        /// <returns>不等返回 true</returns>
        bool    operator !=(ErrorCode code) const
        {
            return  _code != code;
        }
    protected:
        /// <summary>
        /// 当前错误码
        /// </summary>
        ErrorCode   _code;
    };
}
