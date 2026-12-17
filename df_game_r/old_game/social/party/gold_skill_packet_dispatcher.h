#ifndef OLDSRV_OLD_GAME_SOCIAL_PARTY_GOLD_SKILL_PACKET_DISPATCHER_H_
#define OLDSRV_OLD_GAME_SOCIAL_PARTY_GOLD_SKILL_PACKET_DISPATCHER_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;

class Dispatcher_UseGoldSkill
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_UseGoldSkill();
    virtual ~Dispatcher_UseGoldSkill();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_UseGoldSkill) == 0x04u,
              "CMD743 dispatcher must remain vptr-only on target i386");
#endif

#endif  // OLDSRV_OLD_GAME_SOCIAL_PARTY_GOLD_SKILL_PACKET_DISPATCHER_H_
