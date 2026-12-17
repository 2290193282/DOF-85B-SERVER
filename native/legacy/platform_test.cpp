#include <sys/epoll.h>
#include <iconv.h>
#include <chrono>
#include <iostream>
#include <stdexcept>
static void need(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}
int main(){try{
    static_assert(sizeof(pthread_mutex_t)==24,"i386 mutex");
    static_assert(sizeof(fd_set)==128,"i386 fd_set");
    static_assert(sizeof(epoll_event)==12,"i386 epoll event");
    pthread_mutex_t mutex;need(pthread_mutex_init(&mutex,nullptr)==0,"mutex init");int shared=0;
    auto increment=[&](){for(int i=0;i<20000;++i){pthread_mutex_lock(&mutex);++shared;pthread_mutex_unlock(&mutex);}};
    std::thread a(increment),b(increment);a.join();b.join();need(shared==40000,"real mutual exclusion");pthread_mutex_destroy(&mutex);
    auto began=std::chrono::steady_clock::now();timeval delay{0,40000};need(select(0,nullptr,nullptr,nullptr,&delay)==0,"empty select sleep");
    need(std::chrono::steady_clock::now()-began>=std::chrono::milliseconds(30),"select timer elapsed");
    int receiver=socket(AF_INET,SOCK_DGRAM,0),sender=socket(AF_INET,SOCK_DGRAM,0);need(receiver>=0&&sender>=0,"socket IDs");need(receiver<1024,"descriptor bitset range");
    sockaddr_in address{};address.sin_family=AF_INET;address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    need(bind(receiver,reinterpret_cast<sockaddr*>(&address),sizeof(address))==0,"UDP bind");socklen_t len=sizeof(address);
    need(getsockname(receiver,reinterpret_cast<sockaddr*>(&address),&len)==0,"bound port");
    need(fcntl(receiver,F_SETFL,O_NONBLOCK)==0,"nonblocking");char data[8]{};
    need(recv(receiver,data,sizeof(data),0)==-1&&errno==11,"Linux EAGAIN value");
    int reactor=epoll_create(4);need(reactor>=0,"native epoll create");epoll_event watch{};watch.events=EPOLLIN;watch.data.u64=0x1122334455667788ULL;
    need(epoll_ctl(reactor,EPOLL_CTL_ADD,receiver,&watch)==0,"epoll register");
    need(sendto(sender,"12345678",8,0,reinterpret_cast<sockaddr*>(&address),len)==8,"UDP bytes sent");
    epoll_event event{};need(epoll_wait(reactor,&event,1,2000)==1&&event.data.u64==watch.data.u64,"IOCP event and 64-bit payload");
    pollfd item{receiver,POLLIN,0};need(poll(&item,1,1000)==1&&(item.revents&POLLIN),"POSIX poll masks");
    fd_set readable;FD_ZERO(&readable);FD_SET(receiver,&readable);timeval timeout{1,0};
    need(select(receiver+1,&readable,nullptr,nullptr,&timeout)==1&&FD_ISSET(receiver,&readable),"Linux fd_set bit masks");
    need(recv(receiver,data,8,0)==8&&!memcmp(data,"12345678",8),"datagram payload unchanged");close(reactor);close(receiver);close(sender);
    iconv_t encoding=iconv_open("GBK","UTF-8");need(encoding!=(iconv_t)-1,"encoding open");
    char input_bytes[]="\xe4\xb8\xad\xe6\x96\x87";char result[32]{};char* input=input_bytes;char* out=result;size_t in_size=6,out_size=32;
    need(iconv(encoding,&input,&in_size,&out,&out_size)==0&&in_size==0&&out-result==4&&!memcmp(result,"\xd6\xd0\xce\xc4",4),"UTF8/GBK exact bytes");iconv_close(encoding);
    std::cout<<"legacy ABI, real pthread, TCP/IP descriptors, select, poll, IOCP epoll, GBK: PASS\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<" errno="<<errno<<'\n';return 1;}}
