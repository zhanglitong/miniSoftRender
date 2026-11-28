#pragma     once

#include    <chrono>


namespace   FE
{
    /// <summary>
    /// 高精度计时器:测量两次 update 之间的间隔。
    /// 必须用 steady_clock(单调时钟):
    ///   - system_clock 是墙钟,NTP 校时/手动改时间会跳变,deltaTime 会出现
    ///     尖峰甚至负值,帧率显示随之乱跳;
    ///   - 旧实现每次取时都构造 FEDateTime(localtime + 日历换算),每帧两次,
    ///     对只需要"间隔"的场景是多余开销。
    /// </summary>
    class FETimestamp
    {
    public:
        FETimestamp()
        {
            update();
        }
        ~FETimestamp()
        {}

        /// <summary>
        /// 记录当前时刻,作为计时起点
        /// </summary>
        inline  void    update()
        {
            _clock  =   std::chrono::steady_clock::now();
        }
        /// <summary>
        /// 返回消耗时间，单位秒
        /// </summary>
        /// <returns></returns>
        inline  double  second() const
        {
            return  std::chrono::duration<double>(std::chrono::steady_clock::now() - _clock).count();
        }
        /// <summary>
        /// 返回消耗时间，单位毫秒
        /// </summary>
        /// <returns></returns>
        inline  double  milliSec() const
        {
            return  second() * 1000.0;
        }
        /// <summary>
        /// 返回消耗时间，单位微秒
        /// </summary>
        /// <returns></returns>
        inline  double  microSec() const
        {
            return  second() * 1000000.0;
        }
        /// <summary>
        /// 返回消耗时间，单位纳秒
        /// </summary>
        /// <returns></returns>
        inline  double  nano() const
        {
            return  std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now() - _clock).count();
        }
    protected:
        std::chrono::steady_clock::time_point   _clock;
    };
}
