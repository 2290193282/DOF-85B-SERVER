#ifndef OLDSRV_OLD_GAME_DUNGEON_PROGRESS_DRAGON_CHANNEL_BUFF_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_PROGRESS_DRAGON_CHANNEL_BUFF_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace dragon_channel_buff_notification_protocol {

// The two numeric fields are kept order-based: the target consumer proves
// their widths and UI handoff, but no authoritative server producer survives.
bool BuildDragonDungeonChannelBuffInfoNotification(
    PacketGuard& destination,
    int32_t value_i32_0,
    int32_t value_i32_1,
    const char* message_cp936,
    size_t message_length);

}  // namespace dragon_channel_buff_notification_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_PROGRESS_DRAGON_CHANNEL_BUFF_NOTIFICATION_PROTOCOL_H_
