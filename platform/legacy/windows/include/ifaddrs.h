#pragma once
struct sockaddr;
struct ifaddrs {
    struct ifaddrs* ifa_next;
    char* ifa_name;
    unsigned ifa_flags;
    struct sockaddr* ifa_addr;
    struct sockaddr* ifa_netmask;
    union {struct sockaddr* broadaddr;struct sockaddr* dstaddr;} ifa_ifu;
    void* ifa_data;
};
#define ifa_broadaddr ifa_ifu.broadaddr
#define ifa_dstaddr ifa_ifu.dstaddr
#ifdef __cplusplus
extern "C" {
#endif
int getifaddrs(struct ifaddrs**);
void freeifaddrs(struct ifaddrs*);
#ifdef __cplusplus
}
#endif
