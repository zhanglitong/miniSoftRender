#pragma     once

#include    "FEDefine.h"

namespace   FE
{
    /// <summary>
    /// 系统资源采样:平台相关实现全部封装在 .cpp
    /// (Windows GetSystemTimes/GlobalMemoryStatusEx、Linux·Android /proc、
    ///  macOS host_statistics),头文件不引入任何平台头文件,
    /// 业务层(如场景信息面板)无需条件编译
    /// </summary>
    class   FE_API  FESystemInfo
    {
    public:
        /// <summary>
        /// CPU 使用率 0~100。内部保存上次累计值计算增量:
        /// 首次调用只建立基准并返回 -1(界面显示 "--");
        /// 返回 -1 同时表示当前平台不支持
        /// </summary>
        static  float   cpuUsage();
        /// <summary>
        /// 物理内存使用率 0~100;返回 -1 表示当前平台不支持
        /// </summary>
        static  float   memoryUsage();
    };
}
