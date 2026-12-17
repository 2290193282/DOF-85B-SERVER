#ifndef OLDSRV_OLD_GAME_PLAYER_SESSION_PUNISH_CANCEL_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_SESSION_PUNISH_CANCEL_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace punish_cancel_protocol {

// NOTI322: u16 cancel_kind; u16 punish_type.
bool BuildPunishCancelNotification(PacketGuard& destination,
                                   uint16_t cancel_kind,
                                   uint16_t punish_type);

}  // namespace punish_cancel_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_SESSION_PUNISH_CANCEL_NOTIFICATION_PROTOCOL_H_
