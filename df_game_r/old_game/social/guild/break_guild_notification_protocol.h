#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_BREAK_GUILD_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_BREAK_GUILD_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace break_guild_protocol {

bool BuildNotification(PacketGuard& destination,
                       int32_t result_code,
                       uint16_t member_unique_id);

}  // namespace break_guild_protocol

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_BREAK_GUILD_NOTIFICATION_PROTOCOL_H_
