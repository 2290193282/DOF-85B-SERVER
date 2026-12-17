#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_HARDCORE_CHARACTER_PACKET_DISPATCHERS_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_HARDCORE_CHARACTER_PACKET_DISPATCHERS_H_

#include "infra/network/dispatcher/packet_dispatcher_msg_base.h"

class CUser;
class PacketBuf;

class Dispatcher_RebirthHardcoreCharacter
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_RebirthHardcoreCharacter();
    virtual ~Dispatcher_RebirthHardcoreCharacter();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

class Dispatcher_HardcoreCharacterList
    : public IPacketDispatcher<MSG_BASE, ParamBase,
                               static_cast<ch_state>(0)> {
public:
    Dispatcher_HardcoreCharacterList();
    virtual ~Dispatcher_HardcoreCharacterList();
    virtual int dispatch_sig(CUser* user, PacketBuf& packet);
    virtual int read(PacketBuf& packet, MSG_BASE& message);
    virtual int process(CUser* user, MSG_BASE& message, ParamBase& param);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_RebirthHardcoreCharacter) == 0x04u,
              "CMD647 dispatcher must remain vptr-only on target i386");
static_assert(sizeof(Dispatcher_HardcoreCharacterList) == 0x04u,
              "CMD648 dispatcher must remain vptr-only on target i386");
#endif

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_HARDCORE_CHARACTER_PACKET_DISPATCHERS_H_
