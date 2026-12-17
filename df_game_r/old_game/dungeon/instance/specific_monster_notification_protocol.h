#ifndef OLDSRV_OLD_GAME_DUNGEON_INSTANCE_SPECIFIC_MONSTER_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_INSTANCE_SPECIFIC_MONSTER_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace dungeon {

struct SpecificMonsterAppearanceRecord {
    uint16_t opaque_index;
    int32_t opaque_value_0;
    int32_t opaque_value_1;
    int32_t opaque_value_2;
    int32_t opaque_value_3;
    uint8_t display_name_kind;
    const char* encoded_display_name;
    size_t encoded_display_name_length;
};

// NOTI526: u8 count; count * {
//   u16, i32, i32, i32, i32, u8 display_name_kind,
//   if display_name_kind == 0: u32 byte_length + encoded bytes
// }.
// The four i32 meanings are deliberately left opaque until an authoritative
// producer/state owner is recovered; their order and widths are exact.
bool BuildSpecificMonsterAppearNotification(
    PacketGuard& destination,
    const SpecificMonsterAppearanceRecord* records,
    size_t record_count);

}  // namespace dungeon

#endif  // OLDSRV_OLD_GAME_DUNGEON_INSTANCE_SPECIFIC_MONSTER_NOTIFICATION_PROTOCOL_H_
