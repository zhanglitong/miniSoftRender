#pragma     once

#include    <cstddef>
#include    <cstdint>
#include    <cmath>

namespace   FE
{
    /// <summary>
    /// 32bit 单精度浮点的轻量包装:内部仅持有一个 float,
    /// 用于顶点属性/类型系统中统一以"标量类型"身份参与sizeof与模板分派
    /// </summary>
    struct  float32
    {
        /// <summary>
        /// 用 float 构造
        /// </summary>
        /// <param name="val">初始浮点值</param>
        float32(float val = 0)
            :_data(val)
        {}
        /// <summary>
        /// 用任意可转换为 float 的类型构造
        /// </summary>
        /// <typeparam name="T">源数值类型</typeparam>
        /// <param name="val">源数值,隐式转换为 float</param>
        template<class T>
        float32(T val)
        {
            _data   =   float(val);
        }

        /// <summary>
        /// 隐式转换为 float
        /// </summary>
        /// <returns>内部持有的单精度浮点值</returns>
        operator    float() const
        {
            return  _data;
        }
    public:
        /// <summary>
        /// 内部的 32bit 浮点值
        /// </summary>
        float   _data;
    };
}

