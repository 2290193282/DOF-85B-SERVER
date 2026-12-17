#ifndef OLDSRV_OLD_GAME_ACTIVITY_REWARD_GUNNER_SECOND_AWAKENING_EVENT_PACKET_DISPATCHERS_H_
#define OLDSRV_OLD_GAME_ACTIVITY_REWARD_GUNNER_SECOND_AWAKENING_EVENT_PACKET_DISPATCHERS_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;

class Dispatcher_GunnerSecondAwakeningUserReward
    : public IPacketDispatcher<MSG_BASE,
                               ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_GunnerSecondAwakeningUserReward();
    virtual ~Dispatcher_GunnerSecondAwakeningUserReward();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_GunnerSecondAwakeningClearReward
    : public IPacketDispatcher<MSG_BASE,
                               ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_GunnerSecondAwakeningClearReward();
    virtual ~Dispatcher_GunnerSecondAwakeningClearReward();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_GunnerSecondAwakeningUserReward) == 0x04u,
              "CMD677 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_GunnerSecondAwakeningClearReward) == 0x04u,
              "CMD678 dispatcher must remain vptr-only on target i386");
#endif

#endif  // OLDSRV_OLD_GAME_ACTIVITY_REWARD_GUNNER_SECOND_AWAKENING_EVENT_PACKET_DISPATCHERS_H_
