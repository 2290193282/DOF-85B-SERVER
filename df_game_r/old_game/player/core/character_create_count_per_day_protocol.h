#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_CHARACTER_CREATE_COUNT_PER_DAY_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_CHARACTER_CREATE_COUNT_PER_DAY_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;
class PacketGuard;

namespace character_create_count_per_day_protocol {

// The target client emits no packet-specific request body for CMD773.
// Trailing bytes are rejected so a future protocol extension cannot be
// silently accepted as the current request.
bool ReadCharacterCreateCountPerDayRequest(PacketBuf& source);

// The target success handler consumes eight packet-specific bytes, but only
// the second i32 is used by the client and the first i32 has no recovered
// meaning.  No success writer is exposed until the account-scoped daily
// counter and both fields have an authoritative owner.
//
// Failure uses only the proven common command envelope:
//   u8 success = 0, u8 error_code.
bool BuildCharacterCreateCountPerDayFailureResponse(
    PacketGuard& destination,
    uint8_t error_code);

}  // namespace character_create_count_per_day_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_CHARACTER_CREATE_COUNT_PER_DAY_PROTOCOL_H_
