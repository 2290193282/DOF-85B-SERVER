#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MEMBER_MEMO_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MEMBER_MEMO_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>

class PacketBuf;

namespace guild_member_memo_notification_protocol {

// Both strings use the configured client code page.  The target reader's
// 64-byte scratch boundary accepts each encoded length from 0 through 63.
bool BuildGuildMemberMemoNotification(PacketBuf& destination,
                                      const char* member_name,
                                      size_t member_name_length,
                                      const char* member_memo,
                                      size_t member_memo_length);

}  // namespace guild_member_memo_notification_protocol

#endif
