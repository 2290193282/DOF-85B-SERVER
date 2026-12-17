#ifndef OLDSRV_OLD_GAME_PLAYER_SESSION_RETURNEE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_SESSION_RETURNEE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace returnee_notification_protocol {

bool BuildReturneeCountNotification(PacketBuf& destination,
                                    uint8_t returnee_count);

}  // namespace returnee_notification_protocol

#endif
