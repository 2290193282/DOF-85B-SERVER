#include "old_game/player/core/hardcore_character_packet_dispatchers.h"

#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/hardcore_character_protocol.h"

#include <stdint.h>

namespace {

const uint8_t kHardcoreOwnerUnavailableError = 1u;

void SendRebirthUnavailable(CUser* user) {
    if (!user) return;
    PacketBuf storage;
    PacketGuard response(&storage);
    if (hardcore_character_protocol::
            BuildRebirthHardcoreCharacterFailureResponse(
                response, kHardcoreOwnerUnavailableError)) {
        (void)user->Send(response);
    }
}

void SendListUnavailable(CUser* user) {
    if (!user) return;
    PacketBuf storage;
    PacketGuard response(&storage);
    if (hardcore_character_protocol::
            BuildHardcoreCharacterListFailureResponse(
                response, kHardcoreOwnerUnavailableError)) {
        (void)user->Send(response);
    }
}

int ReadUnused(PacketBuf& packet, MSG_BASE& message) {
    (void)packet;
    (void)message;
    return 0;
}

int ProcessUnused(CUser* user, MSG_BASE& message, ParamBase& param) {
    (void)user;
    (void)message;
    (void)param;
    return 0;
}

}  // namespace

Dispatcher_RebirthHardcoreCharacter::Dispatcher_RebirthHardcoreCharacter()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_RebirthHardcoreCharacter::~Dispatcher_RebirthHardcoreCharacter() {}

int Dispatcher_RebirthHardcoreCharacter::dispatch_sig(CUser* user,
                                                       PacketBuf& packet) {
    // The target request is exactly empty.  Rebirth remains unavailable until
    // the character-state and DB transaction owners are recovered.
    (void)hardcore_character_protocol::
        ReadRebirthHardcoreCharacterRequest(packet);
    SendRebirthUnavailable(user);
    return 0;
}

int Dispatcher_RebirthHardcoreCharacter::read(PacketBuf& packet,
                                              MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_RebirthHardcoreCharacter::process(CUser* user,
                                                 MSG_BASE& message,
                                                 ParamBase& param) {
    return ProcessUnused(user, message, param);
}

Dispatcher_HardcoreCharacterList::Dispatcher_HardcoreCharacterList()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_HardcoreCharacterList::~Dispatcher_HardcoreCharacterList() {}

int Dispatcher_HardcoreCharacterList::dispatch_sig(CUser* user,
                                                    PacketBuf& packet) {
    // Returning an invented empty list would be a false success and could
    // overwrite client state.  Validate the exact empty request, then use the
    // proven common failure envelope until the list snapshot owner exists.
    (void)hardcore_character_protocol::ReadHardcoreCharacterListRequest(packet);
    SendListUnavailable(user);
    return 0;
}

int Dispatcher_HardcoreCharacterList::read(PacketBuf& packet,
                                           MSG_BASE& message) {
    return ReadUnused(packet, message);
}

int Dispatcher_HardcoreCharacterList::process(CUser* user,
                                              MSG_BASE& message,
                                              ParamBase& param) {
    return ProcessUnused(user, message, param);
}
