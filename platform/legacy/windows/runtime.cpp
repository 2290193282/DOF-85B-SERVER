#define WIN32_LEAN_AND_MEAN 1
#define NOMINMAX 1
#define FD_SETSIZE 1024
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <psapi.h>
#include <io.h>
#include <fcntl.h>
#include <sys/time.h>
#include <process.h>
#include <stdint.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <cstring>
#include <string>
#include <cstdio>
#include <map>
#include <mutex>
#include <vector>
#include <atomic>
#include <algorithm>
#include <memory>
#include <cstdint>
#include "dnf/platform/service_paths.hpp"
#include "signal_api.hpp"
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
extern "C" int dnf_advisory_lock(int,int,std::uint64_t,std::uint64_t,int,int);
extern "C" void dnf_advisory_before_close(int);
extern "C" int fcntl(int,int,...);
extern "C" int dnf_epoll_close(int);
extern "C" void dnf_epoll_forget_socket(int,std::uint64_t);
extern "C" void dnf_epoll_would_block(int,std::uint64_t,std::uint32_t);

namespace {
struct Entry { SOCKET value; int flags; bool reserved; std::shared_ptr<std::mutex> io;std::uint64_t identity; };
std::mutex gate;
std::map<int,Entry> sockets;
std::map<int,int> file_flags;
std::atomic<int> bound_count(0);
std::atomic<unsigned long> descriptor_limit(65536),descriptor_hard_limit(65536);
int next_virtual=2048;
std::uint64_t next_socket_identity=1;
std::vector<int> reusable_virtual;
struct Wsa { Wsa(){WSADATA w; if(WSAStartup(MAKEWORD(2,2),&w)) std::abort();} ~Wsa(){WSACleanup();} };
void startup(){ static Wsa w; (void)w; }
SOCKET native(int fd,std::uint64_t* generation=nullptr){std::lock_guard<std::mutex> l(gate);auto i=sockets.find(fd);if(i==sockets.end()){errno=EBADF;return INVALID_SOCKET;}if(generation)*generation=i->second.identity;return i->second.value;}
int remember(SOCKET value){
    if(value==INVALID_SOCKET)return -1;int fd=::_open("NUL",_O_RDONLY|_O_BINARY);bool reserved=fd>=0;
    if(fd>=1024){::_close(fd);fd=-1;reserved=false;}
    std::lock_guard<std::mutex> l(gate);
    if(fd<0){while(!reusable_virtual.empty()){int candidate=reusable_virtual.back();reusable_virtual.pop_back();if(static_cast<unsigned long>(candidate)<descriptor_limit.load()){fd=candidate;break;}}
        if(fd<0&&static_cast<unsigned long>(next_virtual)<descriptor_limit.load())fd=next_virtual++;}
    if(fd<0||static_cast<unsigned long>(fd)>=descriptor_limit.load()){if(reserved)::_close(fd);::closesocket(value);errno=EMFILE;return -1;}
    sockets[fd]={value,0,reserved,std::make_shared<std::mutex>(),next_socket_identity++};return fd;
}
bool is_socket(int fd){std::lock_guard<std::mutex> l(gate);return sockets.count(fd)!=0;}
int error(int code){switch(code){case WSAEWOULDBLOCK:return EAGAIN;case WSAEINPROGRESS:case WSAEALREADY:return EINPROGRESS;case WSAEINTR:return EINTR;case WSAECONNRESET:return ECONNRESET;case WSAECONNREFUSED:return ECONNREFUSED;case WSAETIMEDOUT:return ETIMEDOUT;case WSAEADDRINUSE:return EADDRINUSE;case WSAEADDRNOTAVAIL:return EADDRNOTAVAIL;case WSAENETUNREACH:return ENETUNREACH;case WSAEHOSTUNREACH:return EHOSTUNREACH;case WSAEHOSTDOWN:return EHOSTDOWN;case WSAESHUTDOWN:return ESHUTDOWN;case WSAEAFNOSUPPORT:return EAFNOSUPPORT;case WSAEPROTONOSUPPORT:return EPROTONOSUPPORT;case WSAESOCKTNOSUPPORT:return ESOCKTNOSUPPORT;case WSAEPROTOTYPE:return EPROTOTYPE;case WSAEDESTADDRREQ:return EDESTADDRREQ;case WSAEMSGSIZE:return EMSGSIZE;case WSAENOTSOCK:return ENOTSOCK;case WSAENOTCONN:return ENOTCONN;case WSAEACCES:return EACCES;default:return EIO;}}
int check(int n){if(n==SOCKET_ERROR)errno=error(WSAGetLastError());return n;}
int count(size_t n){return static_cast<int>((std::min)(n,static_cast<size_t>(INT_MAX)));}
int flags(int f){return (f&~(0x4000|0x40|0x100))|((f&0x100)?MSG_WAITALL:0);}
struct SocketOperation {
    int fd;SOCKET value;std::uint64_t generation=0;std::shared_ptr<std::mutex> io;std::unique_lock<std::mutex> lock;bool restore;
    SocketOperation(int descriptor,int requested):fd(descriptor),value(INVALID_SOCKET),restore(false){
        {std::lock_guard<std::mutex> guard(gate);auto found=sockets.find(fd);if(found==sockets.end()){errno=EBADF;return;}io=found->second.io;}
        lock=std::unique_lock<std::mutex>(*io);
        std::lock_guard<std::mutex> guard(gate);auto found=sockets.find(fd);if(found==sockets.end()||found->second.io!=io){errno=EBADF;return;}value=found->second.value;generation=found->second.identity;
        if((requested&0x40)&&!(found->second.flags&0x800)){u_long enabled=1;if(check(::ioctlsocket(value,FIONBIO,&enabled))<0){value=INVALID_SOCKET;return;}restore=true;}
    }
    ~SocketOperation(){if(restore){int saved=errno;std::lock_guard<std::mutex> guard(gate);auto found=sockets.find(fd);if(found!=sockets.end()&&found->second.io==io){u_long disabled=0;::ioctlsocket(value,FIONBIO,&disabled);}errno=saved;}}
};
struct sigaction handlers[65]{};
void ReadProgress(const SocketOperation& operation,int result,bool datagram=false){int saved=errno;if(result<0&&saved==EAGAIN)dnf_epoll_would_block(operation.fd,operation.generation,1);else if(result>0||(datagram&&result==0)){u_long remaining=0;if(!::ioctlsocket(operation.value,FIONREAD,&remaining)&&!remaining)dnf_epoll_would_block(operation.fd,operation.generation,1);}errno=saved;}
void WriteProgress(const SocketOperation& operation,int result,size_t requested){if((result<0&&errno==EAGAIN)||(result>=0&&static_cast<size_t>(result)<requested))dnf_epoll_would_block(operation.fd,operation.generation,4);}
}
extern "C" int dnf_bound_socket_count(){return bound_count.load();}
extern "C" uintptr_t dnf_native_socket_handle(int fd){return static_cast<uintptr_t>(native(fd));}
extern "C" int dnf_socket_identity(int fd,std::uint64_t* device,std::uint64_t* identity){if(!device||!identity){errno=EINVAL;return -1;}std::lock_guard<std::mutex> lock(gate);auto found=sockets.find(fd);if(found==sockets.end()){errno=EBADF;return -1;}*device=(static_cast<std::uint64_t>(GetCurrentProcessId())<<32)|0x444e46u;*identity=found->second.identity;return 0;}
extern "C" int dnf_ioctl(int fd,unsigned long request,...){va_list arguments;va_start(arguments,request);void* data=va_arg(arguments,void*);va_end(arguments);if(!data){errno=EFAULT;return -1;}if(request==0x5421){int current=fcntl(fd,3);if(current<0)return -1;return fcntl(fd,4,*static_cast<unsigned*>(data)?current|0x800:current&~0x800);}if(request==0x541b){u_long available=0;int result=check(::ioctlsocket(native(fd),FIONREAD,&available));if(!result)*static_cast<unsigned*>(data)=available;return result;}errno=ENOTTY;return -1;}
extern "C" int dnf_socket(int af,int type,int protocol){startup();SOCKET s=::socket(af,type,protocol);if(s==INVALID_SOCKET){check(-1);return -1;}return remember(s);}
extern "C" int dnf_bind(int fd,const sockaddr* a,int n){int r=check(::bind(native(fd),a,n));if(!r)++bound_count;return r;}
extern "C" int dnf_connect(int fd,const sockaddr* a,int n){int r=check(::connect(native(fd),a,n));if(r<0&&errno==EAGAIN)errno=EINPROGRESS;return r;}
extern "C" int dnf_listen(int fd,int n){return check(::listen(native(fd),n));}
extern "C" int dnf_accept(int fd,sockaddr* a,int* n){std::uint64_t generation=0;SOCKET listener=native(fd,&generation);SOCKET s=::accept(listener,a,n);if(s==INVALID_SOCKET){check(-1);if(errno==EAGAIN)dnf_epoll_would_block(fd,generation,1);return -1;}return remember(s);}
extern "C" int dnf_send(int fd,const void* b,size_t n,int f){SocketOperation operation(fd,f);if(operation.value==INVALID_SOCKET)return -1;int result=check(::send(operation.value,static_cast<const char*>(b),count(n),flags(f)&~MSG_WAITALL));WriteProgress(operation,result,n);return result;}
extern "C" int dnf_recv(int fd,void* b,size_t n,int f){SocketOperation operation(fd,f);if(operation.value==INVALID_SOCKET)return -1;int result=check(::recv(operation.value,static_cast<char*>(b),count(n),flags(f)));ReadProgress(operation,result);return result;}
extern "C" int dnf_sendto(int fd,const void* b,size_t n,int f,const sockaddr* a,int z){SocketOperation operation(fd,f);if(operation.value==INVALID_SOCKET)return -1;int result=check(::sendto(operation.value,static_cast<const char*>(b),count(n),flags(f)&~MSG_WAITALL,a,z));WriteProgress(operation,result,n);return result;}
extern "C" int dnf_recvfrom(int fd,void* b,size_t n,int f,sockaddr* a,int* z){SocketOperation operation(fd,f);if(operation.value==INVALID_SOCKET)return -1;int result=check(::recvfrom(operation.value,static_cast<char*>(b),count(n),flags(f),a,z));ReadProgress(operation,result,true);return result;}
extern "C" int dnf_shutdown(int fd,int how){return check(::shutdown(native(fd),how));}
extern "C" int dnf_getsockname(int fd,sockaddr* a,int* n){return check(::getsockname(native(fd),a,n));}
extern "C" int dnf_getpeername(int fd,sockaddr* a,int* n){return check(::getpeername(native(fd),a,n));}
extern "C" int dnf_setsockopt(int fd,int level,int option,const void* value,int size){
    if(level==1){level=SOL_SOCKET;switch(option){case 2:option=SO_REUSEADDR;break;case 6:option=SO_BROADCAST;break;case 7:option=SO_SNDBUF;break;case 8:option=SO_RCVBUF;break;case 9:option=SO_KEEPALIVE;break;case 13:option=SO_LINGER;break;case 20:option=SO_RCVTIMEO;break;case 21:option=SO_SNDTIMEO;break;default:errno=ENOPROTOOPT;return -1;}}
    if(level==SOL_SOCKET&&option==SO_REUSEADDR) option=SO_EXCLUSIVEADDRUSE;
    if(level==SOL_SOCKET&&(option==SO_RCVTIMEO||option==SO_SNDTIMEO)&&size==sizeof(timeval)){
        const timeval* t=static_cast<const timeval*>(value);DWORD ms=static_cast<DWORD>(t->tv_sec*1000+t->tv_usec/1000);return check(::setsockopt(native(fd),level,option,reinterpret_cast<const char*>(&ms),sizeof(ms)));
    }
    return check(::setsockopt(native(fd),level,option,static_cast<const char*>(value),size));
}
extern "C" int dnf_getsockopt(int fd,int level,int option,void* value,int* size){if(level==1){level=SOL_SOCKET;if(option==4)option=SO_ERROR;}
    int r=check(::getsockopt(native(fd),level,option,static_cast<char*>(value),size));if(!r&&level==SOL_SOCKET&&option==SO_ERROR&&*static_cast<int*>(value))*static_cast<int*>(value)=error(*static_cast<int*>(value));return r;}
extern "C" int fcntl(int fd,int cmd,...){va_list ap;va_start(ap,cmd);int arg=(cmd==4||cmd==2)?va_arg(ap,int):0;void* record=(cmd==6||cmd==7)?va_arg(ap,void*):nullptr;va_end(ap);
    std::shared_ptr<std::mutex> io;{std::lock_guard<std::mutex> l(gate);auto found=sockets.find(fd);if(found!=sockets.end())io=found->second.io;}
    if(!io){HANDLE file=reinterpret_cast<HANDLE>(::_get_osfhandle(fd));if(file==INVALID_HANDLE_VALUE){errno=EBADF;return -1;}
        if(cmd==1){DWORD flags=0;if(!GetHandleInformation(file,&flags)){errno=EBADF;return -1;}return(flags&HANDLE_FLAG_INHERIT)?0:1;}
        if(cmd==2){if(!SetHandleInformation(file,HANDLE_FLAG_INHERIT,(arg&1)?0:HANDLE_FLAG_INHERIT)){errno=EIO;return -1;}return 0;}
        if(cmd==3||cmd==4){std::lock_guard<std::mutex> guard(gate);auto found=file_flags.find(fd);if(found==file_flags.end()){errno=ENOTSUP;return -1;}if(cmd==3)return found->second;if((arg&0x400)!=(found->second&0x400)||arg&~(3|0x400|0x800)){errno=ENOTSUP;return -1;}found->second=(found->second&3)|(arg&(0x400|0x800));return 0;}
        if((cmd==6||cmd==7)&&record){struct Range{short type,origin;long start,length,pid;};auto range=static_cast<Range*>(record);LARGE_INTEGER current{},distance{};std::int64_t offset=range->start;
            if(range->origin==1){if(!SetFilePointerEx(file,distance,&current,FILE_CURRENT)){errno=EIO;return -1;}offset+=current.QuadPart;}else if(range->origin==2){if(!GetFileSizeEx(file,&current)){errno=EIO;return -1;}offset+=current.QuadPart;}else if(range->origin!=0){errno=EINVAL;return -1;}
            std::int64_t length=range->length;if(length<0){offset+=length;length=-length;}if(offset<0){errno=EINVAL;return -1;}
            return dnf_advisory_lock(fd,range->type,static_cast<std::uint64_t>(offset),static_cast<std::uint64_t>(length),cmd==7,0);}
        errno=ENOTSUP;return -1;
    }
    std::lock_guard<std::mutex> operation(*io);
    std::lock_guard<std::mutex> l(gate);auto i=sockets.find(fd);if(i==sockets.end()){errno=EBADF;return -1;}
    if(cmd==3)return i->second.flags;if(cmd==4){u_long nonblocking=(arg&0x800)?1:0;int r=check(::ioctlsocket(i->second.value,FIONBIO,&nonblocking));if(!r)i->second.flags=arg;return r;}if(cmd==1){DWORD flags=0;if(!GetHandleInformation(reinterpret_cast<HANDLE>(i->second.value),&flags)){errno=EBADF;return -1;}return(flags&HANDLE_FLAG_INHERIT)?0:1;}if(cmd==2)return SetHandleInformation(reinterpret_cast<HANDLE>(i->second.value),HANDLE_FLAG_INHERIT,(arg&1)?0:HANDLE_FLAG_INHERIT)?0:-1;errno=EINVAL;return -1;}
extern "C" int close(int fd){int polled=dnf_epoll_close(fd);if(polled!=-2)return polled;SOCKET socket=INVALID_SOCKET;bool reserved=false;std::uint64_t generation=0;{std::lock_guard<std::mutex> lock(gate);file_flags.erase(fd);auto found=sockets.find(fd);if(found!=sockets.end()){socket=found->second.value;reserved=found->second.reserved;generation=found->second.identity;if(!reserved)reusable_virtual.push_back(fd);sockets.erase(found);}}if(socket!=INVALID_SOCKET){dnf_epoll_forget_socket(fd,generation);int result=check(::closesocket(socket));if(reserved)::_close(fd);return result;}dnf_advisory_before_close(fd);return ::_close(fd);}
extern "C" int dnf_posix_close(int fd){return close(fd);}
extern "C" int read(int fd,void* b,unsigned n){if(is_socket(fd))return dnf_recv(fd,b,n,0);return ::_read(fd,b,n);}
extern "C" int write(int fd,const void* b,unsigned n){if(is_socket(fd))return dnf_send(fd,b,n,0);return ::_write(fd,b,n);}
extern "C" int dnf_posix_read(int fd,void* data,unsigned length){return read(fd,data,length);}
extern "C" int dnf_posix_write(int fd,const void* data,unsigned length){return write(fd,data,length);}
struct DnfIovec{void* base;size_t length;};
struct DnfMsgHdr{void* name;int name_length;DnfIovec* vectors;size_t vector_count;void* control;size_t control_length;int flags;};
static bool io_buffers(const DnfIovec* vectors,size_t n,std::vector<WSABUF>& result,size_t& total){
    if(n>1024||(!vectors&&n)){errno=EINVAL;return false;}total=0;result.resize(n);for(size_t i=0;i<n;++i){if(vectors[i].length>INT_MAX-total){errno=EINVAL;return false;}if(vectors[i].length&&!vectors[i].base){errno=EFAULT;return false;}total+=vectors[i].length;result[i].buf=static_cast<char*>(vectors[i].base);result[i].len=static_cast<ULONG>(vectors[i].length);}return true;
}
extern "C" int dnf_sendmsg(int fd,const DnfMsgHdr* message,int requested){
    if(!message){errno=EFAULT;return -1;}if(message->control_length){errno=ENOTSUP;return -1;}std::vector<WSABUF> buffers;size_t total;if(!io_buffers(message->vectors,message->vector_count,buffers,total))return -1;
    SocketOperation operation(fd,requested);if(operation.value==INVALID_SOCKET)return -1;DWORD sent=0;int result=check(WSASendTo(operation.value,buffers.data(),static_cast<DWORD>(buffers.size()),&sent,flags(requested)&~MSG_WAITALL,static_cast<const sockaddr*>(message->name),message->name_length,nullptr,nullptr));int returned=result<0?-1:static_cast<int>(sent);WriteProgress(operation,returned,total);return returned;
}
extern "C" int dnf_recvmsg(int fd,DnfMsgHdr* message,int requested){
    if(!message){errno=EFAULT;return -1;}if(message->control_length||(requested&0x20)){errno=ENOTSUP;return -1;}std::vector<WSABUF> buffers;size_t total;if(!io_buffers(message->vectors,message->vector_count,buffers,total))return -1;
    SocketOperation operation(fd,requested);if(operation.value==INVALID_SOCKET)return -1;DWORD received=0,native_flags=flags(requested);int result=WSARecvFrom(operation.value,buffers.data(),static_cast<DWORD>(buffers.size()),&received,&native_flags,static_cast<sockaddr*>(message->name),message->name?&message->name_length:nullptr,nullptr,nullptr);
    message->flags=0;message->control_length=0;if(result==SOCKET_ERROR&&WSAGetLastError()==WSAEMSGSIZE){message->flags|=0x20;ReadProgress(operation,static_cast<int>(received),true);return static_cast<int>(received);}if(check(result)<0){ReadProgress(operation,-1);return -1;}bool datagram=false;if(!received&&total){int kind=0,size=sizeof(kind);datagram=!::getsockopt(operation.value,SOL_SOCKET,SO_TYPE,reinterpret_cast<char*>(&kind),&size)&&kind==SOCK_DGRAM;}ReadProgress(operation,static_cast<int>(received),datagram);return static_cast<int>(received);
}
extern "C" int readv(int fd,const DnfIovec* vectors,int n){
    if(n<0){errno=EINVAL;return -1;}std::vector<WSABUF> buffers;size_t total;if(!io_buffers(vectors,n,buffers,total))return -1;if(!n)return 0;
    if(is_socket(fd)){DnfMsgHdr message{nullptr,0,const_cast<DnfIovec*>(vectors),static_cast<size_t>(n),nullptr,0,0};return dnf_recvmsg(fd,&message,0);}
    std::vector<char> flat(total);int result=read(fd,flat.data(),static_cast<unsigned>(total));if(result>0){size_t done=0;for(int i=0;i<n&&done<static_cast<size_t>(result);++i){size_t bytes=(std::min)(vectors[i].length,static_cast<size_t>(result)-done);std::memcpy(vectors[i].base,flat.data()+done,bytes);done+=bytes;}}return result;
}
extern "C" int writev(int fd,const DnfIovec* vectors,int n){
    if(n<0){errno=EINVAL;return -1;}std::vector<WSABUF> buffers;size_t total;if(!io_buffers(vectors,n,buffers,total))return -1;if(!n)return 0;
    if(is_socket(fd)){DnfMsgHdr message{nullptr,0,const_cast<DnfIovec*>(vectors),static_cast<size_t>(n),nullptr,0,0};return dnf_sendmsg(fd,&message,0);}
    std::vector<char> flat(total);size_t done=0;for(int i=0;i<n;++i){if(vectors[i].length)std::memcpy(flat.data()+done,vectors[i].base,vectors[i].length);done+=vectors[i].length;}return write(fd,flat.data(),static_cast<unsigned>(total));
}
extern "C" int open(const char* path,int f,...){
    auto mapped=dnf::platform::ServicePath(path);path=mapped.c_str();
    DWORD access=(f&2)?GENERIC_READ|GENERIC_WRITE:((f&1)?GENERIC_WRITE:GENERIC_READ);
    DWORD creation=(f&0x40)?((f&0x80)?CREATE_NEW:((f&0x200)?CREATE_ALWAYS:OPEN_ALWAYS)):((f&0x200)?TRUNCATE_EXISTING:OPEN_EXISTING);
    SECURITY_ATTRIBUTES attributes{sizeof(attributes),nullptr,(f&0x80000)?FALSE:TRUE};
    HANDLE handle=CreateFileA(path,access,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,&attributes,creation,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(handle==INVALID_HANDLE_VALUE){DWORD e=GetLastError();errno=(e==ERROR_FILE_NOT_FOUND||e==ERROR_PATH_NOT_FOUND)?ENOENT:((e==ERROR_FILE_EXISTS||e==ERROR_ALREADY_EXISTS)?EEXIST:EACCES);return -1;}
    int fd=::_open_osfhandle(reinterpret_cast<intptr_t>(handle),(f&3)|((f&0x400)?_O_APPEND:0)|O_BINARY);if(fd<0)CloseHandle(handle);else{std::lock_guard<std::mutex> guard(gate);file_flags[fd]=(f&3)|(f&(0x400|0x800));}return fd;}
extern "C" int fsync(int fd){return ::_commit(fd);}
extern "C" __attribute__((noreturn)) void __assert_fail(const char* test,const char* file,unsigned line,const char* function){std::fprintf(stderr,"Assertion failed: %s, file %s:%u, function %s\n",test,file,line,function);std::abort();}
extern "C" int ftruncate(int fd,long size){return ::_chsize(fd,size);}
extern "C" pid_t fork(){errno=ENOSYS;return -1;}
extern "C" pid_t setsid(){errno=ENOSYS;return -1;}
struct DnfFdSet {long bits[32];};
extern "C" int dnf_select(int nfds,DnfFdSet* rd,DnfFdSet* wr,DnfFdSet* er,const timeval* tv){
    if(nfds<0||nfds>1024){errno=EINVAL;return -1;}
    if(!rd&&!wr&&!er){Sleep(tv?static_cast<DWORD>(tv->tv_sec*1000+tv->tv_usec/1000):INFINITE);return 0;}
    DnfFdSet* sets[]={rd,wr,er};fd_set converted[3];std::map<SOCKET,int> ids;
    for(int j=0;j<3;++j){FD_ZERO(&converted[j]);if(sets[j])for(int id=0;id<nfds;++id)if(sets[j]->bits[id/32]&(1UL<<(id%32))){SOCKET s=native(id);if(s==INVALID_SOCKET)return -1;FD_SET(s,&converted[j]);ids[s]=id;}}
    timeval timeout;if(tv)timeout=*tv;int r=check(::select(0,rd?&converted[0]:nullptr,wr?&converted[1]:nullptr,er?&converted[2]:nullptr,tv?&timeout:nullptr));
    if(r>=0)for(int j=0;j<3;++j)if(sets[j]){std::memset(sets[j],0,sizeof(DnfFdSet));for(u_int i=0;i<converted[j].fd_count;++i){int id=ids[converted[j].fd_array[i]];sets[j]->bits[id/32]|=1UL<<(id%32);}}return r;
}
struct dnf_pollfd{int fd;short events,revents;};
extern "C" int dnf_poll(dnf_pollfd* p,unsigned long n,int timeout){std::vector<WSAPOLLFD> v(n);for(unsigned long i=0;i<n;++i){v[i].fd=native(p[i].fd);v[i].events=((p[i].events&1)?POLLIN:0)|((p[i].events&2)?POLLPRI:0)|((p[i].events&4)?POLLOUT:0);v[i].revents=0;}int r=check(WSAPoll(v.data(),n,timeout));for(unsigned long i=0;i<n;++i)p[i].revents=((v[i].revents&POLLIN)?1:0)|((v[i].revents&POLLPRI)?2:0)|((v[i].revents&POLLOUT)?4:0)|((v[i].revents&POLLERR)?8:0)|((v[i].revents&POLLHUP)?16:0)|((v[i].revents&POLLNVAL)?32:0);return r;}

extern "C" int sigaction(int sig,const struct sigaction* a,struct sigaction* old){if(sig<1||sig>=65){errno=EINVAL;return -1;}if(old)*old=handlers[sig];if(a)handlers[sig]=*a;return 0;}
extern "C" int sigemptyset(sigset_t* set){*set=0;return 0;}
extern "C" int sigaddset(sigset_t* set,int sig){if(sig<1||sig>32){errno=EINVAL;return -1;}*set|=1UL<<(sig-1);return 0;}
extern "C" void dnf_dispatch_signal(int sig){if(sig>0&&sig<65){auto h=handlers[sig].sa_handler;if(h&&h!=SIG_IGN)h(sig);}}
extern "C" sighandler_t dnf_signal(int sig,sighandler_t handler){if(sig<1||sig>=65){errno=EINVAL;return SIG_ERR;}auto previous=handlers[sig].sa_handler;handlers[sig].sa_handler=handler;return previous;}
extern "C" int kill(pid_t pid,int sig){if(pid<=0){errno=EINVAL;return -1;}HANDLE p=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);if(!p){errno=ESRCH;return -1;}bool alive=WaitForSingleObject(p,0)==WAIT_TIMEOUT;CloseHandle(p);if(!alive){errno=ESRCH;return -1;}if(!sig)return 0;
    std::wstring name=L"Local\\dnf-service-stop-"+std::to_wstring(pid);HANDLE event=OpenEventW(EVENT_MODIFY_STATE,FALSE,name.c_str());if(!event){errno=EPERM;return -1;}bool ok=SetEvent(event);CloseHandle(event);return ok?0:-1;}
extern "C" int getrlimit(int resource,void* out){unsigned long* p=static_cast<unsigned long*>(out);if(resource==7&&p){p[0]=descriptor_limit.load();p[1]=descriptor_hard_limit.load();return 0;}errno=ENOTSUP;return -1;}
extern "C" int setrlimit(int resource,const void* in){if(resource!=7||!in){errno=ENOTSUP;return -1;}auto p=static_cast<const unsigned long*>(in);if(p[0]>p[1]||p[1]>descriptor_hard_limit.load()){errno=EINVAL;return -1;}descriptor_hard_limit.store(p[1]);descriptor_limit.store(p[0]);return 0;}
extern "C" int backtrace(void** buffer,int size){return static_cast<int>(CaptureStackBackTrace(0,static_cast<DWORD>(size),buffer,nullptr));}
extern "C" char** backtrace_symbols(void* const* buffer,int size){size_t header=size*sizeof(char*);char** result=static_cast<char**>(std::malloc(header+size*32));if(!result)return nullptr;for(int i=0;i<size;++i){result[i]=reinterpret_cast<char*>(result)+header+i*32;std::snprintf(result[i],32,"%p",buffer[i]);}return result;}
extern "C" void backtrace_symbols_fd(void* const* buffer,int size,int fd){char** text=backtrace_symbols(buffer,size);if(!text)return;for(int i=0;i<size;++i){write(fd,text[i],std::strlen(text[i]));write(fd,"\n",1);}std::free(text);}
struct dnf_tms {clock_t user,system,children_user,children_system;};
extern "C" clock_t times(dnf_tms* result){FILETIME created,exited,kernel,user;if(!GetProcessTimes(GetCurrentProcess(),&created,&exited,&kernel,&user)){errno=EIO;return -1;}ULARGE_INTEGER k,u;k.LowPart=kernel.dwLowDateTime;k.HighPart=kernel.dwHighDateTime;u.LowPart=user.dwLowDateTime;u.HighPart=user.dwHighDateTime;if(result){result->user=static_cast<clock_t>(u.QuadPart/100000);result->system=static_cast<clock_t>(k.QuadPart/100000);result->children_user=result->children_system=0;}return static_cast<clock_t>(GetTickCount64()/10);}
struct DnfEncoding{UINT from,to;};
static UINT codepage(const char* name){std::string text=name?name:"";for(char& c:text)c=static_cast<char>(toupper(static_cast<unsigned char>(c)));
    if(text=="UTF-8"||text=="UTF8")return CP_UTF8;if(text=="GBK"||text=="CP936"||text=="GB2312")return 936;if(text=="BIG5"||text=="BIG-5"||text=="CP950")return 950;if(text=="CP949"||text=="EUC-KR")return 949;if(text=="SHIFT_JIS"||text=="CP932")return 932;if(text=="ASCII"||text=="US-ASCII")return 20127;if(text=="UTF-16LE"||text=="UCS-2LE")return 1200;return 0;}
extern "C" void* iconv_open(const char* to,const char* from){UINT a=codepage(from),b=codepage(to);if(!a||!b){errno=EINVAL;return reinterpret_cast<void*>(-1);}return new DnfEncoding{a,b};}
extern "C" int iconv_close(void* handle){if(!handle||handle==reinterpret_cast<void*>(-1)){errno=EBADF;return -1;}delete static_cast<DnfEncoding*>(handle);return 0;}
extern "C" size_t iconv(void* handle,char** input,size_t* available,char** output,size_t* remaining){
    if(!handle||handle==reinterpret_cast<void*>(-1)){errno=EBADF;return static_cast<size_t>(-1);}if(!input||!*input)return 0;if(!available||!output||!*output||!remaining){errno=EINVAL;return static_cast<size_t>(-1);}
    DnfEncoding* c=static_cast<DnfEncoding*>(handle);std::vector<wchar_t> wide;
    if(c->from==1200){if(*available%2){errno=EINVAL;return static_cast<size_t>(-1);}wide.resize(*available/2);std::memcpy(wide.data(),*input,*available);}
    else{int needed=MultiByteToWideChar(c->from,MB_ERR_INVALID_CHARS,*input,count(*available),nullptr,0);if(!needed&&*available){errno=EILSEQ;return static_cast<size_t>(-1);}wide.resize(needed);if(needed&&!MultiByteToWideChar(c->from,MB_ERR_INVALID_CHARS,*input,count(*available),wide.data(),needed)){errno=EILSEQ;return static_cast<size_t>(-1);}}
    std::vector<char> encoded;
    if(c->to==1200){encoded.resize(wide.size()*2);std::memcpy(encoded.data(),wide.data(),encoded.size());}
    else{BOOL substituted=FALSE;DWORD f=c->to==CP_UTF8?WC_ERR_INVALID_CHARS:WC_NO_BEST_FIT_CHARS;int needed=WideCharToMultiByte(c->to,f,wide.data(),count(wide.size()),nullptr,0,nullptr,c->to==CP_UTF8?nullptr:&substituted);if((!needed&&!wide.empty())||substituted){errno=EILSEQ;return static_cast<size_t>(-1);}encoded.resize(needed);if(needed&&!WideCharToMultiByte(c->to,f,wide.data(),count(wide.size()),encoded.data(),needed,nullptr,c->to==CP_UTF8?nullptr:&substituted)){errno=EILSEQ;return static_cast<size_t>(-1);}if(substituted){errno=EILSEQ;return static_cast<size_t>(-1);}}
    if(encoded.size()>*remaining){errno=E2BIG;return static_cast<size_t>(-1);}std::memcpy(*output,encoded.data(),encoded.size());*input+=*available;*available=0;*output+=encoded.size();*remaining-=encoded.size();return 0;
}
