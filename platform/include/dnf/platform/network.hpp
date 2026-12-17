#pragma once

#include <cerrno>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace dnf { namespace platform {
#ifdef _WIN32
// Signed, pointer-sized handles preserve INVALID_SOCKET without truncating
// 64-bit Windows SOCKETs into the legacy int descriptor fields.
typedef std::intptr_t Socket;
typedef int SocketLength;
typedef std::ptrdiff_t IoResult;
struct PollFd { Socket fd; short events; short revents; };
inline int SocketErrno(int code) {
    switch (code) {
    case WSAEWOULDBLOCK: return EWOULDBLOCK;
    case WSAEINPROGRESS: case WSAEALREADY: return EINPROGRESS;
    case WSAEINTR: return EINTR;
    case WSAECONNRESET: return ECONNRESET;
    case WSAECONNREFUSED: return ECONNREFUSED;
    case WSAETIMEDOUT: return ETIMEDOUT;
    case WSAEADDRINUSE: return EADDRINUSE;
    case WSAENOTSOCK: return EBADF;
    case WSAEACCES: return EACCES;
    case WSAEMSGSIZE: return EMSGSIZE;
    default: return EIO;
    }
}
inline int Check(int result) {
    if (result == SOCKET_ERROR) errno = SocketErrno(WSAGetLastError());
    return result;
}
inline void InitializeNetwork() {
    struct Runtime {
        Runtime() { WSADATA data; if (WSAStartup(MAKEWORD(2, 2), &data))
            throw std::runtime_error("WSAStartup failed"); }
        ~Runtime() { WSACleanup(); }
    };
    static Runtime runtime;
    (void)runtime;
}
inline Socket OpenSocket(int family, int type, int protocol) {
    InitializeNetwork();
    SOCKET value = ::socket(family, type, protocol);
    if (value == INVALID_SOCKET) errno = SocketErrno(WSAGetLastError());
    return static_cast<Socket>(value);
}
inline int CloseSocket(Socket fd) { return Check(::closesocket(static_cast<SOCKET>(fd))); }
inline bool NonBlocking(Socket fd) { u_long on = 1; return Check(::ioctlsocket(fd, FIONBIO, &on)) == 0; }
inline int Connect(Socket fd, const sockaddr* address, SocketLength size) {
    int result = Check(::connect(fd, address, size));
    // Winsock reports an asynchronous connect as WSAEWOULDBLOCK.
    if (result < 0 && errno == EWOULDBLOCK) errno = EINPROGRESS;
    return result;
}
inline int Bind(Socket fd, const sockaddr* address, SocketLength size) { return Check(::bind(fd, address, size)); }
inline int Listen(Socket fd, int backlog) { return Check(::listen(fd, backlog)); }
inline Socket Accept(Socket fd, sockaddr* address, SocketLength* size) {
    SOCKET value = ::accept(fd, address, size);
    if (value == INVALID_SOCKET) errno = SocketErrno(WSAGetLastError());
    return static_cast<Socket>(value);
}
inline int SetOption(Socket fd, int level, int option, const void* value, SocketLength size) {
    // Windows SO_REUSEADDR allows another server to take an active port.
    // The daemons need exclusive listeners, as with Linux's bound sockets.
    if (level == SOL_SOCKET && option == SO_REUSEADDR) option = SO_EXCLUSIVEADDRUSE;
    return Check(::setsockopt(fd, level, option, static_cast<const char*>(value), size));
}
inline int GetOption(Socket fd, int level, int option, void* value, SocketLength* size) {
    int result = Check(::getsockopt(fd, level, option, static_cast<char*>(value), size));
    if (!result && option == SO_ERROR && *static_cast<int*>(value))
        *static_cast<int*>(value) = SocketErrno(*static_cast<int*>(value));
    return result;
}
inline int IoSize(std::size_t size) { return static_cast<int>(size > INT_MAX ? INT_MAX : size); }
inline IoResult Send(Socket fd, const void* data, std::size_t size, int flags) {
    return Check(::send(fd, static_cast<const char*>(data), IoSize(size), flags));
}
inline IoResult Receive(Socket fd, void* data, std::size_t size, int flags) {
    return Check(::recv(fd, static_cast<char*>(data), IoSize(size), flags));
}
inline IoResult SendTo(Socket fd, const void* data, std::size_t size, int flags,
                       const sockaddr* peer, SocketLength length) {
    return Check(::sendto(fd, static_cast<const char*>(data), IoSize(size), flags, peer, length));
}
inline IoResult ReceiveFrom(Socket fd, void* data, std::size_t size, int flags,
                            sockaddr* peer, SocketLength* length) {
    return Check(::recvfrom(fd, static_cast<char*>(data), IoSize(size), flags, peer, length));
}
inline int Poll(PollFd* items, std::size_t count, int timeout) {
    std::vector<WSAPOLLFD> native(count);
    for (std::size_t i = 0; i < count; ++i) {
        native[i].fd = items[i].fd; native[i].events = items[i].events; native[i].revents = 0;
    }
    int result = Check(::WSAPoll(native.data(), static_cast<ULONG>(count), timeout));
    for (std::size_t i = 0; i < count; ++i) items[i].revents = native[i].revents;
    return result;
}
const int NoSignal = 0;
#else
typedef int Socket;
typedef socklen_t SocketLength;
typedef ssize_t IoResult;
typedef pollfd PollFd;
inline void InitializeNetwork() {}
inline Socket OpenSocket(int family, int type, int protocol) { return ::socket(family, type, protocol); }
inline int CloseSocket(Socket fd) { return ::close(fd); }
inline bool NonBlocking(Socket fd) {
    int flags = ::fcntl(fd, F_GETFL, 0);
    return flags >= 0 && ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}
inline int Connect(Socket fd, const sockaddr* address, SocketLength size) { return ::connect(fd, address, size); }
inline int Bind(Socket fd, const sockaddr* address, SocketLength size) { return ::bind(fd, address, size); }
inline int Listen(Socket fd, int backlog) { return ::listen(fd, backlog); }
inline Socket Accept(Socket fd, sockaddr* address, SocketLength* size) { return ::accept(fd, address, size); }
inline int SetOption(Socket fd, int level, int option, const void* value, SocketLength size) { return ::setsockopt(fd, level, option, value, size); }
inline int GetOption(Socket fd, int level, int option, void* value, SocketLength* size) { return ::getsockopt(fd, level, option, value, size); }
inline IoResult Send(Socket fd, const void* data, std::size_t size, int flags) { return ::send(fd, data, size, flags); }
inline IoResult Receive(Socket fd, void* data, std::size_t size, int flags) { return ::recv(fd, data, size, flags); }
inline IoResult SendTo(Socket fd, const void* data, std::size_t size, int flags, const sockaddr* peer, SocketLength length) { return ::sendto(fd, data, size, flags, peer, length); }
inline IoResult ReceiveFrom(Socket fd, void* data, std::size_t size, int flags, sockaddr* peer, SocketLength* length) { return ::recvfrom(fd, data, size, flags, peer, length); }
inline int Poll(PollFd* items, std::size_t count, int timeout) { return ::poll(items, count, timeout); }
const int NoSignal = MSG_NOSIGNAL;
#endif
} }
