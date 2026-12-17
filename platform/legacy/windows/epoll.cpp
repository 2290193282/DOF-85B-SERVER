#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <vector>
#define epoll_event dnf_wepoll_event
#define epoll_data dnf_wepoll_data
#define epoll_data_t dnf_wepoll_data_t
#define epoll_create dnf_wepoll_create
#define epoll_create1 dnf_wepoll_create1
#define epoll_close dnf_wepoll_close
#define epoll_ctl dnf_wepoll_ctl
#define epoll_wait dnf_wepoll_wait
#include "wepoll.h"
#undef epoll_event
#undef epoll_data
#undef epoll_data_t
#undef epoll_create
#undef epoll_create1
#undef epoll_close
#undef epoll_ctl
#undef epoll_wait
#include "linux_errno.hpp"
extern "C" uintptr_t dnf_native_socket_handle(int);
extern "C" int dnf_socket_identity(int,std::uint64_t*,std::uint64_t*);
namespace {
const std::uint32_t Edge=0x80000000u,OneShot=0x40000000u;
struct Subscription{SOCKET socket;std::uint64_t generation,token,user;std::uint32_t wanted,disabled;bool terminal,fired;};
struct Poller{HANDLE handle;bool closed=false;std::map<int,Subscription> sockets;std::map<std::uint64_t,int> tokens;explicit Poller(HANDLE value):handle(value){}~Poller(){dnf_wepoll_close(handle);}};
std::mutex guard;std::map<int,std::shared_ptr<Poller>> pollers;int next_descriptor=0x60000000;std::uint64_t next_token=1;
dnf_wepoll_event NativeEvent(const Subscription& subscription){dnf_wepoll_event event{};event.events=(subscription.wanted&~(Edge|OneShot))&~subscription.disabled;if(subscription.wanted&(Edge|OneShot))event.events|=EPOLLONESHOT;event.data.u64=subscription.token;return event;}
std::shared_ptr<Poller> Find(int descriptor){std::lock_guard<std::mutex> lock(guard);auto found=pollers.find(descriptor);if(found==pollers.end()){errno=EBADF;return{};}return found->second;}
}
union DnfEpollData{void* ptr;int fd;std::uint32_t u32;std::uint64_t u64;};
struct __attribute__((packed)) DnfEpollEvent{std::uint32_t events;DnfEpollData data;};
extern "C" int epoll_create(int size){WSADATA data;if(WSAStartup(MAKEWORD(2,2),&data)){errno=EIO;return -1;}HANDLE handle=dnf_wepoll_create(size);WSACleanup();if(!handle)return -1;std::lock_guard<std::mutex> lock(guard);int result=next_descriptor++;pollers[result]=std::make_shared<Poller>(handle);return result;}
extern "C" int epoll_create1(int flags){if(flags){errno=ENOTSUP;return -1;}return epoll_create(1);}
extern "C" int epoll_ctl(int descriptor,int operation,int fd,DnfEpollEvent* input){
    auto poller=Find(descriptor);if(!poller)return -1;std::uint64_t device=0,generation=0;if(dnf_socket_identity(fd,&device,&generation))return -1;SOCKET socket=static_cast<SOCKET>(dnf_native_socket_handle(fd));if(socket==INVALID_SOCKET)return -1;
    if(operation!=1&&operation!=2&&operation!=3){errno=EINVAL;return -1;}if(operation!=2&&!input){errno=EINVAL;return -1;}std::lock_guard<std::mutex> lock(guard);if(poller->closed){errno=EBADF;return -1;}auto old=poller->sockets.find(fd);
    if(operation==2){int result=dnf_wepoll_ctl(poller->handle,EPOLL_CTL_DEL,socket,nullptr);if(!result&&old!=poller->sockets.end()){poller->tokens.erase(old->second.token);poller->sockets.erase(old);}return result;}
    Subscription subscription{socket,generation,next_token++,0,input->events,0,false,false};std::memcpy(&subscription.user,&input->data.u64,8);auto event=NativeEvent(subscription);int result=dnf_wepoll_ctl(poller->handle,operation==1?EPOLL_CTL_ADD:EPOLL_CTL_MOD,socket,&event);if(result)return result;if(old!=poller->sockets.end())poller->tokens.erase(old->second.token);poller->sockets[fd]=subscription;poller->tokens[subscription.token]=fd;return 0;
}
extern "C" int epoll_wait(int descriptor,DnfEpollEvent* output,int capacity,int timeout){
    if(!output||capacity<=0){errno=EINVAL;return -1;}auto poller=Find(descriptor);if(!poller)return -1;std::vector<dnf_wepoll_event> events(capacity);int count=dnf_wepoll_wait(poller->handle,events.data(),capacity,timeout);if(count<=0)return count;int used=0;std::lock_guard<std::mutex> lock(guard);if(poller->closed){errno=EBADF;return -1;}
    for(int i=0;i<count;++i){auto token=poller->tokens.find(events[i].data.u64);if(token==poller->tokens.end())continue;auto found=poller->sockets.find(token->second);if(found==poller->sockets.end())continue;auto& subscription=found->second;if(subscription.fired)continue;std::uint32_t ready=events[i].events;
        if(subscription.wanted&Edge){ready&=~subscription.disabled;if(!ready)continue;subscription.disabled|=ready;subscription.terminal=(ready&(EPOLLERR|EPOLLHUP))!=0;}
        output[used].events=ready;std::memcpy(&output[used].data.u64,&subscription.user,8);++used;
        if(subscription.wanted&OneShot)subscription.fired=true;
        else if((subscription.wanted&Edge)&&!subscription.terminal){auto event=NativeEvent(subscription);if(dnf_wepoll_ctl(poller->handle,EPOLL_CTL_MOD,subscription.socket,&event))subscription.terminal=true;}
    }return used;
}
extern "C" void dnf_epoll_would_block(int fd,std::uint64_t generation,std::uint32_t direction){int saved=errno;std::lock_guard<std::mutex> lock(guard);for(auto& entry:pollers){auto found=entry.second->sockets.find(fd);if(found==entry.second->sockets.end())continue;auto& subscription=found->second;if(subscription.generation!=generation||!(subscription.wanted&Edge)||(subscription.wanted&OneShot)||subscription.terminal||!(subscription.disabled&direction))continue;subscription.disabled&=~direction;auto event=NativeEvent(subscription);if(dnf_wepoll_ctl(entry.second->handle,EPOLL_CTL_MOD,subscription.socket,&event))subscription.terminal=true;}errno=saved;}
extern "C" void dnf_epoll_forget_socket(int fd,std::uint64_t generation){std::lock_guard<std::mutex> lock(guard);for(auto& entry:pollers){auto found=entry.second->sockets.find(fd);if(found==entry.second->sockets.end()||found->second.generation!=generation)continue;dnf_wepoll_ctl(entry.second->handle,EPOLL_CTL_DEL,found->second.socket,nullptr);entry.second->tokens.erase(found->second.token);entry.second->sockets.erase(found);}}
extern "C" int dnf_epoll_close(int descriptor){std::shared_ptr<Poller> value;{std::lock_guard<std::mutex> lock(guard);auto found=pollers.find(descriptor);if(found==pollers.end())return -2;value=found->second;value->closed=true;pollers.erase(found);}return 0;}
