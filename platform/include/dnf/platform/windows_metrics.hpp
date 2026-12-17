#pragma once
#ifdef _WIN32
#include <cstdint>
#include <cstring>
#include <sys/sysinfo.h>
namespace dnf { namespace platform {
#pragma pack(push,4)
struct ProcessMetrics {std::uint64_t uptime_us,start_us,user_us,kernel_us,virtual_bytes,resident_bytes,private_bytes,shared_bytes,image_bytes;std::int32_t priority,nice;};
struct SystemMetrics {std::uint64_t uptime_us,user_us,kernel_us,idle_us,total_bytes,available_bytes,cache_bytes,swap_bytes,swap_available_bytes;std::uint32_t processors,processes;};
#pragma pack(pop)
extern "C" int dnf_query_process_metrics(unsigned long,ProcessMetrics*);
extern "C" int dnf_query_system_metrics(SystemMetrics*);
template<class Time>void SetMicroseconds(Time& time,std::uint64_t value){time.tv_sec=value/1000000;time.tv_usec=value%1000000;}
template<class Performance>int FillProcessPerformance(unsigned long pid,Performance* output){
    if(!output)return -1;ProcessMetrics value{};int status=dnf_query_process_metrics(pid,&value);if(status)return status;std::memset(output,0,sizeof(*output));output->process_id_=pid;SetMicroseconds(output->running_time_,value.uptime_us-value.start_us);SetMicroseconds(output->start_time_,value.start_us);SetMicroseconds(output->run_stime_,value.kernel_us);SetMicroseconds(output->run_utime_,value.user_us);output->priority_=value.priority;output->nice_=value.nice;output->vm_size_=value.virtual_bytes;output->resident_set_=value.resident_bytes;output->shared_size_=value.shared_bytes;output->text_size_=value.image_bytes;output->data_size_=value.private_bytes;return 0;
}
template<class Performance>int FillSystemPerformance(Performance* output){
    if(!output)return -1;SystemMetrics value{};int status=dnf_query_system_metrics(&value);if(status)return status;struct sysinfo info{};if(::sysinfo(&info))return -1;std::memset(output,0,sizeof(*output));output->totalram_size_=value.total_bytes;output->freeram_size_=value.available_bytes;output->cachedram_size_=value.cache_bytes;output->totalswap_size_=value.swap_bytes;output->freeswap_size_=value.swap_available_bytes;SetMicroseconds(output->up_time_,value.uptime_us);SetMicroseconds(output->user_time_,value.user_us);SetMicroseconds(output->system_time_,value.kernel_us);SetMicroseconds(output->idle_time_,value.idle_us/value.processors);for(unsigned i=0;i<3;++i)output->sys_loads_[i]=info.loads[i]/65536.0;output->processes_num_=value.processes;return 0;
}
} }
#endif
