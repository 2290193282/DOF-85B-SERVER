#ifndef OLDSRV_OLD_GAME_WORLD_REGION_WORLD_AREA_PROTOCOL_H_
#define OLDSRV_OLD_GAME_WORLD_REGION_WORLD_AREA_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace world_area_protocol {

// Target-client NOTI22 wire order:
// u16 unique_id, u16 x, u16 y, u8 direction, u16 position_context.
struct UserPositionNotification {
    uint16_t unique_id;
    uint16_t position_x;
    uint16_t position_y;
    uint8_t direction;
    uint16_t position_context;
};

// Target-client NOTI23 wire order.  The final byte is kept as the official
// visibility value; no unsupported flag enumeration is introduced here.
struct UserAreaNotification {
    uint16_t unique_id;
    uint8_t village_index;
    uint8_t area_index;
    uint16_t position_x;
    uint16_t position_y;
    uint8_t direction;
    uint8_t visibility_flags;
};

// Each NOTI24 entry is eight bytes on the wire and uses the same position and
// visibility fields as NOTI23.
typedef UserAreaNotification AreaUserEntry;

bool BuildUserPositionNotification(
    PacketGuard& packet,
    const UserPositionNotification& notification);

bool BuildUserAreaNotification(
    PacketGuard& packet,
    const UserAreaNotification& notification);

bool BuildAreaUsersNotification(PacketGuard& packet,
                                uint8_t village_index,
                                uint8_t area_index,
                                const AreaUserEntry* entries,
                                size_t entry_count);

// CMD36 failures always carry the common {u8 success=0, u8 error} prefix.
// The target callback then consumes two one-byte contexts on ordinary errors.
bool BuildSetUserAreaFailure(PacketGuard& packet,
                             uint8_t error_code,
                             uint8_t context_primary,
                             uint8_t context_secondary);

// Official error 68 is the retained exception: after the common prefix it
// carries one u8 area context and one u32 remaining-minute value.
bool BuildSetUserAreaForbiddenMoveFailure(PacketGuard& packet,
                                          uint8_t area_context,
                                          uint32_t remaining_minutes);

}  // namespace world_area_protocol

#endif  // OLDSRV_OLD_GAME_WORLD_REGION_WORLD_AREA_PROTOCOL_H_
