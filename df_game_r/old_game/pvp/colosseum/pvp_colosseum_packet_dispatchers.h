#ifndef OLDSRV_OLD_GAME_PVP_COLOSSEUM_PVP_COLOSSEUM_PACKET_DISPATCHERS_H_
#define OLDSRV_OLD_GAME_PVP_COLOSSEUM_PVP_COLOSSEUM_PACKET_DISPATCHERS_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;

class Dispatcher_RequestColosseumPurchaseTicket
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_RequestColosseumPurchaseTicket();
    virtual ~Dispatcher_RequestColosseumPurchaseTicket();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_UsePvpDollSkill
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_UsePvpDollSkill();
    virtual ~Dispatcher_UsePvpDollSkill();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_DisjointColosseumItem
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_DisjointColosseumItem();
    virtual ~Dispatcher_DisjointColosseumItem();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_RequestColosseumPurchaseTicket) == 0x04u,
              "CMD527 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_UsePvpDollSkill) == 0x04u,
              "CMD628 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_DisjointColosseumItem) == 0x04u,
              "CMD672 dispatcher must remain vptr-only on target i386");
#endif

#endif  // OLDSRV_OLD_GAME_PVP_COLOSSEUM_PVP_COLOSSEUM_PACKET_DISPATCHERS_H_
