#ifndef OLDSRV_OLD_GAME_PVP_ARENA_WAR_ROOM_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PVP_ARENA_WAR_ROOM_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace pvp {
namespace arena {

struct WarRoomPenaltyPointEntry {
    uint8_t room_seat;
    int32_t absolute_war_point;
};

// Registered target NOTI340 body:
//   i32 monster_index;
//   u16 target_unique_id;
//   i32 monster_hp;
//   u16 war_point_delta;
// Failure leaves packet unchanged.
bool BuildWarRoomWpPerMonsterNotification(PacketBuf& packet,
                                          int32_t monster_index,
                                          uint16_t target_unique_id,
                                          int32_t monster_hp,
                                          uint16_t war_point_delta);

// Registered target NOTI345 body:
//   u8 entry_count;
//   repeat entry_count { u8 room_seat; i32 absolute_war_point; }
// WarRoom has six seats; invalid, duplicate, or excessive seat records are
// rejected before the caller-visible packet is changed.
bool BuildWarRoomPenaltyWpNotification(
    PacketBuf& packet,
    const WarRoomPenaltyPointEntry* entries,
    size_t entry_count);

// Registered target NOTI353 body: u8 new_host_seat.
// Failure leaves packet unchanged.
bool BuildChangeHostWarRoomNotification(PacketBuf& packet,
                                        uint8_t new_host_seat);

}  // namespace arena
}  // namespace pvp

#endif  // OLDSRV_OLD_GAME_PVP_ARENA_WAR_ROOM_NOTIFICATION_PROTOCOL_H_
