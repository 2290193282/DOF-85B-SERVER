#ifndef OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MARK_DISMISS_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MARK_DISMISS_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace guild_mark_dismiss_notification_protocol {

// NOTI60: one exact i32 guild-mark lookup identifier and no trailing bytes.
bool BuildGuildMarkChangeNotification(PacketBuf& destination,
                                      int32_t guild_mark_id);

// NOTI61: an exact empty body.  The client performs the guild-state cleanup.
bool BuildGuildDismissNotification(PacketBuf& destination);

}  // namespace guild_mark_dismiss_notification_protocol

#endif  // OLDSRV_OLD_GAME_SOCIAL_GUILD_GUILD_MARK_DISMISS_NOTIFICATION_PROTOCOL_H_
