#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <sys/resource.h>
#include <algorithm>
#include <cmath>
#include <mutex>
#include <climits>
#include "dnf/platform/windows_metrics.hpp"
#include "linux_errno.hpp"
namespace {
std::uint64_t ticks(FILETIME value){return(static_cast<std::uint64_t>(value.dwHighDateTime)<<32)|value.dwLowDateTime;}
}
namespace dnf { namespace platform {
extern "C" int dnf_query_system_metrics(SystemMetrics* output){
    if(!output){errno=EINVAL;return -1;}*output=SystemMetrics{};MEMORYSTATUSEX memory{};memory.dwLength=sizeof(memory);FILETIME idle,kernel,user;if(!GlobalMemoryStatusEx(&memory)||!GetSystemTimes(&idle,&kernel,&user)){errno=EIO;return -1;}SYSTEM_INFO system;GetSystemInfo(&system);output->processors=system.dwNumberOfProcessors;output->uptime_us=GetTickCount64()*1000;output->idle_us=ticks(idle)/10;output->kernel_us=(ticks(kernel)-ticks(idle))/10;output->user_us=ticks(user)/10;output->total_bytes=memory.ullTotalPhys;output->available_bytes=memory.ullAvailPhys;output->swap_bytes=memory.ullTotalPageFile>memory.ullTotalPhys?memory.ullTotalPageFile-memory.ullTotalPhys:0;output->swap_available_bytes=(std::min)(memory.ullAvailPageFile,output->swap_bytes);
    PERFORMANCE_INFORMATION performance{};performance.cb=sizeof(performance);if(GetPerformanceInfo(&performance,sizeof(performance)))output->cache_bytes=static_cast<std::uint64_t>(performance.SystemCache)*performance.PageSize;
    HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);if(snapshot!=INVALID_HANDLE_VALUE){PROCESSENTRY32W row{};row.dwSize=sizeof(row);if(Process32FirstW(snapshot,&row))do{++output->processes;}while(Process32NextW(snapshot,&row));CloseHandle(snapshot);}return 0;
}
extern "C" int dnf_query_process_metrics(unsigned long pid,ProcessMetrics* output){
    if(!output){errno=EINVAL;return -1;}*output=ProcessMetrics{};HANDLE process=OpenProcess(PROCESS_QUERY_INFORMATION|PROCESS_VM_READ,FALSE,pid);if(!process){errno=ESRCH;return -1;}FILETIME created,exited,kernel,user,now;PROCESS_MEMORY_COUNTERS_EX memory{};memory.cb=sizeof(memory);bool ok=GetProcessTimes(process,&created,&exited,&kernel,&user)&&GetProcessMemoryInfo(process,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof(memory));if(!ok){CloseHandle(process);errno=EIO;return -1;}GetSystemTimeAsFileTime(&now);output->uptime_us=GetTickCount64()*1000;auto age=(ticks(now)-ticks(created))/10;output->start_us=output->uptime_us>age?output->uptime_us-age:0;output->user_us=ticks(user)/10;output->kernel_us=ticks(kernel)/10;output->resident_bytes=memory.WorkingSetSize;output->private_bytes=memory.PrivateUsage;
    // Windows has no statm equivalent. Report its actual virtual reservations,
    // mapped bytes, private commit, working set and executable image pages.
    uintptr_t cursor=0;MEMORY_BASIC_INFORMATION region{};while(VirtualQueryEx(process,reinterpret_cast<void*>(cursor),&region,sizeof(region))==sizeof(region)){if(region.State!=MEM_FREE)output->virtual_bytes+=region.RegionSize;if(region.Type==MEM_MAPPED)output->shared_bytes+=region.RegionSize;if(region.Type==MEM_IMAGE&&(region.Protect&(PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY)))output->image_bytes+=region.RegionSize;auto next=reinterpret_cast<uintptr_t>(region.BaseAddress)+region.RegionSize;if(next<=cursor)break;cursor=next;}
    DWORD priority=GetPriorityClass(process);output->priority=priority==HIGH_PRIORITY_CLASS?10:(priority==ABOVE_NORMAL_PRIORITY_CLASS?15:(priority==BELOW_NORMAL_PRIORITY_CLASS?25:(priority==IDLE_PRIORITY_CLASS?30:20)));output->nice=output->priority-20;CloseHandle(process);return 0;
}
} }
extern "C" int sysinfo(struct sysinfo* output){
    if(!output){errno=EINVAL;return -1;}dnf::platform::SystemMetrics value{};if(dnf::platform::dnf_query_system_metrics(&value))return -1;std::memset(output,0,sizeof(*output));output->uptime=static_cast<long>((std::min)(value.uptime_us/1000000,static_cast<std::uint64_t>(LONG_MAX)));output->mem_unit=4096;output->totalram=value.total_bytes/4096;output->freeram=value.available_bytes/4096;output->bufferram=value.cache_bytes/4096;output->totalswap=value.swap_bytes/4096;output->freeswap=value.swap_available_bytes/4096;output->procs=(std::min)(value.processes,65535u);
    // Native CPU busy-core EWMA, explicitly different from Unix loadavg.
    static std::mutex gate;static std::uint64_t previous_total=0,previous_idle=0,previous_time=0;static double averages[3]{};std::lock_guard<std::mutex> lock(gate);auto total=value.user_us+value.kernel_us+value.idle_us;if(previous_time&&total>previous_total){double busy=value.processors*(1.0-static_cast<double>(value.idle_us-previous_idle)/(total-previous_total));double elapsed=(value.uptime_us-previous_time)/1000000.0;const double periods[]={60,300,900};for(unsigned i=0;i<3;++i){double weight=std::exp(-elapsed/periods[i]);averages[i]=averages[i]*weight+busy*(1-weight);}}previous_total=total;previous_idle=value.idle_us;previous_time=value.uptime_us;for(unsigned i=0;i<3;++i)output->loads[i]=static_cast<unsigned long>(averages[i]*65536);return 0;
}
extern "C" int getrusage(int who,struct rusage* output){if(who!=RUSAGE_SELF||!output){errno=ENOTSUP;return -1;}dnf::platform::ProcessMetrics value{};if(dnf::platform::dnf_query_process_metrics(GetCurrentProcessId(),&value))return -1;std::memset(output,0,sizeof(*output));dnf::platform::SetMicroseconds(output->ru_utime,value.user_us);dnf::platform::SetMicroseconds(output->ru_stime,value.kernel_us);PROCESS_MEMORY_COUNTERS memory{};memory.cb=sizeof(memory);if(!GetProcessMemoryInfo(GetCurrentProcess(),&memory,sizeof(memory))){errno=EIO;return -1;}output->ru_maxrss=memory.PeakWorkingSetSize/1024;output->ru_minflt=memory.PageFaultCount;return 0;}
