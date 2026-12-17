#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_NAME_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_NAME_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>

class PacketBuf;

namespace guild_name_notification_protocol {

// NOTI218 body is one u32-length-prefixed encoded guild-name byte string.
// The target destination buffer is 0x40 bytes, including its terminator.
bool BuildGuildNameChangedNotification(PacketBuf& destination,
                                       const char* encoded_guild_name,
                                       size_t encoded_length);

}  // namespace guild_name_notification_protocol

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_NAME_NOTIFICATION_PROTOCOL_H_
