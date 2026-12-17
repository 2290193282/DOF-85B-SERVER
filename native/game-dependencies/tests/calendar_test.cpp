#define _XOPEN_SOURCE 700
#include <cstdio>
#include <cstring>
#include <ctime>
#include <cstdlib>
#ifdef _WIN32
#include "../tss/calendar.hpp"
#endif
static unsigned sample_index=0;
static void sample(const char* text,const char* format){
#ifdef _WIN32
    dnf::tss::GlibcTm value{};char* end=dnf::tss::ParseCalendarTime(text,format,&value);
    int* fields=&value.sec;
#else
    std::tm value{};char* end=strptime(text,format,&value);int* fields=&value.tm_sec;
#endif
    std::printf("%u %ld",sample_index++,end?static_cast<long>(end-text):-1l);if(end)for(unsigned i=0;i<9;++i)std::printf(" %d",fields[i]);std::puts("");
}
int main(){
#ifdef _WIN32
    _putenv_s("TZ","UTC");_tzset();
#else
    setenv("TZ","UTC",1);
#endif
    for(int year=1970;year<=2037;year+=3)for(int month=1;month<=12;++month)for(int day=1;day<=28;day+=9){char text[100];std::sprintf(text,"%04d-%02d-%02d 21:47:59 trailing",year,month,day);sample(text,"%F %T");}
    const char* pairs[][2]={{"Feb 29 2024 12:01:02 PM","%b %d %Y %r"},{"Sun Oct 11 01:02:03 2026","%c"},{"10/15/26 23:58","%x %R"},{"2024 060","%Y %j"},{"1968","%Y"},{"68","%y"},{"69","%y"},{"2026-13-01","%F"},{"2026-01-32","%F"},{"bad","%F"},{"2026-10-15 25:00:00","%F %T"},{"12","%I"},{"12 AM","%I %p"},{"12 PM","%I %p"},{"01 PM","%I %p"},{"2026 Thursday October 15","%Y %A %B %d"}};
    for(auto& p:pairs)sample(p[0],p[1]);return 0;
}
