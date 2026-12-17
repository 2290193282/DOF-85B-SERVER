#ifndef STUN_H_
#define STUN_H_
#include "udp.h"

struct Address
{
    unsigned short port;
    unsigned int ip;
};

#pragma pack(push, 1)
struct MSG_BINDING_RESPONSE
{
    unsigned char type;
    unsigned int ip;
    unsigned short port;
};
#pragma pack(pop)
static_assert(sizeof(MSG_BINDING_RESPONSE) == 7, "STUN wire response is seven bytes");

struct MSG_MTU_ECHO
{
    unsigned short recv_len;
};

bool msgProcess(Socket socket, char* recv, int len, Address& info);
void* stunProcess1(void* param);
void* stunProcess2(void* param);
void* stunProcess3(void* param);

#endif // STUN_H_
