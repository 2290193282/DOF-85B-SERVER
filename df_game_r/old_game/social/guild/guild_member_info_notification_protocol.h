#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MEMBER_INFO_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MEMBER_INFO_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace guild_member_info_notification_protocol {

bool BuildGuildMemberInfoNotification(PacketBuf& destination,
                                      uint8_t member_grade);

}  // namespace guild_member_info_notification_protocol

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MEMBER_INFO_NOTIFICATION_PROTOCOL_H_
