#ifndef OLDSRV_OLD_GAME_PLAYER_SESSION_PERSONAL_INFO_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_SESSION_PERSONAL_INFO_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace personal_info_notification_protocol {

// NOTI683: i8 value_0; i8 value_1.
bool BuildPersonalInfoNotification(PacketGuard& destination,
                                   int8_t value_0,
                                   int8_t value_1);

}  // namespace personal_info_notification_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_SESSION_PERSONAL_INFO_NOTIFICATION_PROTOCOL_H_
