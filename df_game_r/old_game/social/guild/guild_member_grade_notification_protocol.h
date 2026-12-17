#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MEMBER_GRADE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MEMBER_GRADE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace guild_member_grade_notification_protocol {

// NOTI140: one exact u8 guild-member grade and no trailing bytes.
bool BuildChangeGuildMemberGradeNotification(PacketBuf& packet,
                                             uint8_t member_grade);

}  // namespace guild_member_grade_notification_protocol

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MEMBER_GRADE_NOTIFICATION_PROTOCOL_H_
