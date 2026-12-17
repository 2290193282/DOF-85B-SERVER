#ifndef OLDSRV_OLD_GAME_DUNGEON_INSTANCE_DUNGEON_SYSTEM_MESSAGE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_INSTANCE_DUNGEON_SYSTEM_MESSAGE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace dungeon_system_message_protocol {

// NOTI530: u8 message_state.
bool BuildDungeonSystemMessageNotification(PacketGuard& destination,
                                           uint8_t message_state);

}  // namespace dungeon_system_message_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_INSTANCE_DUNGEON_SYSTEM_MESSAGE_NOTIFICATION_PROTOCOL_H_
