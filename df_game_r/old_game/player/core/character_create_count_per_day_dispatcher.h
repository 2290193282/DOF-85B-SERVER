#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_CHARACTER_CREATE_COUNT_PER_DAY_DISPATCHER_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_CHARACTER_CREATE_COUNT_PER_DAY_DISPATCHER_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;

// CMD773 is a select-screen account probe.  The exact transport is restored,
// but the current create-character transaction deliberately does not maintain
// the legacy daily-limit table.  This dispatcher therefore validates the
// request and returns only the common failure envelope.
class Dispatcher_CharacterCreateCountPerDay
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_CharacterCreateCountPerDay();
    virtual ~Dispatcher_CharacterCreateCountPerDay();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_CharacterCreateCountPerDay) == 0x04u,
              "CMD773 dispatcher must remain vptr-only on target i386");
#endif

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_CHARACTER_CREATE_COUNT_PER_DAY_DISPATCHER_H_
