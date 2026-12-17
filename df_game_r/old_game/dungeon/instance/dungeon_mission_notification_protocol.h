#ifndef OLDSRV_OLD_GAME_DUNGEON_INSTANCE_DUNGEON_MISSION_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_INSTANCE_DUNGEON_MISSION_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace dungeon_mission_notification_protocol {

// NOTI602: i32 limit_time_0; i32 limit_time_1.
bool BuildDungeonClearLimitTimeStartNotification(PacketGuard& destination,
                                                 int32_t limit_time_0,
                                                 int32_t limit_time_1);

// NOTI612: u8 count; count * i32 object_id.
bool BuildMissionCaptureObjectStartNotification(PacketGuard& destination,
                                                const int32_t* object_ids,
                                                size_t object_count);

// NOTI613: u8 count; count * u8 result; u8 state_0; u8 state_1.
bool BuildMissionCaptureObjectResultNotification(PacketGuard& destination,
                                                 const uint8_t* results,
                                                 size_t result_count,
                                                 uint8_t state_0,
                                                 uint8_t state_1);

}  // namespace dungeon_mission_notification_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_INSTANCE_DUNGEON_MISSION_NOTIFICATION_PROTOCOL_H_
