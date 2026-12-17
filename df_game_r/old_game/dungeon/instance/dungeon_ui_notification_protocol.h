#ifndef OLDSRV_OLD_GAME_DUNGEON_INSTANCE_DUNGEON_UI_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_INSTANCE_DUNGEON_UI_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace dungeon_ui_notification_protocol {

// NOTI254: u8 value_0; u8 value_1.
bool BuildElevatorClearTimeCheckNotification(PacketGuard& destination,
                                             uint8_t value_0,
                                             uint8_t value_1);

// NOTI255: i32 clear_value (client scales it by 1/10 locally).
bool BuildExerciseModeClearNotification(PacketGuard& destination,
                                        int32_t clear_value);

// NOTI264: exact empty body.
bool BuildZeroExperienceNotification(PacketGuard& destination);

}  // namespace dungeon_ui_notification_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_INSTANCE_DUNGEON_UI_NOTIFICATION_PROTOCOL_H_
