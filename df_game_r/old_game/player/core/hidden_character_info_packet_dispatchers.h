#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_HIDDEN_CHARACTER_INFO_PACKET_DISPATCHERS_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_HIDDEN_CHARACTER_INFO_PACKET_DISPATCHERS_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;

// CMD646 has an exact empty request and an exact response codec.  The official
// tree has no hidden-character persistence owner, so its authoritative
// capability state is an empty hidden set.  The direct provider publishes the
// client-proven success=1,count=0 initializer without fabricating records.
class Dispatcher_CharacViewHiddenCharacInfo
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_CharacViewHiddenCharacInfo();
    virtual ~Dispatcher_CharacViewHiddenCharacInfo();

    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user,
                        MSG_BASE& message,
                        ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_CharacViewHiddenCharacInfo) == 0x04u,
              "hidden-character-info dispatcher must remain vptr-only");
#endif

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_HIDDEN_CHARACTER_INFO_PACKET_DISPATCHERS_H_
