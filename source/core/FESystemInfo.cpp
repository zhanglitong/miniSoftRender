#include    "../inc/FESystemInfo.hpp"

#include    <algorithm>
#include    <cstdio>
#include    <cstring>

#if FE_PLATFORM == FE_PLATFORM_WIN32
    #define     WIN32_LEAN_AND_MEAN
    #include    <windows.h>
#elif FE_PLATFORM == FE_PLATFORM_LINUX || FE_PLATFORM == FE_PLATFORM_ANDROID
    #include    <cstdio>
#elif FE_PLATFORM == FE_PLATFORM_MACOS
    #include    <mach/mach.h>
    #include    <mach/mach_host.h>
    #include    <mach/host_info.h>
    #include    <mach/vm_statistics.h>
    #include    <sys/sysctl.h>
#endif

namespace   FE
{
    namespace
    {
        /// <summary>
        /// 自开机以来的累计 CPU tick(kernel 已含 idle)
        /// </summary>
        struct  CpuTimes
        {
            uint64  _idle   =   0;
            uint64  _total  =   0;
            bool    _valid  =   false;
        };

#if FE_PLATFORM == FE_PLATFORM_WIN32
        uint64  toU64(const FILETIME& ft)
        {
            return  (uint64(ft.dwHighDateTime) << 32) | uint64(ft.dwLowDateTime);
        }
        CpuTimes    readCpuTimes()
        {
            FILETIME    idle    =   {}, kernel = {}, user = {};
            CpuTimes    times;
            if (!GetSystemTimes(&idle,&kernel,&user))
                return  times;
            times._idle     =   toU64(idle);
            /// kernel 累计值已含 idle:total = kernel + user
            times._total    =   toU64(kernel) + toU64(user);
            times._valid    =   true;
            return  times;
        }
        float   readMemoryUsage()
        {
            MEMORYSTATUSEX  status  =   {};
            status.dwLength =   sizeof(status);
            if (!GlobalMemoryStatusEx(&status))
                return  -1.0f;
            return  float(status.dwMemoryLoad);
        }
#elif FE_PLATFORM == FE_PLATFORM_LINUX || FE_PLATFORM == FE_PLATFORM_ANDROID
        CpuTimes    readCpuTimes()
        {
            CpuTimes    times;
            FILE*       file    =   std::fopen("/proc/stat","r");
            if (file == nullptr)
                return  times;
            unsigned long long  user = 0,nice = 0,system = 0,idle = 0;
            unsigned long long  iowait = 0,irq = 0,softirq = 0,steal = 0;
            const   int count   =   std::fscanf(file,"cpu %llu %llu %llu %llu %llu %llu %llu %llu"
                                               ,&user,&nice,&system,&idle
                                               ,&iowait,&irq,&softirq,&steal);
            std::fclose(file);
            if (count < 4)
                return  times;
            times._idle     =   uint64(idle) + uint64(iowait);
            times._total    =   uint64(user) + uint64(nice) + uint64(system)
                              + uint64(idle) + uint64(iowait) + uint64(irq)
                              + uint64(softirq) + uint64(steal);
            times._valid    =   true;
            return  times;
        }
        float   readMemoryUsage()
        {
            FILE*   file    =   std::fopen("/proc/meminfo","r");
            if (file == nullptr)
                return  -1.0f;
            char                key[64]     =   {};
            char                unit[16]    =   {};
            unsigned long long  value       =   0;
            uint64              total       =   0;
            uint64              available   =   0;
            while (std::fscanf(file,"%63s %llu %15s",key,&value,unit) == 3)
            {
                if (std::strcmp(key,"MemTotal:") == 0)
                    total       =   uint64(value);
                else if (std::strcmp(key,"MemAvailable:") == 0)
                    available   =   uint64(value);
                if (total != 0 && available != 0)
                    break;
            }
            std::fclose(file);
            if (total == 0)
                return  -1.0f;
            return  std::clamp(100.0f * (1.0f - float(double(available) / double(total))),0.0f,100.0f);
        }
#elif FE_PLATFORM == FE_PLATFORM_MACOS
        CpuTimes    readCpuTimes()
        {
            host_cpu_load_info_data_t   info    =   {};
            mach_msg_type_number_t      count   =   HOST_CPU_LOAD_INFO_COUNT;
            CpuTimes                    times;
            if (host_statistics(mach_host_self(),HOST_CPU_LOAD_INFO,
                                reinterpret_cast<host_info_t>(&info),&count) != KERN_SUCCESS)
                return  times;
            times._idle     =   uint64(info.cpu_ticks[CPU_STATE_IDLE]);
            times._total    =   times._idle
                              + uint64(info.cpu_ticks[CPU_STATE_USER])
                              + uint64(info.cpu_ticks[CPU_STATE_SYSTEM])
                              + uint64(info.cpu_ticks[CPU_STATE_NICE]);
            times._valid    =   true;
            return  times;
        }
        float   readMemoryUsage()
        {
            /// 物理内存总量:sysctl hw.memsize;使用量:VM 统计页数差
            uint64  total   =   0;
            size_t  size    =   sizeof(total);
            if (sysctlbyname("hw.memsize",&total,&size,nullptr,0) != 0 || total == 0)
                return  -1.0f;
            vm_statistics64_data_t      vm      =   {};
            mach_msg_type_number_t      count   =   HOST_VM_INFO64_COUNT;
            if (host_statistics64(mach_host_self(),HOST_VM_INFO64,
                                  reinterpret_cast<host_info64_t>(&vm),&count) != KERN_SUCCESS)
                return  -1.0f;
            vm_size_t   pageSize    =   0;
            host_page_size(mach_host_self(),&pageSize);
            const   uint64  used    =   uint64(vm.active_count + vm.wire_count + vm.compressor_page_count)
                                      * uint64(pageSize);
            return  std::clamp(100.0f * float(double(used) / double(total)),0.0f,100.0f);
        }
#else
        CpuTimes    readCpuTimes()
        {
            return  CpuTimes();
        }
        float   readMemoryUsage()
        {
            return  -1.0f;
        }
#endif
    }

    float   FESystemInfo::cpuUsage()
    {
        /// 采样状态保存在实现内部:业务层无状态,跨平台差异不泄漏
        static  CpuTimes    prev;
        static  bool        hasPrev =   false;

        const   CpuTimes    cur =   readCpuTimes();
        if (!cur._valid)
            return  -1.0f;
        if (!hasPrev)
        {
            prev    =   cur;
            hasPrev =   true;
            /// 首次只建立基准,没有可比较的增量
            return  -1.0f;
        }
        const   uint64  dIdle   =   cur._idle - prev._idle;
        const   uint64  dTotal  =   cur._total - prev._total;
        prev    =   cur;
        if (dTotal == 0 || dIdle > dTotal)
            return  0.0f;
        return  std::clamp(100.0f * float(double(dTotal - dIdle) / double(dTotal)),0.0f,100.0f);
    }

    float   FESystemInfo::memoryUsage()
    {
        return  readMemoryUsage();
    }
}
