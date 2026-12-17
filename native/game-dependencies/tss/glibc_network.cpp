#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <bits/stdc++.h>
#include "socket_api.hpp"
#include <windows.h>
#include <sys/uio.h>
#include <sys/epoll.h>
#include <unistd.h>
#include "glibc_abi.hpp"
#include "linux_errno.hpp"
namespace dnf { namespace tss {
namespace {
struct LinuxAddrInfo{int flags,family,socktype,protocol;unsigned length;sockaddr* address;char* canonical;LinuxAddrInfo* next;};
struct LinuxHostent{char* name;char** aliases;int family,length;char** addresses;};
sockaddr_storage native_address(const sockaddr* value,int length){sockaddr_storage converted{};if(value&&length>0)std::memcpy(&converted,value,(std::min)(length,static_cast<int>(sizeof(converted))));if(converted.ss_family==10)converted.ss_family=AF_INET6;return converted;}
void linux_address(sockaddr* address,int length){if(address&&length>=2&&address->sa_family==AF_INET6)address->sa_family=10;}
int socket_value(int family,int type,int protocol){return ::socket(family==10?AF_INET6:family,type,protocol);}
int bind_value(int fd,const sockaddr* address,int length){if(length>static_cast<int>(sizeof(sockaddr_storage))){errno=EINVAL;return -1;}auto native=native_address(address,length);return ::bind(fd,reinterpret_cast<sockaddr*>(&native),length);}
int connect_value(int fd,const sockaddr* address,int length){if(length>static_cast<int>(sizeof(sockaddr_storage))){errno=EINVAL;return -1;}auto native=native_address(address,length);return ::connect(fd,reinterpret_cast<sockaddr*>(&native),length);}
int name_value(int fd,sockaddr* address,socklen_t* length){int result=::getsockname(fd,address,length);if(!result)linux_address(address,*length);return result;}
int peer_value(int fd,sockaddr* address,socklen_t* length){int result=::getpeername(fd,address,length);if(!result)linux_address(address,*length);return result;}
int sendto_value(int fd,const void* data,unsigned length,int flags,const sockaddr* address,int address_length){if(address_length>static_cast<int>(sizeof(sockaddr_storage))){errno=EINVAL;return -1;}auto native=native_address(address,address_length);return ::sendto(fd,data,length,flags,address?reinterpret_cast<sockaddr*>(&native):nullptr,address_length);}
int recvfrom_value(int fd,void* data,unsigned length,int flags,sockaddr* address,socklen_t* address_length){int result=::recvfrom(fd,data,length,flags,address,address_length);if(result>=0&&address&&address_length)linux_address(address,*address_length);return result;}
int resolver_error(int value){if(!value)return 0;switch(value){case WSAHOST_NOT_FOUND:case WSANO_DATA:return -2;case WSATRY_AGAIN:return -3;case WSANO_RECOVERY:return -4;case WSAEAFNOSUPPORT:return -6;case WSAESOCKTNOSUPPORT:return -7;case WSA_NOT_ENOUGH_MEMORY:return -10;default:return -11;}}
void free_addresses(LinuxAddrInfo* value){while(value){auto next=value->next;std::free(value->address);std::free(value->canonical);delete value;value=next;}}
int resolve_addresses(const char* node,const char* service,const LinuxAddrInfo* input,LinuxAddrInfo** output){
    if(!output)return -4;*output=nullptr;addrinfo hints{};if(input){hints.ai_family=input->family==10?AF_INET6:input->family;hints.ai_socktype=input->socktype;hints.ai_protocol=input->protocol;
        int flags=input->flags;hints.ai_flags=(flags&7)|((flags&8)?AI_V4MAPPED:0)|((flags&16)?AI_ALL:0)|((flags&32)?AI_ADDRCONFIG:0)|((flags&1024)?AI_NUMERICSERV:0);}
    addrinfo* native=nullptr;int error=::getaddrinfo(node,service,input?&hints:nullptr,&native);if(error)return resolver_error(error);
    LinuxAddrInfo* head=nullptr;LinuxAddrInfo** tail=&head;
    try{for(auto current=native;current;current=current->ai_next){std::unique_ptr<LinuxAddrInfo> item(new LinuxAddrInfo{});item->flags=current->ai_flags;item->family=current->ai_family==AF_INET6?10:current->ai_family;item->socktype=current->ai_socktype;item->protocol=current->ai_protocol;item->length=current->ai_addrlen;item->address=static_cast<sockaddr*>(std::malloc(item->length));if(!item->address)throw std::bad_alloc();std::memcpy(item->address,current->ai_addr,item->length);linux_address(item->address,item->length);if(current->ai_canonname){item->canonical=::_strdup(current->ai_canonname);if(!item->canonical){std::free(item->address);throw std::bad_alloc();}}*tail=item.release();tail=&(*tail)->next;}}
    catch(...){::freeaddrinfo(native);free_addresses(head);return -10;}::freeaddrinfo(native);*output=head;return 0;
}
int resolve_name(const sockaddr* address,int length,char* host,unsigned host_length,char* service,unsigned service_length,int flags){if(length>static_cast<int>(sizeof(sockaddr_storage)))return -6;auto native=native_address(address,length);int native_flags=((flags&1)?NI_NUMERICHOST:0)|((flags&2)?NI_NUMERICSERV:0)|((flags&4)?NI_NOFQDN:0)|((flags&8)?NI_NAMEREQD:0)|((flags&16)?NI_DGRAM:0);return resolver_error(::getnameinfo(reinterpret_cast<sockaddr*>(&native),length,host,host_length,service,service_length,native_flags));}
LinuxHostent* host_native(hostent* native){if(!native)return nullptr;static thread_local LinuxHostent result;result={native->h_name,native->h_aliases,native->h_addrtype==AF_INET6?10:native->h_addrtype,native->h_length,native->h_addr_list};return &result;}
LinuxHostent* host_name(const char* name){return host_native(::gethostbyname(name));}
LinuxHostent* host_address(const void* address,int length,int family){return host_native(::gethostbyaddr(static_cast<const char*>(address),length,family==10?AF_INET6:family));}
LinuxHostent* host_name_family(const char* name,int family){
    if(family==AF_INET)return host_name(name);if(family!=10){errno=97;return nullptr;}
    LinuxAddrInfo hints{};hints.family=10;LinuxAddrInfo* addresses=nullptr;if(resolve_addresses(name,nullptr,&hints,&addresses))return nullptr;
    static thread_local LinuxHostent result;static thread_local std::string canonical;static thread_local std::vector<std::array<char,16>> bytes;static thread_local std::vector<char*> pointers;static thread_local char* aliases[1]={nullptr};
    canonical=name;bytes.clear();for(auto p=addresses;p;p=p->next)if(p->family==10&&p->length>=sizeof(sockaddr_in6)){std::array<char,16> value;std::memcpy(value.data(),&reinterpret_cast<sockaddr_in6*>(p->address)->sin6_addr,16);bytes.push_back(value);if(p->canonical)canonical=p->canonical;}
    free_addresses(addresses);if(bytes.empty())return nullptr;pointers.clear();for(auto& value:bytes)pointers.push_back(value.data());pointers.push_back(nullptr);result={const_cast<char*>(canonical.c_str()),aliases,10,16,pointers.data()};return &result;
}
int inet_pton_value(int family,const char* text,void* result){return ::inet_pton(family==10?AF_INET6:family,text,result);}
const char* inet_ntop_value(int family,const void* address,char* output,unsigned length){return ::inet_ntop(family==10?AF_INET6:family,address,output,length);}
unsigned long inet_addr_value(const char* text){return ::inet_addr(text);}
int inet_aton_value(const char* text,in_addr* output){return ::inet_pton(AF_INET,text,output)==1;}
}
void* ResolveNetworkImport(const char* name){
#define MAP(symbol,target) if(std::strcmp(name,symbol)==0)return reinterpret_cast<void*>(&target)
    MAP("socket",socket_value);MAP("bind",bind_value);MAP("connect",connect_value);MAP("getsockname",name_value);MAP("getpeername",peer_value);MAP("sendto",sendto_value);MAP("recvfrom",recvfrom_value);
    MAP("send",::send);MAP("recv",::recv);MAP("shutdown",::shutdown);MAP("select",::select);MAP("getsockopt",::getsockopt);MAP("setsockopt",::setsockopt);
    MAP("getaddrinfo",resolve_addresses);MAP("freeaddrinfo",free_addresses);MAP("getnameinfo",resolve_name);MAP("gethostbyname",host_name);MAP("gethostbyname2",host_name_family);MAP("gethostbyaddr",host_address);
    MAP("inet_pton",inet_pton_value);MAP("inet_ntop",inet_ntop_value);MAP("inet_addr",inet_addr_value);MAP("inet_aton",inet_aton_value);
    MAP("readv",::readv);MAP("writev",::writev);MAP("sendmsg",::sendmsg);MAP("recvmsg",::recvmsg);
    MAP("epoll_create",::epoll_create);MAP("epoll_ctl",::epoll_ctl);MAP("epoll_wait",::epoll_wait);
#undef MAP
    return nullptr;
}
} }
