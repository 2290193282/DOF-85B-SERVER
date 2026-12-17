#ifndef OLDSRV_OLD_GAME_APPEARANCE_KNIGHT_SHIELD_KNIGHT_SHIELD_DISPATCHER_H_
#define OLDSRV_OLD_GAME_APPEARANCE_KNIGHT_SHIELD_KNIGHT_SHIELD_DISPATCHER_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"
#include "infra/network/packet/message_base.h"


class CUser;
class PacketBuf;

class Dispatcher_ChangeDeckInfo
    : public IPacketDispatcher<MSG_BASE, ParamBase, static_cast<ch_state>(0)> {
public:
    Dispatcher_ChangeDeckInfo();
    virtual ~Dispatcher_ChangeDeckInfo();

    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_ChangeDeckInfo) == 0x04u,
              "Knight shield packet dispatcher must remain base-only");
#endif

#endif  // OLDSRV_OLD_GAME_APPEARANCE_KNIGHT_SHIELD_KNIGHT_SHIELD_DISPATCHER_H_
