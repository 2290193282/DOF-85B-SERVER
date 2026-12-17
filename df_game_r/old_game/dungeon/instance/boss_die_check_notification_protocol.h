#ifndef OLDSRV_OLD_GAME_DUNGEON_INSTANCE_BOSS_DIE_CHECK_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_INSTANCE_BOSS_DIE_CHECK_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace dungeon {

// NOTI115 failure branch:
//   u8 accepted = 0; u8 result_code
bool BuildBossDieCheckFailureNotification(PacketGuard& destination,
                                          uint8_t result_code);

// NOTI115 accepted branch:
//   u8 accepted = 1; u8 map_order_depleted; u16 monster_unique_id
bool BuildBossDieCheckSuccessNotification(
    PacketGuard& destination,
    uint8_t map_order_depleted,
    uint16_t acknowledged_monster_unique_id);

}  // namespace dungeon

#endif  // OLDSRV_OLD_GAME_DUNGEON_INSTANCE_BOSS_DIE_CHECK_NOTIFICATION_PROTOCOL_H_
