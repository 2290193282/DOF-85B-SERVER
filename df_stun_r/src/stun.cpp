#include <iostream>
#include <stdio.h>
#include <string.h>

#include "stun.h"
#include "udp.h"

extern Socket socketRealIp_;
extern Socket socketNat_;
extern Socket socketPortResctric_;

void* stunProcess1(void* param)
{
    char recv_buf[8];
    int recv_byte;
    Address source;

    std::cout << "Create Thread1 RealIP Socket: " << socketRealIp_ << std::endl;

    while (true)
    {
        recv_byte = 8;
        memset(&source, 0, sizeof(source));
        memset(recv_buf, 0, sizeof(recv_buf));

        if (getMessage(socketRealIp_, recv_buf, &recv_byte, &source.ip, &source.port))
        {
            msgProcess(socketRealIp_, recv_buf, recv_byte, source);
        }
    }
}

void* stunProcess2(void* param)
{
    char recv_buf[8];
    int recv_byte;
    Address source;

    std::cout << "Create Thread2 NAT Socket: " << socketNat_ << std::endl;

    while (true)
    {
        recv_byte = 8;
        memset(&source, 0, sizeof(source));
        memset(recv_buf, 0, sizeof(recv_buf));

        if (getMessage(socketNat_, recv_buf, &recv_byte, &source.ip, &source.port))
        {
            msgProcess(socketNat_, recv_buf, recv_byte, source);
        }
    }
}

void* stunProcess3(void* param)
{
    char recv_buf[1500];
    int recv_byte;
    Address source;

    std::cout << "Create Thread3 MTU_CHECKER Socket: " << socketPortResctric_ << std::endl;

    while (true)
    {
        recv_byte = 1500;
        memset(&source, 0, sizeof(source));
        memset(recv_buf, 0, 1500);

        if (getMessage(socketPortResctric_, recv_buf, &recv_byte, &source.ip, &source.port))
        {
            MSG_MTU_ECHO pck;
            pck.recv_len = recv_byte;
            sendMessage(socketPortResctric_, (char*)&pck, 2, source.ip, source.port);
        }
    }
}

bool msgProcess(Socket socket, char* recv, int len, Address& info)
{
    switch (recv[0])
    {
    case 1:
        {
            MSG_BINDING_RESPONSE pk_send;
            pk_send.type = 2;
            pk_send.ip = info.ip;
            pk_send.port = info.port;
            if (!sendMessage(socket, (char*)&pk_send, 7, info.ip, info.port))
            {
                return false;
            }
        }
        break;
    case 5:
        {
            MSG_BINDING_RESPONSE pk_send;
            pk_send.type = 2;
            pk_send.ip = info.ip;
            pk_send.port = info.port;
            if (!sendMessage(socketPortResctric_, (char*)&pk_send, 7, info.ip, info.port))
            {
                return false;
            }
        }
        break;
    case 0:
        break;
    default:
        return false;
    }
    return true;
}
