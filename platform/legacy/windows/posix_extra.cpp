#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <tlhelp32.h>
#include <iphlpapi.h>
#include <ifaddrs.h>
#include <dirent.h>
#include <unistd.h>
#include <algorithm>
#include <vector>
#include <cstring>
#include <cstdlib>
#include <cerrno>
#include <climits>
#include <array>
#include <string>
#include "linux_errno.hpp"
#include "../../../native/game-dependencies/tss/calendar.hpp"
extern "C" char* strptime(const char* text,const char* format,tm* output){if(!output){errno=EINVAL;return nullptr;}dnf::tss::GlibcTm value{};static_assert(sizeof(tm)==9*sizeof(int),"Windows tm layout");std::memcpy(&value,output,sizeof(tm));char* end=dnf::tss::ParseCalendarTime(text,format,&value);std::memcpy(output,&value,sizeof(tm));return end;}
extern "C" int dnf_inet_aton(const char* text,in_addr* output){if(!text||!output)return 0;unsigned long long parts[4];unsigned count=0;const char* cursor=text;for(;;){if(count==4||*cursor=='-'||*cursor=='+'||!std::isdigit(static_cast<unsigned char>(*cursor)))return 0;char* end;errno=0;auto value=std::strtoull(cursor,&end,0);if(end==cursor||errno==ERANGE||value>0xffffffffull)return 0;parts[count++]=value;cursor=end;if(*cursor!='.')break;++cursor;}while(std::isspace(static_cast<unsigned char>(*cursor)))++cursor;if(*cursor)return 0;unsigned long long value=0;for(unsigned i=0;i+1<count;++i){if(parts[i]>255)return 0;value=(value<<8)|parts[i];}unsigned bits=8*(5-count);unsigned long long maximum=bits==32?0xffffffffull:((1ull<<bits)-1);if(parts[count-1]>maximum)return 0;value=(value<<bits)|parts[count-1];output->s_addr=htonl(static_cast<unsigned long>(value));return 1;}
extern "C" void freeifaddrs(ifaddrs* value){while(value){auto next=value->ifa_next;std::free(value->ifa_name);std::free(value->ifa_addr);std::free(value->ifa_netmask);std::free(value);value=next;}}
extern "C" int getifaddrs(ifaddrs** output){
    if(!output){errno=EINVAL;return -1;}*output=nullptr;ULONG size=16384;std::vector<unsigned char> buffer(size);ULONG status=GetAdaptersAddresses(AF_UNSPEC,GAA_FLAG_SKIP_ANYCAST|GAA_FLAG_SKIP_MULTICAST|GAA_FLAG_SKIP_DNS_SERVER,nullptr,reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()),&size);
    if(status==ERROR_BUFFER_OVERFLOW){buffer.resize(size);status=GetAdaptersAddresses(AF_UNSPEC,GAA_FLAG_SKIP_ANYCAST|GAA_FLAG_SKIP_MULTICAST|GAA_FLAG_SKIP_DNS_SERVER,nullptr,reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()),&size);}if(status==ERROR_NO_DATA)return 0;if(status!=NO_ERROR){errno=EIO;return -1;}ifaddrs** tail=output;
    for(auto adapter=reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());adapter;adapter=adapter->Next)for(auto address=adapter->FirstUnicastAddress;address;address=address->Next){int family=address->Address.lpSockaddr->sa_family;if(family!=AF_INET&&family!=AF_INET6)continue;auto item=static_cast<ifaddrs*>(std::calloc(1,sizeof(ifaddrs)));if(!item){freeifaddrs(*output);*output=nullptr;errno=ENOMEM;return -1;}*tail=item;tail=&item->ifa_next;item->ifa_name=::_strdup(adapter->AdapterName);item->ifa_flags=(adapter->OperStatus==IfOperStatusUp?1:0)|(adapter->IfType==IF_TYPE_SOFTWARE_LOOPBACK?8:0);size_t bytes=family==AF_INET?sizeof(sockaddr_in):sizeof(sockaddr_in6);item->ifa_addr=static_cast<sockaddr*>(std::malloc(bytes));item->ifa_netmask=static_cast<sockaddr*>(std::calloc(1,bytes));if(!item->ifa_name||!item->ifa_addr||!item->ifa_netmask){freeifaddrs(*output);*output=nullptr;errno=ENOMEM;return -1;}std::memcpy(item->ifa_addr,address->Address.lpSockaddr,bytes);item->ifa_netmask->sa_family=family;unsigned prefix=address->OnLinkPrefixLength;
        if(family==AF_INET){auto mask=reinterpret_cast<sockaddr_in*>(item->ifa_netmask);mask->sin_addr.s_addr=htonl(prefix?0xffffffffu<<(32-(std::min)(prefix,32u)):0);}else{auto mask=reinterpret_cast<sockaddr_in6*>(item->ifa_netmask);for(unsigned i=0;i<16;++i){unsigned bits=prefix>i*8?(std::min)(prefix-i*8,8u):0;mask->sin6_addr.s6_addr[i]=bits?static_cast<unsigned char>(0xffu<<(8-bits)):0;}}}
    return 0;
}
extern "C" int alphasort(const struct dirent** a,const struct dirent** b){return std::strcoll((*a)->d_name,(*b)->d_name);}
extern "C" int readdir_r(DIR* directory,struct dirent* storage,struct dirent** output){if(!directory||!storage||!output)return EINVAL;errno=0;auto item=readdir(directory);if(!item){*output=nullptr;return errno;}*storage=*item;*output=storage;return 0;}
extern "C" int scandir(const char* path,struct dirent*** output,int(*filter)(const struct dirent*),int(*compare)(const struct dirent**,const struct dirent**)){
    if(!path||!output){errno=EINVAL;return -1;}DIR* directory=opendir(path);if(!directory)return -1;std::vector<dirent*> entries;errno=0;
    while(auto item=readdir(directory)){if(filter&&!filter(item))continue;auto copy=static_cast<dirent*>(std::malloc(sizeof(dirent)));if(!copy){errno=ENOMEM;break;}*copy=*item;entries.push_back(copy);}
    int saved=errno;closedir(directory);if(saved){for(auto entry:entries)std::free(entry);errno=saved;return -1;}
    auto list=static_cast<dirent**>(std::malloc(entries.size()*sizeof(dirent*)));if(!list&&!entries.empty()){for(auto entry:entries)std::free(entry);errno=ENOMEM;return -1;}std::copy(entries.begin(),entries.end(),list);
    if(compare)std::qsort(list,entries.size(),sizeof(dirent*),reinterpret_cast<int(*)(const void*,const void*)>(compare));*output=list;return static_cast<int>(entries.size());
}
extern "C" pid_t getppid(){HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);if(snapshot==INVALID_HANDLE_VALUE){errno=EIO;return -1;}PROCESSENTRY32W row{};row.dwSize=sizeof(row);pid_t result=-1;if(Process32FirstW(snapshot,&row))do{if(row.th32ProcessID==GetCurrentProcessId()){result=static_cast<pid_t>(row.th32ParentProcessID);break;}}while(Process32NextW(snapshot,&row));CloseHandle(snapshot);if(result<0)errno=ESRCH;return result;}
extern "C" long sysconf(int name){SYSTEM_INFO info;GetSystemInfo(&info);switch(name){case _SC_CLK_TCK:return 100;case _SC_PAGESIZE:return info.dwPageSize;case _SC_OPEN_MAX:return 65536;case _SC_NPROCESSORS_CONF:case _SC_NPROCESSORS_ONLN:return info.dwNumberOfProcessors;case _SC_PHYS_PAGES:case _SC_AVPHYS_PAGES:{MEMORYSTATUSEX memory{};memory.dwLength=sizeof(memory);if(!GlobalMemoryStatusEx(&memory)){errno=EIO;return -1;}auto pages=(name==_SC_PHYS_PAGES?memory.ullTotalPhys:memory.ullAvailPhys)/info.dwPageSize;return static_cast<long>((std::min)(pages,static_cast<ULONGLONG>(LONG_MAX)));}default:errno=EINVAL;return -1;}}
extern "C" struct hostent* gethostbyname2(const char* name,int family){
    if(!name||(family!=AF_INET&&family!=AF_INET6)){errno=EINVAL;WSASetLastError(WSAEAFNOSUPPORT);return nullptr;}
    WSADATA startup;if(WSAStartup(MAKEWORD(2,2),&startup)){errno=EIO;return nullptr;}addrinfo hints{},*list=nullptr;hints.ai_family=family;hints.ai_flags=AI_CANONNAME;
    int result=::getaddrinfo(name,nullptr,&hints,&list);if(result){WSACleanup();WSASetLastError(result);return nullptr;}
    struct Record{hostent entry{};std::string canonical;std::vector<std::array<char,16>> addresses;std::vector<char*> pointers;char* aliases[1]={nullptr};};static thread_local Record record;
    record.canonical=name;record.addresses.clear();record.pointers.clear();for(auto p=list;p;p=p->ai_next){std::array<char,16> value{};if(p->ai_canonname)record.canonical=p->ai_canonname;if(p->ai_family==AF_INET)std::memcpy(value.data(),&reinterpret_cast<sockaddr_in*>(p->ai_addr)->sin_addr,4);else if(p->ai_family==AF_INET6)std::memcpy(value.data(),&reinterpret_cast<sockaddr_in6*>(p->ai_addr)->sin6_addr,16);else continue;record.addresses.push_back(value);}::freeaddrinfo(list);WSACleanup();
    if(record.addresses.empty()){WSASetLastError(WSAHOST_NOT_FOUND);return nullptr;}for(auto& value:record.addresses)record.pointers.push_back(value.data());record.pointers.push_back(nullptr);record.entry.h_name=const_cast<char*>(record.canonical.c_str());record.entry.h_aliases=record.aliases;record.entry.h_addrtype=family;record.entry.h_length=family==AF_INET?4:16;record.entry.h_addr_list=record.pointers.data();return &record.entry;
}
