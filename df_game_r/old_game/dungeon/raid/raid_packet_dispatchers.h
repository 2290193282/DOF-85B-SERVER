#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PACKET_DISPATCHERS_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PACKET_DISPATCHERS_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;

namespace raid {

// Session owners call these at the established pre-destruction disconnect
// point and post-character-load point.  The Raid runtime keeps only stable
// account/character identity and never retains CUser pointers.
bool DetachRaidMemberForReconnect(CUser* user);
bool SendRaidRejoinCandidateList(CUser* user);
// Pushes the full live Raid list (NOTI589) of this channel process to one
// user.  Called after character load so the find-team window is populated
// even for raids created before the user entered the channel.
bool SendRaidListToUser(CUser* user);

// REQUEST_PEER (CMD10) subtype 10 is the CN raid-channel assault-party
// handshake: the Raid side invites a guest and a guest applies to the Raid
// side through the same peer request.  Exactly one of the two users may
// already belong to a Raid formation.
bool CanLinkRaidPeer(CUser* requester, CUser* target);
// Runs after the type-10 accept: the non-Raid side (with its ordinary party)
// joins the other side's formation.  Returns 0 on success, otherwise a
// REQUEST_PEER error code for the responder.
int AcceptRaidPeerLink(CUser* responder, CUser* original_sender);

}  // namespace raid

class Dispatcher_CreateRaid
    : public IPacketDispatcher<MSG_BASE,
                               ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_CreateRaid();
    virtual ~Dispatcher_CreateRaid();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_LeaveRaid
    : public IPacketDispatcher<MSG_BASE,
                               ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_LeaveRaid();
    virtual ~Dispatcher_LeaveRaid();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_StartRaid
    : public IPacketDispatcher<MSG_BASE,
                               ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_StartRaid();
    virtual ~Dispatcher_StartRaid();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_SetRaidWaiting
    : public IPacketDispatcher<MSG_BASE,
                               ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_SetRaidWaiting();
    virtual ~Dispatcher_SetRaidWaiting();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_RejoinRaid
    : public IPacketDispatcher<MSG_BASE,
                               ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_RejoinRaid();
    virtual ~Dispatcher_RejoinRaid();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_RaidManagerWork
    : public IPacketDispatcher<MSG_BASE,
                               ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_RaidManagerWork();
    virtual ~Dispatcher_RaidManagerWork();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_CreateRaid) == 0x04u,
              "CMD665 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_LeaveRaid) == 0x04u,
              "CMD666 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_StartRaid) == 0x04u,
              "CMD667 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_SetRaidWaiting) == 0x04u,
              "CMD668 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_RejoinRaid) == 0x04u,
              "CMD669 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_RaidManagerWork) == 0x04u,
              "CMD670 dispatcher must remain vptr-only on target i386");
#endif

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PACKET_DISPATCHERS_H_
