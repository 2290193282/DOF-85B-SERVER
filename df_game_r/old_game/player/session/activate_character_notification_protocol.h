#ifndef OLDSRV_OLD_GAME_PLAYER_SESSION_ACTIVATE_CHARACTER_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_SESSION_ACTIVATE_CHARACTER_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace player_session {

struct ActivateCharacterRecord {
    uint32_t opaque_value_low;
    uint32_t opaque_value_high;
};

// NOTI862: i32 record_count; record_count * {u32 opaque_low; u32 opaque_high}.
bool BuildActivateCharacterNotification(
    PacketGuard& destination,
    const ActivateCharacterRecord* records,
    size_t record_count);

}  // namespace player_session

#endif  // OLDSRV_OLD_GAME_PLAYER_SESSION_ACTIVATE_CHARACTER_NOTIFICATION_PROTOCOL_H_
