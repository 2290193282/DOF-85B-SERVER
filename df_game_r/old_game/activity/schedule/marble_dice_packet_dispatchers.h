#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_MARBLE_DICE_PACKET_DISPATCHERS_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_MARBLE_DICE_PACKET_DISPATCHERS_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;

// The target client has concrete C2S senders for CMD880/CMD881/CMD882, and
// marble_dice_protocol owns their exact request/error wire contracts.  The
// authoritative event state and mutation owner is not present in the restored
// tree, so these providers decode the complete request and return only the
// common failure envelope.
class Dispatcher_MarbleDiceInfo
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_MarbleDiceInfo();
    virtual ~Dispatcher_MarbleDiceInfo();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_MarbleDiceThrow
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_MarbleDiceThrow();
    virtual ~Dispatcher_MarbleDiceThrow();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_MarbleDiceExit
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_MarbleDiceExit();
    virtual ~Dispatcher_MarbleDiceExit();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_MarbleDiceInfo) == 0x04u,
              "CMD880 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_MarbleDiceThrow) == 0x04u,
              "CMD881 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_MarbleDiceExit) == 0x04u,
              "CMD882 dispatcher must remain vptr-only on target i386");
#endif

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_MARBLE_DICE_PACKET_DISPATCHERS_H_
