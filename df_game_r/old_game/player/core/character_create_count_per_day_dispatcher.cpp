#include "old_game/player/core/character_create_count_per_day_dispatcher.h"

#include "common/manager/global_tools.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/player/core/character_create_count_per_day_protocol.h"
#include "old_game/player/core/cuser.h"

#include <stdint.h>

namespace {

const uint8_t kCharacterCreateCountOwnerUnavailableError = 1u;

void SendOwnerUnavailable(CUser* user) {
    if (!user) {
        return;
    }

    PacketBuf storage;
    PacketGuard response(&storage);
    if (character_create_count_per_day_protocol::
            BuildCharacterCreateCountPerDayFailureResponse(
                response,
                kCharacterCreateCountOwnerUnavailableError)) {
        (void)user->Send(response);
    }
}

}  // namespace

Dispatcher_CharacterCreateCountPerDay::
    Dispatcher_CharacterCreateCountPerDay()
    : IPacketDispatcher<MSG_BASE, ParamBase,
                        static_cast<ch_state>(0)>() {}

Dispatcher_CharacterCreateCountPerDay::
    ~Dispatcher_CharacterCreateCountPerDay() {}

int Dispatcher_CharacterCreateCountPerDay::dispatch_sig(
    CUser* user,
    PacketBuf& packet) {
    if (!character_create_count_per_day_protocol::
            ReadCharacterCreateCountPerDayRequest(packet)) {
        return LineFunc(
            __LINE__,
            "virtual int Dispatcher_CharacterCreateCountPerDay::dispatch_sig(CUser*, PacketBuf&)",
            0,
            0);
    }

    // Do not report zero or the current character-list size as a daily count.
    // The live create transaction does not maintain an account/day counter,
    // so either value would be a successful response backed by stale state.
    SendOwnerUnavailable(user);
    return 0;
}

int Dispatcher_CharacterCreateCountPerDay::read(
    PacketBuf& packet,
    MSG_BASE& message) {
    (void)message;
    return character_create_count_per_day_protocol::
                   ReadCharacterCreateCountPerDayRequest(packet)
               ? 0
               : 1;
}

int Dispatcher_CharacterCreateCountPerDay::process(
    CUser* user,
    MSG_BASE& message,
    ParamBase& param) {
    (void)message;
    (void)param;
    SendOwnerUnavailable(user);
    return 0;
}
