#ifndef OLDSRV_OLD_GAME_PVP_SEASON_PVP_SEASON_PACKET_DISPATCHERS_H_
#define OLDSRV_OLD_GAME_PVP_SEASON_PVP_SEASON_PACKET_DISPATCHERS_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;

class Dispatcher_PvpDailyWinCount
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_PvpDailyWinCount();
    virtual ~Dispatcher_PvpDailyWinCount();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_PvpSeasonReward
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_PvpSeasonReward();
    virtual ~Dispatcher_PvpSeasonReward();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_PvpDailyWinCount) == 0x04u,
              "CMD625 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_PvpSeasonReward) == 0x04u,
              "CMD676 dispatcher must remain vptr-only on target i386");
#endif

#endif  // OLDSRV_OLD_GAME_PVP_SEASON_PVP_SEASON_PACKET_DISPATCHERS_H_
