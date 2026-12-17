#ifndef OLDSRV_OLD_GAME_PROGRESSION_CAREER_PACKET_DISPATCHER_UPGRADE_CARD_H_
#define OLDSRV_OLD_GAME_PROGRESSION_CAREER_PACKET_DISPATCHER_UPGRADE_CARD_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class Dispatcher_UpgradeCard
    : public IPacketDispatcher<MSG_BASE,
                               ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_UpgradeCard();
    virtual ~Dispatcher_UpgradeCard();

    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_UpgradeCard) == 0x04u,
              "CMD604 dispatcher must remain vptr-only on target i386");
#endif

#endif  // OLDSRV_OLD_GAME_PROGRESSION_CAREER_PACKET_DISPATCHER_UPGRADE_CARD_H_
