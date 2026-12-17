#ifndef OLDSRV_OLD_GAME_DUNGEON_NOTIFICATION_KEY_COUNT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_NOTIFICATION_KEY_COUNT_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace key_count_notification_protocol {

// Publishes the battle-field key count consumed by registered NOTI50.
bool BuildKeyCountNotification(PacketBuf& destination, uint8_t key_count);

}  // namespace key_count_notification_protocol

#endif
