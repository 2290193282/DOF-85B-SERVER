#ifndef OLDSRV_OLD_GAME_PLAYER_SESSION_REQUEST_EXIT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_SESSION_REQUEST_EXIT_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace request_exit_notification_protocol {

bool BuildRequestExitNotification(PacketBuf& destination,
                                  uint8_t reason_type,
                                  uint8_t exit_code);

}  // namespace request_exit_notification_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_SESSION_REQUEST_EXIT_NOTIFICATION_PROTOCOL_H_
