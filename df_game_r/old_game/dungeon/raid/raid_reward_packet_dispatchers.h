#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_REWARD_PACKET_DISPATCHERS_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_REWARD_PACKET_DISPATCHERS_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;
class Dispatcher_RaidSetSymbol
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf&, MSG_BASE&) { return 0; }
    virtual int process(CUser*, MSG_BASE&, ParamBase&) { return 0; }
};

class Dispatcher_RaidEntryCostInfo
    : public IPacketDispatcher<MSG_BASE,
                               ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_RaidEntryCostInfo();
    virtual ~Dispatcher_RaidEntryCostInfo();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_RaidMovieSkip
    : public IPacketDispatcher<MSG_BASE,
                               ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_RaidMovieSkip();
    virtual ~Dispatcher_RaidMovieSkip();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_SelectRaidRewardCard
    : public IPacketDispatcher<MSG_BASE,
                               ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_SelectRaidRewardCard();
    virtual ~Dispatcher_SelectRaidRewardCard();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_RaidEntryCostInfo) == 0x04u,
              "CMD659 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_RaidMovieSkip) == 0x04u,
              "CMD660 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_SelectRaidRewardCard) == 0x04u,
              "CMD661 dispatcher must remain vptr-only on target i386");
#endif

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_REWARD_PACKET_DISPATCHERS_H_
