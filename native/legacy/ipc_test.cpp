#include <windows.h>
#include <sys/mman.h>
#include <sys/shm.h>
#include <sys/sem.h>
#include <sys/file.h>
#include <sys/epoll.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <cerrno>
#include <cstdint>
extern "C" int dnf_socket_identity(int,std::uint64_t*,std::uint64_t*);

static unsigned checks=0;
static HANDLE finished;
static DWORD WINAPI deadline(void*){if(WaitForSingleObject(finished,25000)==WAIT_TIMEOUT)ExitProcess(3);return 0;}
static bool check(bool ok,const char* label){++checks;if(!ok)std::fprintf(stderr,"IPC check %u: %s errno=%d win=%lu\n",checks,label,errno,GetLastError());return ok;}
static bool child(const std::string& arguments){
    char filename[32768];DWORD n=GetModuleFileNameA(nullptr,filename,sizeof(filename));if(!n||n>=sizeof(filename))return false;
    std::string command="\""+std::string(filename)+"\" --child "+arguments;std::vector<char> buffer(command.begin(),command.end());buffer.push_back(0);STARTUPINFOA startup{};startup.cb=sizeof(startup);PROCESS_INFORMATION process{};
    if(!CreateProcessA(filename,buffer.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&process))return false;CloseHandle(process.hThread);
    DWORD wait=WaitForSingleObject(process.hProcess,10000),status=1;if(wait==WAIT_OBJECT_0)GetExitCodeProcess(process.hProcess,&status);else TerminateProcess(process.hProcess,3);CloseHandle(process.hProcess);if(status)std::fprintf(stderr,"child '%s' exit=%lu\n",arguments.c_str(),status);return status==0;
}
struct FileRange{short type,origin;long start,length,pid;};
static int run_child(int argc,char** argv){
    if(argc<3)return 2;std::string mode=argv[2];
    if(mode=="sysv"||mode=="sysv-crash"){int id=std::atoi(argv[3]);auto p=static_cast<unsigned*>(shmat(id,nullptr,0));if(p==reinterpret_cast<void*>(-1)||p[0]!=0x12345678u)return 1;p[1]=0x87654321u;return mode=="sysv-crash"?0:shmdt(p);}
    if(mode=="posix"){int fd=shm_open("/dnf-posix-test",O_RDWR,0600);if(fd<0)return 1;auto p=static_cast<unsigned*>(mmap(nullptr,8192,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0));close(fd);if(p==MAP_FAILED||p[0]!=0x10203040u)return 1;p[1]=0x50607080u;return munmap(p,8192);}
    if(mode=="undo"){int id=std::atoi(argv[3]);sembuf operation{0,-1,SEM_UNDO};return semop(id,&operation,1);}
    if(mode=="record-busy"||mode=="record-free"||mode=="flock-busy"||mode=="flock-free"){
        int fd=open("advisory-test.dat",O_RDWR);if(fd<0)return 1;FileRange range{1,0,0,0,0};int result=mode.compare(0,6,"flock-")==0?flock(fd,LOCK_EX|LOCK_NB):fcntl(fd,6,&range);int error=errno;close(fd);bool busy=mode.find("busy")!=std::string::npos;return busy?(result==-1&&error==EAGAIN?0:1):(result==0?0:1);
    }return 2;
}
static bool shared_memory(){
    int id=shmget(0x1234,8192,IPC_CREAT|IPC_EXCL|0600);if(!check(id>0,"create SysV segment"))return false;
    auto old=static_cast<unsigned*>(shmat(id,nullptr,0));if(!check(old!=reinterpret_cast<void*>(-1),"attach SysV"))return false;old[0]=0x12345678u;
    shmid_ds state{};if(!check(shmctl(id,IPC_STAT,&state)==0&&state.shm_segsz==8192&&state.shm_nattch==1,"SysV metadata ABI and attach count"))return false;
    if(!check(child("sysv "+std::to_string(id)),"cross-process SysV read/write")||!check(old[1]==0x87654321u,"SysV shared bytes"))return false;
    if(!check(child("sysv-crash "+std::to_string(id)),"child exits with attached view")||!check(shmctl(id,IPC_STAT,&state)==0&&state.shm_nattch==1,"dead process attachments reaped"))return false;
    if(!check(shmctl(id,IPC_RMID,nullptr)==0,"remove old key"))return false;int newer=shmget(0x1234,8192,IPC_CREAT|IPC_EXCL|0600);auto fresh=static_cast<unsigned*>(shmat(newer,nullptr,0));
    if(!check(newer>0&&newer!=id&&fresh!=reinterpret_cast<void*>(-1)&&fresh[0]==0&&old[0]==0x12345678u,"removed mapping survives new key generation"))return false;
    if(!check(shmdt(old)==0&&shmctl(newer,IPC_RMID,nullptr)==0&&shmdt(fresh)==0,"SysV detach/remove cleanup"))return false;
    int fd=shm_open("/dnf-posix-test",O_RDWR|O_CREAT|O_EXCL,0600);if(!check(fd>=0&&ftruncate(fd,8192)==0,"create persistent POSIX shm"))return false;
    auto view=static_cast<unsigned*>(mmap(nullptr,8192,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0));close(fd);if(!check(view!=MAP_FAILED,"map POSIX object"))return false;view[0]=0x10203040u;
    fd=shm_open("/dnf-posix-test",O_CREAT|O_RDWR,0600);if(!check(fd>=0,"open-or-create preserves an existing mapped POSIX object"))return false;close(fd);
    if(!check(child("posix"),"cross-process POSIX view")||!check(view[1]==0x50607080u,"POSIX shared bytes"))return false;
    if(!check(shm_unlink("/dnf-posix-test")==0,"unlink mapped POSIX name"))return false;fd=shm_open("/dnf-posix-test",O_RDWR|O_CREAT|O_EXCL,0600);if(!check(fd>=0&&ftruncate(fd,8192)==0,"recreate POSIX name"))return false;
    auto second=static_cast<unsigned*>(mmap(nullptr,8192,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0));close(fd);if(!check(second!=MAP_FAILED&&second[0]==0&&view[0]==0x10203040u,"POSIX old/new generations independent"))return false;
    return check(munmap(second,8192)==0&&munmap(view,8192)==0&&shm_unlink("/dnf-posix-test")==0,"POSIX cleanup");
}
static bool semaphores(){
    int id=semget(0x2345,2,IPC_CREAT|IPC_EXCL|0600);if(!check(id>0&&semctl(id,0,GETVAL)==0,"SysV semaphore starts at zero"))return false;
    if(!check(semctl(id,0,SETVAL,1)==0,"set semaphore"))return false;sembuf transaction[]={{0,-1,0},{1,-1,IPC_NOWAIT}};
    if(!check(semop(id,transaction,2)==-1&&errno==EAGAIN&&semctl(id,0,GETVAL)==1,"multi-operation failure is atomic"))return false;
    if(!check(child("undo "+std::to_string(id)),"child takes SEM_UNDO mutex")||!check(semctl(id,0,GETVAL)==1,"SEM_UNDO restored after process exits"))return false;
    sembuf take{0,-1,IPC_NOWAIT},again{0,-1,IPC_NOWAIT},release{0,1,0};
    if(!check(semop(id,&take,1)==0&&semop(id,&again,1)==-1&&errno==EAGAIN&&semop(id,&release,1)==0,"semaphore exclusion and release"))return false;
    return check(semctl(id,0,IPC_RMID)==0,"semaphore cleanup");
}
static bool advisory(){
    int fd=open("advisory-test.dat",O_CREAT|O_TRUNC|O_RDWR,0600);if(!check(fd>=0,"open advisory data file"))return false;
    if(!check(fcntl(fd,2,1)==0&&fcntl(fd,1)==1,"real close-on-exec handle state"))return false;
    FileRange range{0,0,0,0,0};if(!check(fcntl(fd,7,&range)==0,"process advisory read lock"))return false;
    int second=open("advisory-test.dat",O_RDWR);if(!check(second>=0&&ftruncate(second,8192)==0,"advisory lock permits second-handle resize"))return false;
    if(!check(child("record-busy"),"other process excluded by record lock"))return false;
    close(second);if(!check(child("record-free"),"closing any same-file fd releases process record locks"))return false;
    if(!check(flock(fd,LOCK_EX|LOCK_NB)==0&&flock(fd,LOCK_EX|LOCK_NB)==0,"file-description lock and repeat"))return false;
    if(!check(child("flock-busy"),"cross-process flock exclusion")||!check(flock(fd,LOCK_UN)==0&&child("flock-free"),"flock unlock and acquire"))return false;
    close(fd);std::remove("advisory-test.dat");return true;
}
static bool descriptors(){
    std::vector<int> sockets;for(unsigned i=0;i<4096;++i){int fd=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);if(fd<0){for(int p:sockets)close(p);return check(false,"4096 sockets exceed CRT descriptor cap");}sockets.push_back(fd);}int receiver=sockets.back(),sender=sockets.front();
    if(!check(receiver>=2048,"high descriptor namespace"))return false;sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);socklen_t length=sizeof(address);
    if(!check(bind(receiver,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0&&getsockname(receiver,reinterpret_cast<sockaddr*>(&address),&length)==0,"bind high UDP descriptor"))return false;char data[8];
    if(!check(recv(receiver,data,sizeof(data),MSG_DONTWAIT)==-1&&errno==EAGAIN&&fcntl(receiver,F_GETFL)==0,"per-call nonblocking preserves blocking mode"))return false;
    iovec send_buffers[]={{const_cast<char*>("ab"),2},{const_cast<char*>("cde"),3}};msghdr message{};message.msg_name=&address;message.msg_namelen=sizeof(address);message.msg_iov=send_buffers;message.msg_iovlen=2;
    if(!check(sendmsg(sender,&message,MSG_NOSIGNAL|MSG_WAITALL)==5,"scatter datagram send"))return false;
    pollfd ready{receiver,POLLIN,0};if(!check(poll(&ready,1,1000)==1,"poll high descriptor"))return false;
    iovec receive_buffers[]={{data,2},{data+2,3}};msghdr received{};received.msg_iov=receive_buffers;received.msg_iovlen=2;
    if(!check(recvmsg(receiver,&received,MSG_DONTWAIT)==5&&std::memcmp(data,"abcde",5)==0,"gather receive exact bytes"))return false;
    for(int fd:sockets)close(fd);return true;
}
static bool edge_events(){
    int receiver=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP),sender=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP),queue=epoll_create(1);if(!check(receiver>=0&&sender>=0&&queue>=0,"edge test descriptors"))return false;sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);socklen_t length=sizeof(address);if(!check(bind(receiver,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0&&getsockname(receiver,reinterpret_cast<sockaddr*>(&address),&length)==0,"edge UDP bind"))return false;
    epoll_event interest{};interest.events=EPOLLIN|EPOLLOUT|EPOLLET;interest.data.u64=0xabcdef0123456789ull;epoll_event event{};if(!check(epoll_ctl(queue,EPOLL_CTL_ADD,receiver,&interest)==0,"register edge readiness")||!check(epoll_wait(queue,&event,1,1000)==1&&(event.events&EPOLLOUT)&&event.data.u64==interest.data.u64,"initial writable edge and opaque data")||!check(epoll_wait(queue,&event,1,0)==0,"writable edge does not spin"))return false;
    char bytes[8]{};for(unsigned round=0;round<3;++round){if(!check(sendto(sender,"edge",4,0,reinterpret_cast<sockaddr*>(&address),sizeof(address))==4,"edge UDP send")||!check(epoll_wait(queue,&event,1,1000)==1&&(event.events&EPOLLIN)&&!(event.events&EPOLLOUT),"new readable edge without repeated writable")||!check(recv(receiver,bytes,4,MSG_DONTWAIT)==4&&std::memcmp(bytes,"edge",4)==0,"exact-size read observes empty transition")||!check(epoll_wait(queue,&event,1,0)==0,"no duplicate edge after drain"))return false;}
    interest.events=EPOLLIN|EPOLLET|EPOLLONESHOT;if(!check(epoll_ctl(queue,EPOLL_CTL_MOD,receiver,&interest)==0,"edge one-shot rearm"))return false;
    if(!check(sendto(sender,"one",3,0,reinterpret_cast<sockaddr*>(&address),sizeof(address))==3&&epoll_wait(queue,&event,1,1000)==1&&recv(receiver,bytes,sizeof(bytes),MSG_DONTWAIT)==3,"one-shot first read"))return false;
    if(!check(sendto(sender,"two",3,0,reinterpret_cast<sockaddr*>(&address),sizeof(address))==3&&epoll_wait(queue,&event,1,30)==0,"one-shot stays disabled after IO")||!check(epoll_ctl(queue,EPOLL_CTL_MOD,receiver,&interest)==0&&epoll_wait(queue,&event,1,1000)==1&&recv(receiver,bytes,sizeof(bytes),MSG_DONTWAIT)==3,"explicit one-shot MOD restores readiness"))return false;
    close(receiver);close(sender);close(queue);return true;
}
static bool tcp_edges_and_identity(){
    int listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP),writer=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP),queue=epoll_create(1);
    sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);socklen_t length=sizeof(address);
    if(!check(listener>=0&&writer>=0&&queue>=0&&bind(listener,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0&&getsockname(listener,reinterpret_cast<sockaddr*>(&address),&length)==0&&listen(listener,1)==0&&connect(writer,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0,"create real TCP edge pair"))return false;
    int reader=accept(listener,nullptr,nullptr);int buffer_size=4096;
    if(!check(reader>=0&&fcntl(writer,F_SETFL,O_NONBLOCK)==0&&fcntl(reader,F_SETFL,O_NONBLOCK)==0&&setsockopt(writer,SOL_SOCKET,SO_SNDBUF,&buffer_size,sizeof(buffer_size))==0,"nonblocking TCP and bounded send buffer"))return false;
    epoll_event interest{};interest.events=EPOLLOUT|EPOLLET;interest.data.u64=0x123456789abcdef0ull;epoll_event event{};
    if(!check(epoll_ctl(queue,EPOLL_CTL_ADD,writer,&interest)==0&&epoll_wait(queue,&event,1,1000)==1&&(event.events&EPOLLOUT),"TCP initial writable edge"))return false;
    char bytes[65536]{};size_t sent=0;bool blocked=false;
    for(unsigned attempt=0;attempt<4096;++attempt){int n=send(writer,bytes,sizeof(bytes),MSG_NOSIGNAL);if(n<0){blocked=errno==EAGAIN;break;}sent+=n;}
    if(!check(blocked&&sent>0,"TCP reaches real send backpressure"))return false;
    size_t received=0;DWORD deadline_tick=GetTickCount()+5000;
    while(received<sent&&static_cast<LONG>(deadline_tick-GetTickCount())>0){int n=recv(reader,bytes,sizeof(bytes),0);if(n>0)received+=n;else if(n<0&&errno!=EAGAIN)return check(false,"TCP drain error");else Sleep(1);}
    if(!check(received==sent,"drain every accepted TCP byte")||!check(epoll_wait(queue,&event,1,2000)==1&&(event.events&EPOLLOUT)&&event.data.u64==interest.data.u64,"writable edge returns after backpressure")||!check(epoll_wait(queue,&event,1,30)==0,"TCP writable does not spin"))return false;
    std::uint64_t old_device=0,old_id=0,new_device=0,new_id=0;
    if(!check(dnf_socket_identity(writer,&old_device,&old_id)==0,"capture socket allocation identity"))return false;
    int old_fd=writer;close(writer);writer=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if(!check(writer==old_fd&&dnf_socket_identity(writer,&new_device,&new_id)==0&&new_device==old_device&&new_id!=old_id,"reused descriptor has a distinct socket identity")||!check(epoll_wait(queue,&event,1,30)==0,"closed registration never targets reused descriptor"))return false;
    interest.events=EPOLLIN|EPOLLET;interest.data.u64=0xfeedbeef;
    if(!check(epoll_ctl(queue,EPOLL_CTL_ADD,reader,&interest)==0&&epoll_wait(queue,&event,1,1000)==1&&(event.events&EPOLLIN)&&recv(reader,bytes,sizeof(bytes),0)==0,"TCP FIN produces readable EOF after peer close"))return false;
    close(writer);close(reader);close(listener);close(queue);return true;
}
int main(int argc,char** argv){
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);if(argc>1&&std::strcmp(argv[1],"--child")==0)return run_child(argc,argv);
    std::string name="dnf-ipc-test-"+std::to_string(GetCurrentProcessId())+"-"+std::to_string(GetTickCount64());SetEnvironmentVariableA("DNF_IPC_NAMESPACE",name.c_str());finished=CreateEventW(nullptr,TRUE,FALSE,nullptr);HANDLE watcher=CreateThread(nullptr,0,deadline,nullptr,0,nullptr);
    bool ok=shared_memory()&&semaphores()&&advisory()&&descriptors()&&edge_events()&&tcp_edges_and_identity();SetEvent(finished);WaitForSingleObject(watcher,INFINITE);CloseHandle(watcher);CloseHandle(finished);if(ok)std::printf("Real Windows IPC/process/descriptor checks passed: %u\n",checks);return ok?0:1;
}
