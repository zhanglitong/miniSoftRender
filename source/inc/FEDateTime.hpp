#pragma     once
#include    <stdio.h>
#include    <string>
#include    <chrono>

namespace   FE
{
    /// <summary>
    /// 日期时间:包装 std::chrono::system_clock 时间点,
    /// 缓存本地时间的年月日时分秒/毫秒/微秒,并提供加减偏移与格式化字符串接口
    /// </summary>
    class  FEDateTime
    {
    public:
        using   tpoint  =   std::chrono::time_point<std::chrono::system_clock>;
    public:
        /// <summary>
        /// 底层时间点,所有偏移与时间差计算都以它为准
        /// </summary>
        tpoint      _now;
        /// <summary>
        /// 年,如 2026
        /// </summary>
        int16_t     _year;
        /// <summary>
        /// 月(1-12)
        /// </summary>
        int16_t     _month;
        /// <summary>
        /// 日(1-31)
        /// </summary>
        int16_t     _day;
        /// <summary>
        /// 时(0-23)
        /// </summary>
        int16_t     _hour;
        /// <summary>
        /// 分(0-59)
        /// </summary>
        int16_t     _minutes;
        /// <summary>
        /// 秒(0-59)
        /// </summary>
        int16_t     _second;
        /// <summary>
        /// milliseconds
        /// </summary>
        int16_t     _millis;
        /// <summary>
        /// 毫秒内的微秒余数(0-999)
        /// </summary>
        int16_t     _micro;
    public:
        /// <summary>
        /// 构造:取当前系统时间并刷新缓存的日期字段
        /// </summary>
        FEDateTime()
        {
            update(true);
        }

        /// <summary>
        /// 构造:按给定年月日时分秒构造时间点并刷新缓存的日期字段
        /// </summary>
        /// <param name="year">年</param>
        /// <param name="month">月(1-12)</param>
        /// <param name="day">日(1-31)</param>
        /// <param name="h">时(0-23)</param>
        /// <param name="m">分(0-59)</param>
        /// <param name="s">秒(0-59)</param>
        FEDateTime(int year,int month,int day,int h = 0,int m = 0,int s = 0)
        {
            _now    =   makeTimePoint(year,month,day,h,m,s);
            update(false);
        }

        /// <summary>
        /// 格式化日期为 "YYYY-MM-DD"
        /// </summary>
        /// <param name="buf">输出缓冲区,至少 128 字节</param>
        /// <returns>写入的缓冲区指针(buf 本身)</returns>
        inline  char*   toDateString(char buf[128]) const
        {
            sprintf(buf
                , "%04hd-%02hd-%02hd"
                , this->_year
                , this->_month
                , this->_day);
            return  buf;
        }
        /// <summary>
        /// 格式化时间为 "HH:MM:SS.mmm"
        /// </summary>
        /// <param name="buf">输出缓冲区,至少 128 字节</param>
        /// <returns>写入的缓冲区指针(buf 本身)</returns>
        inline  char*   toTimeString(char buf[128]) const
        {
            sprintf(buf
                , "%02hd:%02hd:%02hd.%03hd"
                , this->_hour
                , this->_minutes
                , this->_second
                , this->_millis);
            return  buf;
        }
        /// <summary>
        /// 按指定格式格式化日期时间,默认 "YYYY-MM-DD HH:MM:SS.mmm"
        /// </summary>
        /// <param name="buf">输出缓冲区,至少 128 字节</param>
        /// <param name="fmt">printf 风格格式串,最多消费 7 个 short 参数</param>
        /// <returns>写入的缓冲区指针(buf 本身)</returns>
        inline  char*   toDateTimeString(char buf[128],const char* fmt = "%04hd-%02hd-%02hd %02hd:%02hd:%02hd.%03hd") const
        {
            sprintf(buf
                , fmt
                , this->_year
                , this->_month
                , this->_day
                , this->_hour
                , this->_minutes
                , this->_second
                , this->_millis);
            return  buf;
        }
        /// <summary>
        /// 增加天数量
        /// </summary>
        /// <param name="days">增加的天数,可为负</param>
        /// <returns>this,支持链式调用</returns>
        inline  auto&   plusDays(int64_t days)
        {
            _now    +=  std::chrono::hours(days * 24);
            update(false);
            return  *this;
        }
        /// <summary>
        /// 增加小时数
        /// </summary>
        /// <param name="hs">增加的小时数,可为负</param>
        /// <returns>this,支持链式调用</returns>
        inline  auto&   plusHours(int64_t hs)
        {
            _now    +=  std::chrono::hours(hs);
            update(false);
            return  *this;
        }
        /// <summary>
        /// 增加分钟数
        /// </summary>
        /// <param name="minus">增加的分钟数,可为负</param>
        /// <returns>this,支持链式调用</returns>
        inline  auto&   plusMinute(int64_t minus)
        {
            _now    +=  std::chrono::minutes(minus);
            update(false);
            return  *this;
        }
        /// <summary>
        /// 增加秒数
        /// </summary>
        /// <param name="second">增加的秒数,可为负</param>
        /// <returns>this,支持链式调用</returns>
        inline  auto&   plusSecond(int64_t second)
        {
            _now    +=  std::chrono::seconds(second);
            update(false);
            return  *this;
        }
        /// <summary>
        /// 增加毫秒数
        /// </summary>
        /// <param name="ms">增加的毫秒数,可为负</param>
        /// <returns>this,支持链式调用</returns>
        inline  auto&   plusMilliseconds(int64_t ms)
        {
            _now    +=  std::chrono::milliseconds(ms);
            update(false);
            return  *this;
        }

        /// <summary>
        /// 获取天数:由 hours() 换算,表达式为 (hs / 24 + hs % 24) ? 1 : 0,
        /// 加法先于三目求值,因此小时数非零时结果为 1,而不是向上取整的真实天数
        /// </summary>
        /// <returns>小时数非零时为 1,为零时为 0</returns>
        inline  int64_t days() const
        {
            auto    hs  =   hours() ;
            return  hs / 24 + (hs % 24 ) ? 1 : 0;
        }
        /// <summary>
        /// 获取小时，从1900-1-1开始的小时数
        /// </summary>
        /// <returns>从时钟纪元起的小时数</returns>
        inline  int64_t hours() const
        {
            auto    tms =  _now.time_since_epoch();
            return  std::chrono::duration_cast<std::chrono::hours>(tms).count();
        }
        /// <summary>
        /// 获取分钟，从1900-1-1开始的分钟数
        /// </summary>
        /// <returns>从时钟纪元起的分钟数</returns>
        inline  int64_t minutes() const
        {
            auto    tms =  _now.time_since_epoch();
            return  std::chrono::duration_cast<std::chrono::minutes>(tms).count();
        }
        /// <summary>
        /// 获取秒，从1900-1-1开始的秒数
        /// </summary>
        /// <returns>从时钟纪元起的秒数</returns>
        inline  int64_t seconds() const
        {
            auto    tms =  _now.time_since_epoch();
            return  std::chrono::duration_cast<std::chrono::seconds>(tms).count();
        }
        /// <summary>
        /// 获取毫秒，从1900-1-1开始的毫秒数
        /// </summary>
        /// <returns>从时钟纪元起的毫秒数</returns>
        inline  int64_t milliSeconds() const
        {
            auto    tms =  _now.time_since_epoch();
            return  std::chrono::duration_cast<std::chrono::milliseconds>(tms).count();
        }
        /// <summary>
        /// 获取微妙，从1900-1-1开始的微秒数
        /// </summary>
        /// <returns>从时钟纪元起的微秒数</returns>
        inline  int64_t microSeconds() const
        {
            auto    tms =  _now.time_since_epoch();
            return  std::chrono::duration_cast<std::chrono::microseconds>(tms).count();
        }
        /// <summary>
        /// 获取 纳秒，从1900-1-1开始的纳秒数
        /// </summary>
        /// <returns>从时钟纪元起的纳秒数</returns>
        inline  int64_t nanoSeconds() const
        {
            auto    tms =  _now.time_since_epoch();
            return  std::chrono::duration_cast<std::chrono::nanoseconds>(tms).count();
        }
        /// <summary>
        /// 更新时间
        /// </summary>
        /// <param name="fromNow">true 表示取当前系统时间;false 表示沿用已有时间点只刷新缓存字段</param>
        inline  void    update(bool fromNow = true)
        {
            if (fromNow)
                _now            =   std::chrono::system_clock::now();
            auto        nowLocal=  _now.time_since_epoch();

            time_t      tmNow   =   std::chrono::system_clock::to_time_t(_now);
            auto        cms     =   std::chrono::duration_cast<std::chrono::milliseconds>(nowLocal);
            auto        cmi     =   std::chrono::duration_cast<std::chrono::microseconds>(nowLocal);

            int         iMill   =   (cms.count()%1000);
            int         iMicro  =   (cmi.count()%1000);
            struct tm * ptminfo =   localtime(&tmNow);

            this->_year         =   (int16_t)ptminfo->tm_year + 1900;
            this->_month        =   (int16_t)ptminfo->tm_mon + 1;
            this->_day          =   (int16_t)ptminfo->tm_mday;

            this->_hour         =   (int16_t)ptminfo->tm_hour;
            this->_minutes      =   (int16_t)ptminfo->tm_min;
            this->_second       =   (int16_t)ptminfo->tm_sec;

            this->_millis       =   (int16_t)iMill;
            this->_micro        =   (int16_t)iMicro;

        }
        /// <summary>
        /// 构造一个时间点对象
        /// </summary>
        /// <param name="year">年,如 2026</param>
        /// <param name="month">月(1-12)</param>
        /// <param name="day">日(1-31)</param>
        /// <param name="hour">时(0-23)</param>
        /// <param name="minute">分(0-59)</param>
        /// <param name="second">秒(0-59)</param>
        /// <returns>对应的系统时间点;mktime 失败时返回纪元时间点</returns>
        static  tpoint  makeTimePoint(int year, int month, int day, int hour, int minute, int second)
        {
            std::tm time_info = {};
            time_info.tm_year   =   year - 1900;    // tm_year is year since 1900
            time_info.tm_mon    =   month - 1;      // tm_mon is month since January (0-11)
            time_info.tm_mday   =   day;
            time_info.tm_hour   =   hour;
            time_info.tm_min    =   minute;
            time_info.tm_sec    =   second;

            /// <summary>
            /// Convert to time_t and then to time_point
            /// </summary>
            std::time_t tmValue =   std::mktime(&time_info);
            if (tmValue == -1)
                return std::chrono::system_clock::from_time_t(0);
            else
                return std::chrono::system_clock::from_time_t(tmValue);
        }
        /// <summary>
        /// 获取两个时间之间的天数量:把小时差代入 (hs / 24 + hs % 24) ? 1 : 0,
        /// 加法先于三目求值,因此小时差非零时结果为 1
        /// </summary>
        /// <param name="l">左操作数时间</param>
        /// <param name="r">右操作数时间</param>
        /// <returns>小时差非零时为 1,为零时为 0</returns>
        static  int     durationDays(const FEDateTime& l,const FEDateTime& r)
        {
            auto    var     =   l._now - r._now;
            auto    hs      =   l.hours() - r.hours();
            auto    days    =   hs / 24 + (hs % 24) ? 1 : 0;
            return  int(days);
        }
        /// <summary>
        /// 获取当前时间
        /// </summary>
        /// <returns>取当前系统时间构造的日期时间对象</returns>
        static  auto    now()
        {
            return  FEDateTime();
        }
        /// <summary>
        /// 从字符串中构造时间对象
        /// </summary>
        /// <param name="str">形如 "YYYY-MM-DD HH:MM:SS.mmm" 的字符串</param>
        /// <returns>解析得到的日期时间对象</returns>
        static  auto    fromString(const char* str)
        {
            FEDateTime    dt;
            sscanf_s(str
                , "%hd-%hd-%hd %hd:%hd:%hd.%hd"
                , &dt._year
                , &dt._month
                , &dt._day
                , &dt._hour
                , &dt._minutes
                , &dt._second
                , &dt._millis);
            return  dt;
        }
    };
}
