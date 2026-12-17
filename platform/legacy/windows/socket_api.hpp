#pragma once
// Rename native Winsock declarations while including its types. Application
// free functions below use POSIX signatures and int descriptor IDs. Member
// names such as object.connect() are never changed by preprocessor macros.
#define socket dnf_native_socket
#define bind dnf_native_bind
#define connect dnf_native_connect
#define listen dnf_native_listen
#define accept dnf_native_accept
#define send dnf_native_send
#define recv dnf_native_recv
#define sendto dnf_native_sendto
#define recvfrom dnf_native_recvfrom
#define setsockopt dnf_native_setsockopt
#define getsockopt dnf_native_getsockopt
#define getsockname dnf_native_getsockname
#define getpeername dnf_native_getpeername
#define shutdown dnf_native_shutdown
#define select dnf_native_select
#define pollfd dnf_native_pollfd
#define fd_set dnf_native_fd_set
#define SOCKET dnf_native_SOCKET
#include <winsock2.h>
#include <ws2tcpip.h>
#undef socket
#undef bind
#undef connect
#undef listen
#undef accept
#undef send
#undef recv
#undef sendto
#undef recvfrom
#undef setsockopt
#undef getsockopt
#undef getsockname
#undef getpeername
#undef shutdown
#undef select
#undef pollfd
#undef fd_set
#undef SOCKET
#include <sys/types.h>
#include <stdint.h>
#include <sys/uio.h>
#define DNF_C_SYMBOL_(x) #x
#define DNF_C_SYMBOL(x) DNF_C_SYMBOL_(x)
#define DNF_LINK(name) __asm__(DNF_C_SYMBOL(__USER_LABEL_PREFIX__) "dnf_" #name)
typedef unsigned int dnf_socklen_t;
#define socklen_t dnf_socklen_t
typedef int SOCKET;
struct msghdr {
    void* msg_name;
    socklen_t msg_namelen;
    iovec* msg_iov;
    size_t msg_iovlen;
    void* msg_control;
    size_t msg_controllen;
    int msg_flags;
};
typedef long __fd_mask;
struct fd_set { long fds_bits[32]; };
#define __FDS_BITS(p) ((p)->fds_bits)
#undef FD_SET
#undef FD_CLR
#undef FD_ZERO
#undef FD_ISSET
#define FD_ZERO(p) (std::memset((p),0,sizeof(*(p))))
#define FD_SET(fd,p) ((p)->fds_bits[(fd)/32] |= (1UL<<((fd)%32)))
#define FD_CLR(fd,p) ((p)->fds_bits[(fd)/32] &= ~(1UL<<((fd)%32)))
#define FD_ISSET(fd,p) (((p)->fds_bits[(fd)/32] & (1UL<<((fd)%32)))!=0)
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0x4000
#endif
#undef MSG_WAITALL
#define MSG_WAITALL 0x100
#ifndef MSG_DONTWAIT
#define MSG_DONTWAIT 0x40
#endif
#define SHUT_RD 0
#define SHUT_WR 1
#define SHUT_RDWR 2
struct pollfd { int fd; short events; short revents; };
#undef POLLIN
#undef POLLPRI
#undef POLLOUT
#undef POLLERR
#undef POLLHUP
#undef POLLNVAL
#define POLLIN 1
#define POLLPRI 2
#define POLLOUT 4
#define POLLERR 8
#define POLLHUP 16
#define POLLNVAL 32
typedef unsigned long nfds_t;
extern "C" {
int socket(int,int,int) DNF_LINK(socket);
int bind(int,const sockaddr*,socklen_t) DNF_LINK(bind);
int connect(int,const sockaddr*,socklen_t) DNF_LINK(connect);
int listen(int,int) DNF_LINK(listen);
int accept(int,sockaddr*,socklen_t*) DNF_LINK(accept);
ssize_t send(int,const void*,size_t,int) DNF_LINK(send);
ssize_t recv(int,void*,size_t,int) DNF_LINK(recv);
ssize_t sendto(int,const void*,size_t,int,const sockaddr*,socklen_t) DNF_LINK(sendto);
ssize_t recvfrom(int,void*,size_t,int,sockaddr*,socklen_t*) DNF_LINK(recvfrom);
int setsockopt(int,int,int,const void*,socklen_t) DNF_LINK(setsockopt);
int getsockopt(int,int,int,void*,socklen_t*) DNF_LINK(getsockopt);
int getsockname(int,sockaddr*,socklen_t*) DNF_LINK(getsockname);
int getpeername(int,sockaddr*,socklen_t*) DNF_LINK(getpeername);
int shutdown(int,int) DNF_LINK(shutdown);
int select(int,fd_set*,fd_set*,fd_set*,const timeval*) DNF_LINK(select);
int poll(pollfd*,nfds_t,int) DNF_LINK(poll);
ssize_t sendmsg(int,const msghdr*,int) DNF_LINK(sendmsg);
ssize_t recvmsg(int,msghdr*,int) DNF_LINK(recvmsg);
}
