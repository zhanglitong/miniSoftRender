#pragma     once
#include    <stdarg.h>
#include    <stdio.h>
#include    <stdlib.h>
#include    <stdint.h>
#include    <assert.h>
#include    <functional>
#include    <filesystem>
#include    <sstream>
#include    <string>

#include    "FEDefine.h"
#include    "FEDateTime.hpp"
#include    "FEMutex.hpp"
#include    "FEObject.h"

namespace   FE
{
    /// <summary>
    /// FELog log;
    /// log.open("xxx.xml");
    /// log.error("error message,code: %d",100) == log.write("error", "message,code: 100");
    /// log.write("error", "message data");
    /// ...
    /// log.close();
    /// </summary>
    class   FELog :public FEObject
    {
    public:
        using   uint    =   uint32_t;
        /// <summary>
        /// 输出格式定义
        /// </summary>
        static  constexpr   const char* LOG_FORMAT      =   "[%-10s],[%-8s],[%-24s],log=%s\n";
        /// <summary>
        /// 默认的模块名称定义
        /// </summary>
        static  constexpr   const char* DEF_MODULE_NAME =   "default";
    public:
        /// <summary>
        /// 写日志之前回调通知
        /// 第一个参数: 模块，可能为nullptr
        /// 第二个参数: 类型
        /// 第三个参数: 日志内容
        /// 第四个参数: 时间
        /// </summary>
        using   NotifyEvent =   std::function<void(const char*,const char* ,const char*,const FEDateTime&  )>;
    public:
        /// <summary>
        /// 日志级别:数值越大越严重,输出控制位按级别位过滤
        /// </summary>
        enum    LEVEL :uint32_t
        {
            /// 适合开发用，用来记录函数调用的事件
            LEVEL_DEBUG     =   0,
            /// 事件，例如鼠标，键盘，用户的动作
            LEVEL_EVENT     =   1,
            /// 通知日志，记录一些系统发生的事情
            LEVEL_INFOR     =   2,
            /// 警告信息
            LEVEL_WARNING   =   3,
            /// 错误信息
            LEVEL_ERROR     =   4,
            /// 异常信息
            LEVEL_EXCEPTION =   5,
            /// 最大支持级别
            LEVEL_MAX       =   6,
        };
        /// <summary>
        /// 日志输出控制位:第 n 位对应 LEVEL n,决定该级别是否写入日志文件或控制台
        /// </summary>
        enum    LevelBit : uint32_t
        {
            /// <summary>
            /// 默认写日志控制位
            /// </summary>
            LOG_Bits    =     (1 << LEVEL_EVENT)
                            | (1 << LEVEL_INFOR)
                            | (1 << LEVEL_WARNING)
                            | (1 << LEVEL_ERROR)
                            | (1 << LEVEL_EXCEPTION),
            /// <summary>
            /// 调试输出控制位
            /// </summary>
            DBG_Bits    =     (1 << LEVEL_DEBUG)
                            | (1 << LEVEL_EVENT)
                            | (1 << LEVEL_INFOR)
                            | (1 << LEVEL_WARNING)
                            | (1 << LEVEL_ERROR)
                            | (1 << LEVEL_EXCEPTION),
        };
        /// <summary>
        /// 获取日志级别的文本名称,写入日志的 type 字段
        /// </summary>
        /// <param name="level">日志级别</param>
        /// <returns>级别名称,未知级别回退为 "infor"</returns>
        static  auto    nameOfEnum(LEVEL level)
        {
            switch (level)
            {
            case FELog::LEVEL_DEBUG:        return  "debug";
            case FELog::LEVEL_EVENT:        return  "event";
            case FELog::LEVEL_INFOR:        return  "infor";
            case FELog::LEVEL_WARNING:      return  "warning";
            case FELog::LEVEL_ERROR:        return  "error";
            case FELog::LEVEL_EXCEPTION:    return  "exception";
            default:                        return  "infor";
            }
        }
        /// <summary>
        /// 由文本名称反查日志级别(不区分大小写)
        /// </summary>
        /// <param name="name">级别名称,如 "error"</param>
        /// <returns>匹配的日志级别,无法识别时回退为 LEVEL_INFOR</returns>
        static  auto    enumFromName(const char* name)
        {
            if (_stricmp(nameOfEnum(LEVEL_DEBUG),name) == 0)
                return  LEVEL_DEBUG;
            else if (_stricmp(nameOfEnum(LEVEL_EVENT),name) == 0)
                return  LEVEL_EVENT;
            else if (_stricmp(nameOfEnum(LEVEL_INFOR),name) == 0)
                return  LEVEL_INFOR;
            else if (_stricmp(nameOfEnum(LEVEL_WARNING),name) == 0)
                return  LEVEL_WARNING;
            else if (_stricmp(nameOfEnum(LEVEL_ERROR),name) == 0)
                return  LEVEL_ERROR;
            else if (_stricmp(nameOfEnum(LEVEL_EXCEPTION),name) == 0)
                return  LEVEL_EXCEPTION;
            else
                return  LEVEL_INFOR;
        }

        /// <summary>
        /// 日志流代理类,支持 << 操作符链式输出,析构时一次性写入
        /// </summary>
        class   LogStream
        {
        public:
            /// <summary>
            /// 构造流代理,析构时自动 flush 写入
            /// </summary>
            /// <param name="log">所属日志对象</param>
            /// <param name="module">模块名,nullptr 时使用 DEF_MODULE_NAME</param>
            /// <param name="lev">日志级别</param>
            /// <param name="logBits">日志文件输出控制位</param>
            /// <param name="dbgBits">控制台输出控制位</param>
            LogStream(FELog& log,const char* module,LEVEL lev,uint logBits,uint dbgBits)
                :_log(log)
                ,_module(module ? module : DEF_MODULE_NAME)
                ,_level(lev)
                ,_logBits(logBits)
                ,_dbgBits(dbgBits)
                /// 级别判定只做一次:文件位或控制台位任一启用即输出,
                /// 与 write() 的过滤逻辑保持一致
                ,_active(getOption(logBits,lev) || getOption(dbgBits,lev))
            {
            }
            /// <summary>
            /// 禁止拷贝构造,流对象独占缓冲
            /// </summary>
            LogStream(const LogStream&) = delete;
            /// <summary>
            /// 禁止拷贝赋值
            /// </summary>
            LogStream&  operator=(const LogStream&) = delete;
            /// <summary>
            /// 移动构造,接管临时流对象的缓冲
            /// </summary>
            LogStream(LogStream&&) noexcept = default;
            /// <summary>
            /// 移动赋值
            /// </summary>
            LogStream&  operator=(LogStream&&) noexcept = default;
            /// <summary>
            /// 析构时 flush,把缓冲内容写入日志
            /// </summary>
            ~LogStream()
            {
                flush();
            }
            /// <summary>
            /// 手动刷新,立即写入当前缓冲内容,并清空
            /// </summary>
            void    flush()
            {
                /// 级别未启用:整条流空转,不产生任何格式化与写入
                if (!_active)
                    return;
                auto    str =   _ss.str();
                _ss.str("");
                /// 去除尾部换行,避免与 LOG_FORMAT 自带换行重复
                while (!str.empty() && (str.back() == '\n' || str.back() == '\r'))
                    str.pop_back();
                if (!str.empty())
                    _log.write(_module.c_str(),_level,_logBits,_dbgBits,"%s",str.c_str());
            }
            /// <summary>
            /// 当前级别是否启用输出
            /// </summary>
            /// <returns>true:会写入;false:整条流空转</returns>
            inline  bool    enabled() const
            {
                return  _active;
            }
            /// <summary>
            /// 通用 << 操作符,支持所有可流式输出类型
            /// </summary>
            /// <typeparam name="T">可被 std::ostream 输出的值类型</typeparam>
            /// <param name="val">待输出的值</param>
            /// <returns>自身引用,支持链式输出</returns>
            template<typename T>
            LogStream&  operator<<(const T& val)
            {
                if (_active)
                    _ss << val;
                return  *this;
            }
            /// <summary>
            /// 支持 ostream 流操纵符(如 std::endl,std::flush)
            /// </summary>
            /// <param name="manip">流操纵符函数指针</param>
            /// <returns>自身引用,支持链式输出</returns>
            LogStream&  operator<<(std::ostream& (*manip)(std::ostream&))
            {
                if (_active)
                    manip(_ss);
                return  *this;
            }
            /// <summary>
            /// 支持 ios_base 流操纵符(如 std::hex,std::dec,std::setprecision)
            /// </summary>
            /// <param name="manip">ios_base 操纵符函数指针</param>
            /// <returns>自身引用,支持链式输出</returns>
            LogStream&  operator<<(std::ios_base& (*manip)(std::ios_base&))
            {
                if (_active)
                    manip(_ss);
                return  *this;
            }
        private:
            /// <summary>
            /// 所属日志对象
            /// </summary>
            FELog&              _log;
            /// <summary>
            /// 模块名(拷贝自构造参数)
            /// </summary>
            std::string         _module;
            /// <summary>
            /// 本条日志的级别
            /// </summary>
            LEVEL               _level;
            /// <summary>
            /// 日志文件输出控制位
            /// </summary>
            uint                _logBits;
            /// <summary>
            /// 控制台输出控制位
            /// </summary>
            uint                _dbgBits;
            /// <summary>
            /// 行内缓冲,flush 时一次性取出写入
            /// </summary>
            std::ostringstream  _ss;
            /// <summary>
            /// 当前级别是否启用输出:未启用时所有 << 直接空转,不格式化也不分配
            /// </summary>
            bool                _active =   false;
        };

        /// <summary>
        /// 模块代理:为某个模块(如 "server")绑定独立的输出控制位,
        /// 提供 debug/infor/error 等按级别写日志的接口
        /// </summary>
        class   Module
        {
        public:
            /// <summary>
            /// 所属日志对象
            /// </summary>
            FELog&          _log;
            /// <summary>
            /// 模块名(最长 63 字符)
            /// </summary>
            char            _name[64];
            /// <summary>
            /// 控制哪些数据被写入到日志文件中,默认继承 FELog 的当前配置
            /// </summary>
            uint            _logBits;
            /// <summary>
            /// 控制哪些会输出到控制台,默认继承 FELog 的当前配置
            /// </summary>
            uint            _dbgBits;
        public:
            /// <summary>
            /// 构造模块代理,输出控制位默认继承 FELog 当前配置
            /// </summary>
            /// <param name="log">所属日志对象</param>
            /// <param name="name">模块名,nullptr 时使用 "user"</param>
            Module(FELog& log,const char* name)
                :_log(log)
                ,_logBits(log.logBits())
                ,_dbgBits(log.debugBits())
            {
                if (name)
                    strncpy_s(_name,name,sizeof(_name) - 1);
                else
                    strncpy_s(_name,"user",sizeof(_name) - 1);
            }
            /// <summary>
            /// 设置本模块的控制台输出控制位
            /// </summary>
            /// <param name="bits">控制位,第 n 位对应 LEVEL n</param>
            /// <returns>自身引用,支持链式调用</returns>
            inline  auto&   setDebugBits(uint bits)
            {
                _dbgBits    =   bits;
                return  *this;
            }
            /// <summary>
            /// 设置本模块的日志文件输出控制位
            /// </summary>
            /// <param name="bits">控制位,第 n 位对应 LEVEL n</param>
            /// <returns>自身引用,支持链式调用</returns>
            inline  auto&   setLogBits(uint bits)
            {
                _logBits    =   bits;
                return  *this;
            }
            /// <summary>
            /// 调试日志,适合开发期记录函数调用等细节
            /// </summary>
            /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
            /// <param name="format">格式化字符串</param>
            /// <param name="args">可变格式化参数</param>
            /// <returns>自身引用,支持链式调用</returns>
            template<typename... Args>
            inline  auto&   debug(const char*  format,Args&&... args)
            {
                return  log(LEVEL_DEBUG,format,std::forward<Args>(args)...);
            }
            /// <summary>
            /// 事件日志,记录鼠标/键盘等用户动作
            /// </summary>
            /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
            /// <param name="format">格式化字符串</param>
            /// <param name="args">可变格式化参数</param>
            /// <returns>自身引用,支持链式调用</returns>
            template<typename... Args>
            inline  auto&   event(const char*  format,Args&&... args)
            {
                return  log(LEVEL_EVENT,format,std::forward<Args>(args)...);
            }
            /// <summary>
            /// 写信息输出,一些重要的信息
            /// </summary>
            /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
            /// <param name="format">格式化字符串</param>
            /// <param name="args">可变格式化参数</param>
            /// <returns>自身引用,支持链式调用</returns>
            template<typename... Args>
            inline  auto&   infor(const char*  format,Args&&... args)
            {
                return  log(LEVEL_INFOR,format,std::forward<Args>(args)...);
            }
            /// <summary>
            /// 写警告信息
            /// </summary>
            /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
            /// <param name="format">格式化字符串</param>
            /// <param name="args">可变格式化参数</param>
            /// <returns>自身引用,支持链式调用</returns>
            template<typename... Args>
            inline  auto&   warning(const char*  format,Args&&... args)
            {
                return  log(LEVEL_WARNING,format,std::forward<Args>(args)...);
            }
            /// <summary>
            /// 写错误信息
            /// </summary>
            /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
            /// <param name="format">格式化字符串</param>
            /// <param name="args">可变格式化参数</param>
            /// <returns>自身引用,支持链式调用</returns>
            template<typename... Args>
            inline  auto&   error(const char*  format,Args&&... args)
            {
                return  log(LEVEL_ERROR,format,std::forward<Args>(args)...);
            }
            /// <summary>
            /// 写异常日志
            /// </summary>
            /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
            /// <param name="format">格式化字符串</param>
            /// <param name="args">可变格式化参数</param>
            /// <returns>自身引用,支持链式调用</returns>
            template<typename... Args>
            inline  auto&   exception(const char*  format,Args&&... args)
            {
                return  log(LEVEL_EXCEPTION,format,std::forward<Args>(args)...);
            }
            /// <summary>
            /// 写异常日志(exception 的简写)
            /// </summary>
            /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
            /// <param name="format">格式化字符串</param>
            /// <param name="args">可变格式化参数</param>
            /// <returns>自身引用,支持链式调用</returns>
            template<typename... Args>
            inline  auto&   exc(const char*  format,Args&&... args)
            {
                return  log(LEVEL_EXCEPTION,format,std::forward<Args>(args)...);
            }
            /// <summary>
            /// 通用接口,可以自定义日志级别并格式化输出
            /// </summary>
            /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
            /// <param name="lev">日志级别</param>
            /// <param name="format">格式化字符串</param>
            /// <param name="args">可变格式化参数</param>
            /// <returns>自身引用,支持链式调用</returns>
            template<typename... Args>
            inline  auto&   log(LEVEL lev,const char*  format,Args&&... args)
            {
                _log.write(_name,lev,_logBits,_dbgBits,format, std::forward<Args>(args)...);
                return   *this;
            }
            /// <summary>
            /// 流风格写日志,指定级别
            /// </summary>
            /// <param name="lev">日志级别</param>
            /// <returns>LogStream 代理对象,析构时自动写入</returns>
            LogStream   operator<<(LEVEL lev)
            {
                return  LogStream(_log,_name,lev,_logBits,_dbgBits);
            }
            /// <summary>
            /// 流风格写日志,默认 LEVEL_INFOR
            /// </summary>
            /// <typeparam name="T">可被 std::ostream 输出的值类型</typeparam>
            /// <param name="val">首个待输出的值</param>
            /// <returns>LogStream 代理对象,析构时自动写入</returns>
            template<typename T>
            LogStream   operator<<(const T& val)
            {
                LogStream  ls(_log,_name,LEVEL_INFOR,_logBits,_dbgBits);
                ls << val;
                return  ls;
            }
        };
    protected:
        /// <summary>
        /// 通知，应用层可以截获日志事件
        /// 典型应用场景，在界面上输出日志
        /// </summary>
        NotifyEvent     _notify;
        /// <summary>
        /// 用来实时输出到调试器窗口中
        /// </summary>
        NotifyEvent     _notifyDebug;
        /// <summary>
        /// 控制哪些数据被写入到日志文件中
        /// </summary>
        uint            _logBits    =   LOG_Bits;
        /// <summary>
        /// 控制哪些会输出到控制台
        /// </summary>
        uint            _dbgBits    =   DBG_Bits;
        /// <summary>
        /// 保护写日志文件的互斥量,保证多线程写入不交错
        /// </summary>
        FEMutex         _mutex;
        /// <summary>
        /// 日志文件句柄,nullptr 表示未打开
        /// </summary>
        FILE*           _file       =   nullptr;
    public:
        /// <summary>
        /// 构造日志对象,传入文件名时立即打开日志文件
        /// </summary>
        /// <param name="ctx">引擎上下文</param>
        /// <param name="fileName">日志文件路径,nullptr 表示暂不打开</param>
        FELog(FEContext& ctx,const char* fileName = nullptr)
            :FEObject(ctx)
        {
            if (fileName)
            {
                open(fileName);
            }
            /// 第一个参数: 模块，可能为nullptr
            /// 第二个参数: 类型
            /// 第三个参数: 日志内容
            /// 第四个参数: 时间
            _notify     =   [](const char* moduleName,const char* type ,const char* log,const FEDateTime&)
            {
                UNUSED(moduleName);
                UNUSED(type);
                UNUSED(log);
            };
            /// 默认关联打印到控制台
            _notifyDebug=   [](const char* moduleName,const char* type ,const char* log,const FEDateTime& dateTime)
            {
                UNUSED(moduleName, type, log, dateTime);
#if 0
                char    szTime[128] =   {0};
                dateTime.toDateTimeString(szTime);
                printf( LOG_FORMAT
                    , moduleName ? moduleName : DEF_MODULE_NAME
                    , type
                    , szTime
                    , log);
#endif
            };
        }
        /// <summary>
        /// 析构日志对象(文件句柄需由调用方先行 close)
        /// </summary>
        virtual ~FELog()
        {}
        /// <summary>
        /// 设置调试数据输出控制位,控制数据是否输出到控制台
        /// log().setDebugBits(1<<LEVEL_DEBUG).debug("输出debug信息);
        /// </summary>
        /// <param name="bits">控制位,第 n 位对应 LEVEL n</param>
        /// <returns>自身引用,支持链式调用</returns>
        inline  auto&   setDebugBits(uint bits)
        {
            _dbgBits    =   bits;
            return  *this;
        }
        /// <summary>
        /// 获取调试输出控制位
        /// </summary>
        /// <returns>当前控制台输出控制位</returns>
        inline  uint    debugBits() const
        {
            return  _dbgBits;
        }
        /// <summary>
        /// 设置日志输出控制位,控制输出是否写入日志文件
        /// </summary>
        /// <param name="bits">控制位,第 n 位对应 LEVEL n</param>
        /// <returns>自身引用,支持链式调用</returns>
        inline  auto&   setLogBits(uint bits)
        {
            _logBits    =   bits;
            return  *this;
        }
        /// <summary>
        /// 获取日志控制位
        /// </summary>
        /// <returns>当前日志文件输出控制位</returns>
        inline  uint    logBits() const
        {
            return  _logBits;
        }
        /// <summary>
        /// 获取模块,增加日志字段.
        /// 使用方式  log().module("server").infor("start server %s",ipaddr.c_str());
        /// </summary>
        /// <param name="name">模块名,默认为 "default"</param>
        /// <returns>模块代理对象,可继续按级别写日志</returns>
        inline  Module  module(const char* name = "default")
        {
            return  Module(*this,name);
        }
        /// <summary>
        /// 返回值写日志通知回调函数
        /// 例如用来实时显示日志信息到界面上
        /// </summary>
        /// <returns>日志回调事件</returns>
        inline  auto&   notify()
        {
            return  _notify;
        }
        /// <summary>
        /// 返回值写日志通知回调函数(只读)
        /// 例如用来实时显示日志信息到界面上
        /// </summary>
        /// <returns>日志回调事件</returns>
        const   auto&   notify() const
        {
            return      _notify;
        }
        /// <summary>
        /// 用来输出到调试器
        /// </summary>
        /// <returns>调试输出回调事件</returns>
        inline  auto&   notifyDebug()
        {
            return  _notifyDebug;
        }
        /// <summary>
        /// 用来输出到调试器(只读)
        /// </summary>
        /// <returns>调试输出回调事件</returns>
        const   auto&   notifyDebug() const
        {
            return      _notifyDebug;
        }
        /// <summary>
        /// 控制日志的写到文件中的级别,如果是true输出，否则不输出，即使调用了函数也不做任何动作
        /// </summary>
        /// <param name="lev">级别</param>
        /// <param name="openFlag">是否打开</param>
        inline  auto&   setOption(LEVEL lev,bool openFlag)
        {
            if (openFlag)
                _logBits    |=  1<<(uint32_t)lev;
            else
                _logBits    &=  ~(1<<(uint32_t)lev);
            return  *this;
        }
        /// <summary>
        /// 查询指定级别日志是否可以输出,true 输出,false 不输出
        /// </summary>
        /// <param name="lev">日志级别</param>
        /// <returns>true 表示该级别启用</returns>
        inline  bool    getOption(LEVEL lev) const
        {
            return  (_logBits  & (1<<(uint32_t)lev)) ? true : false;
        }
        /// <summary>
        /// 静态查询接口:在给定控制位中判断指定级别是否启用
        /// </summary>
        /// <param name="bits">输出控制位</param>
        /// <param name="lev">日志级别</param>
        /// <returns>true 表示该级别启用</returns>
        static  bool    getOption(uint bits,LEVEL lev)
        {
            return  (bits  & (1<<(uint32_t)lev)) ? true : false;
        }
        /// <summary>
        /// 启用指定级别的日志(写日志)
        /// </summary>
        /// <param name="lev">日志级别</param>
        inline  auto&   enable(LEVEL lev)
        {
            return  setOption(lev,true);
        }
        /// <summary>
        /// 禁用指定级别的日志(不写日志)
        /// </summary>
        /// <param name="lev">日志级别</param>
        inline  auto&   disable(LEVEL lev)
        {
            return  setOption(lev,false);
        }
        /// <summary>
        /// 指定级别的日志是否启用(查询接口)
        /// </summary>
        /// <param name="lev">日志级别</param>
        /// <returns>true,启用 false 未启用</returns>
        inline  bool    isEnable(LEVEL lev) const
        {
            return  getOption(lev);
        }

        /// <summary>
        /// 调试日志,适合开发期记录函数调用等细节
        /// </summary>
        /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
        /// <param name="format">格式化字符串</param>
        /// <param name="args">可变格式化参数</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<typename... Args>
        inline  FELog&  debug(const char*  format,Args&&... args)
        {
            return  log(LEVEL_DEBUG,format,std::forward<Args>(args)...);
        }
        /// <summary>
        /// 事件日志,记录鼠标/键盘等用户动作
        /// </summary>
        /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
        /// <param name="format">格式化字符串</param>
        /// <param name="args">可变格式化参数</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<typename... Args>
        inline  FELog&  event(const char*  format,Args&&... args)
        {
            return  log(LEVEL_EVENT,format,std::forward<Args>(args)...);
        }
        /// <summary>
        /// 写信息输出,一些重要的信息
        /// </summary>
        /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
        /// <param name="format">格式化字符串</param>
        /// <param name="args">可变格式化参数</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<typename... Args>
        inline  FELog&  infor(const char*  format,Args&&... args)
        {
            return  log(LEVEL_INFOR,format,std::forward<Args>(args)...);
        }
        /// <summary>
        /// 写警告信息
        /// </summary>
        /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
        /// <param name="format">格式化字符串</param>
        /// <param name="args">可变格式化参数</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<typename... Args>
        inline  FELog&  warning(const char*  format,Args&&... args)
        {
            return  log(LEVEL_WARNING,format,std::forward<Args>(args)...);
        }
        /// <summary>
        /// 写错误信息
        /// </summary>
        /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
        /// <param name="format">格式化字符串</param>
        /// <param name="args">可变格式化参数</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<typename... Args>
        inline  FELog&  error(const char*  format,Args&&... args)
        {
            return  log(LEVEL_ERROR,format,std::forward<Args>(args)...);
        }
        /// <summary>
        /// 写异常日志
        /// </summary>
        /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
        /// <param name="format">格式化字符串</param>
        /// <param name="args">可变格式化参数</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<typename... Args>
        inline  FELog&  exception(const char*  format,Args&&... args)
        {
            return  log(LEVEL_EXCEPTION,format,std::forward<Args>(args)...);
        }
        /// <summary>
        /// 写异常日志(exception 的简写)
        /// </summary>
        /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
        /// <param name="format">格式化字符串</param>
        /// <param name="args">可变格式化参数</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<typename... Args>
        inline  FELog&  exc(const char*  format,Args&&... args)
        {
            return  log(LEVEL_EXCEPTION,format,std::forward<Args>(args)...);
        }
        /// <summary>
        /// 通用接口,可以自定义日志级别并格式化输出
        /// </summary>
        /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
        /// <param name="lev">日志级别</param>
        /// <param name="format">格式化字符串</param>
        /// <param name="args">可变格式化参数</param>
        /// <returns>自身引用,支持链式调用</returns>
        template<typename... Args>
        inline  FELog&  log(LEVEL lev,const char*  format,Args&&... args)
        {
            write(DEF_MODULE_NAME,lev,_logBits,_dbgBits, format,std::forward<Args>(args)...);
            return   *this;
        }
        /// <summary>
        /// 流风格写日志,指定级别
        /// </summary>
        /// <param name="lev">日志级别</param>
        /// <returns>LogStream 代理对象,析构时自动写入</returns>
        LogStream   operator<<(LEVEL lev)
        {
            return  LogStream(*this,DEF_MODULE_NAME,lev,_logBits,_dbgBits);
        }
        /// <summary>
        /// 取流式日志代理(LG_* 宏入口):构造时按级别判定是否启用,
        /// 未启用时后续所有 << 空转,不做格式化也不分配
        /// </summary>
        /// <param name="lev">日志级别</param>
        /// <returns>LogStream 代理对象,析构时自动写入</returns>
        LogStream   stream(LEVEL lev)
        {
            return  LogStream(*this,DEF_MODULE_NAME,lev,_logBits,_dbgBits);
        }
        /// <summary>
        /// 流风格写日志,默认 LEVEL_INFOR
        /// </summary>
        /// <typeparam name="T">可被 std::ostream 输出的值类型</typeparam>
        /// <param name="val">首个待输出的值</param>
        /// <returns>LogStream 代理对象,析构时自动写入</returns>
        template<typename T>
        LogStream   operator<<(const T& val)
        {
            LogStream  ls(*this,DEF_MODULE_NAME,LEVEL_INFOR,_logBits,_dbgBits);
            ls << val;
            return  ls;
        }
    public:
        /// <summary>
        /// 打开日志文件: d:/data/log.txt"
        /// </summary>
        /// <param name="fileName">日志文件路径,以文本写模式打开</param>
        /// <returns>是否打开成功</returns>
        virtual bool    open(const char* fileName)
        {
            FEMutex::ScopeLock  lk(_mutex);
            if (_file)
            {
                fclose(_file);
            }
            _file   =   fopen(fileName,"wt");
            return  _file != nullptr;
        }
        /// <summary>
        /// 日志系统状态是否是打开
        /// </summary>
        /// <returns>true:false</returns>
        virtual bool    isOpen() const
        {
            return  _file != nullptr;
        }
        /// <summary>
        /// 关闭日志
        /// </summary>
        virtual void    close()
        {
            FEMutex::ScopeLock  lk(_mutex);
            if (_file)
            {
                fclose(_file);
                _file   =   nullptr;
            }
        }
        /// <summary>
        /// 自定义写日志信息,不受LEVEL控制
        /// </summary>
        /// <param name="module">例如 "player","plugin.format.vue",每一个动态库可以定义成一个模块 </param>
        /// <param name="type">例如,debug,event,infor,warning,error,exception,也可以是任意字符串</param>
        /// <param name="data">数据</param>
        /// <returns>返回写入状态</returns>
        virtual bool    write(const char* module,const char* type,const char* data)
        {
            FEMutex::ScopeLock lk(_mutex);
            FEDateTime    dt;
            if (!isOpen())
                return  false;
            char    szTime[128] =   {0};
            dt.toDateTimeString(szTime);
            auto    result  =   fprintf(_file, LOG_FORMAT,module ? module : DEF_MODULE_NAME, type, szTime, data);
            fflush(_file);
            return  result >= 0;
        }
    protected:
        /// <summary>
        /// 按级别格式化并写入日志,同时触发通知回调
        /// </summary>
        /// <typeparam name="Args">可变参数,按 format 占位符依次填充</typeparam>
        /// <param name="module">模块名,例如 "player","plugin.format.vue"</param>
        /// <param name="level">日志级别</param>
        /// <param name="logBits">日志文件输出控制位</param>
        /// <param name="dbgBits">控制台输出控制位</param>
        /// <param name="format">格式化字符串</param>
        /// <param name="args">可变格式化参数</param>
        /// <returns>是否写入成功</returns>
        template<class ...Args>
        inline  bool    write(const char* module,LEVEL level,uint logBits,uint dbgBits,const char*  format,Args&& ... args)
        {
            auto        type    =   nameOfEnum(level);
            /// 直接向栈缓冲格式化一次,普通长度消息无堆分配,也无需先测长度
            char        szTemp[1024];
            auto        len     =   std::snprintf(szTemp,sizeof(szTemp),format,std::forward<Args>(args)...);
            if (len < 0)
                return  false;
            /// 仅当超过栈缓冲的罕见长消息时才回退到堆分配并二次格式化
            std::string data;
            const char* text    =   szTemp;
            if (len >= (int)sizeof(szTemp))
            {
                data.assign(len + 1,'\0');
                std::snprintf(&data[0],data.size(),format,std::forward<Args>(args)...);
                data.resize(len);
                text    =   data.c_str();
            }
            FEDateTime  dt;
            if (_notify)
                _notify(module,type,text,dt);
            if (_notifyDebug && getOption(dbgBits,level))
                _notifyDebug(module,type,text,dt);
            if (level < LEVEL_MAX && !getOption(logBits,level))
                return  false;
            return  write(module,level < LEVEL_MAX ? type : "user",text);
        }
    };

    using   LogPtr      =   SharedPtr<FELog>;
    using   LogStream   =   FELog::LogStream;
}

