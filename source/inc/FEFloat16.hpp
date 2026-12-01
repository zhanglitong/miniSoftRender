#pragma     once

#include    <cstddef>
#include    <cstdint>
#include    <cmath>
#include    <type_traits>

namespace   FE
{
    /// <summary>
    /// 16bit 半精度浮点(float16/half):以 uint16_t 存位模式,
    /// 与 float 之间按 IEEE754 位运算转换,常用于顶点属性与纹理数据的半精度存储
    /// </summary>
    struct   float16
    {
    public:
        /// <summary>
        /// 用 16bit 位模式直接构造(不做编码转换)
        /// </summary>
        /// <param name="val">half 的 16bit 位模式</param>
        float16(uint16_t val = 0)
        {
            _data   =   val;
        }
        /// <summary>
        /// 仅接受算术类型,避免对向量等类型误判可转换(转换语义为取整,非half编码)
        /// </summary>
        /// <typeparam name="U">算术类型(整型/浮点等)</typeparam>
        /// <param name="val">源数值,截断为 16bit 整数位模式</param>
        template<class U,std::enable_if_t<std::is_arithmetic_v<U>,int> = 0>
        float16(U val)
        {
            _data   =   uint16_t(val);
        }
        /// <summary>
        /// 用 float 构造:按 IEEE754 规则编码为 half
        /// </summary>
        /// <param name="val">源单精度浮点数</param>
        explicit float16(float val)
        {
            _data   =   float2Half(val);
        }
        /// <summary>
        /// 隐式转换为 float:把 half 位模式解码为单精度浮点
        /// </summary>
        /// <returns>解码后的单精度浮点值</returns>
        operator    float() const
        {
            return  half2Float(_data);
        }
        /// <summary>
        /// half 的 16bit 位模式存储
        /// </summary>
        uint16_t    _data;
    protected:
        /// <summary>
        /// 32bit 位模式共用体:同一 word 的 float / 有符号 / 无符号三种视图,
        /// 供 float 与 half 互转时按位操作
        /// </summary>
        union Bits
        {
            /// <summary>
            /// 单精度浮点视图
            /// </summary>
            float       f;
            /// <summary>
            /// 32bit 有符号整型视图
            /// </summary>
            int32_t     si;
            /// <summary>
            /// 32bit 无符号整型视图
            /// </summary>
            uint32_t    ui;
        };

        /// <summary>
        /// float32 尾数右移位数(23-10),float 与 half 互转时压缩/还原尾数
        /// </summary>
        static int const shift = 13;
        /// <summary>
        /// 符号位右移位数,把 float32 符号位搬到 half 符号位
        /// </summary>
        static int const shiftSign = 16;

        /// <summary>
        /// float32 正无穷的位模式
        /// </summary>
        static int32_t const infN   =   0x7F800000;         // flt32 infinity
        /// <summary>
        /// half 最大规格化数对应的 float32 位模式
        /// </summary>
        static int32_t const maxN   =   0x477FE000;         // max flt16 normal as a flt32
        /// <summary>
        /// half 最小规格化数对应的 float32 位模式
        /// </summary>
        static int32_t const minN   =   0x38800000;         // min flt16 normal as a flt32
        /// <summary>
        /// float32 符号位掩码
        /// </summary>
        static int32_t const signN  =   0x80000000;         // flt32 sign bit

        /// <summary>
        /// half 正无穷的位模式(infN 右移 shift 位)
        /// </summary>
        static int32_t const infC   =   infN >> shift;
        /// <summary>
        /// 最小 half NaN 对应的 float32 位模式
        /// </summary>
        static int32_t const nanN   =   (infC + 1) << shift;// minimum flt16 nan as a flt32
        /// <summary>
        /// half 最大规格化数的位模式(maxN 右移 shift 位)
        /// </summary>
        static int32_t const maxC   =   maxN >> shift;
        /// <summary>
        /// half 最小规格化数的位模式(minN 右移 shift 位)
        /// </summary>
        static int32_t const minC   =   minN >> shift;
        /// <summary>
        /// half 符号位掩码(signN 右移 shiftSign 位)
        /// </summary>
        static int32_t const signC  =   signN >> shiftSign; // flt16 sign bit

        /// <summary>
        /// float→half 规格化换算乘数:(1 << 23) / minN,以 float 位模式表示
        /// </summary>
        static int32_t const mulN   =   0x52000000;         // (1 << 23) / minN
        /// <summary>
        /// half→float 规格化换算乘数:minN / (1 << (23 - shift)),以 float 位模式表示
        /// </summary>
        static int32_t const mulC   =   0x33800000;         // minN / (1 << (23 - shift))

        /// <summary>
        /// half 次正规数最大值(右移后)
        /// </summary>
        static int32_t const subC   =   0x003FF;            // max flt32 subnormal down shifted
        /// <summary>
        /// half 规格化数最小值(右移后),作为次正规/规格化边界
        /// </summary>
        static int32_t const norC   =   0x00400;            // min flt32 normal down shifted

        /// <summary>
        /// 规格化指数向 inf 进位的调整量(infC - maxC - 1)
        /// </summary>
        static int32_t const maxD   =   infC - maxC - 1;
        /// <summary>
        /// 次正规数与规格化数衔接的调整量(minC - subC - 1)
        /// </summary>
        static int32_t const minD   =   minC - subC - 1;

    public:

        /// <summary>
        /// 单精度浮点编码为 16bit 半精度:处理符号、上溢为 inf/NaN、下溢为次正规与舍入
        /// </summary>
        /// <param name="val">源单精度浮点数</param>
        /// <returns>half 的 16bit 位模式</returns>
        inline static uint16_t float2Half(float val)
        {
            Bits v, s;
            v.f             =   val;
            uint32_t sign   =   v.si & signN;
            v.si    ^=  sign;
            sign    >>= shiftSign;
            s.si    =   mulN;
            s.si    =   (int32_t)(s.f * v.f);
            v.si    ^=  (s.si ^ v.si) & -(minN > v.si);
            v.si    ^=  (infN ^ v.si) & -((infN > v.si) & (v.si > maxN));
            v.si    ^=  (nanN ^ v.si) & -((nanN > v.si) & (v.si > infN));
            v.ui    >>= shift;
            v.si    ^=  ((v.si - maxD) ^ v.si) & -(v.si > maxC);
            v.si    ^=  ((v.si - minD) ^ v.si) & -(v.si > subC);
            return uint16_t(v.ui | sign);
        }

        /// <summary>
        /// 16bit 半精度解码为单精度浮点:处理符号、inf/NaN、次正规数补齐
        /// </summary>
        /// <param name="val">half 的 16bit 位模式</param>
        /// <returns>解码后的单精度浮点值</returns>
        inline static float half2Float(uint16_t val)
        {
            Bits v;
            v.ui            =   val;
            int32_t sign    =   v.si & signC;
            v.si    ^=  sign;
            sign    <<= shiftSign;
            v.si    ^=  ((v.si + minD) ^ v.si) & -(v.si > subC);
            v.si    ^=  ((v.si + maxD) ^ v.si) & -(v.si > maxC);
            Bits    s;
            s.si    =   mulC;
            s.f     *=  v.si;
            int32_t mask = -(norC > v.si);
            v.si    <<= shift;
            v.si    ^=  (s.si ^ v.si) & mask;
            v.si    |=  sign;
            return v.f;
        }
    };

}

