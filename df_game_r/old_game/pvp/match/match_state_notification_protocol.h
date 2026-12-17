#ifndef OLDSRV_OLD_GAME_PVP_MATCH_MATCH_STATE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PVP_MATCH_MATCH_STATE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace match_state_notification {

bool BuildMatchStateNotification(PacketBuf& destination,
                                 uint8_t match_state);

}  // namespace match_state_notification

#endif  // OLDSRV_OLD_GAME_PVP_MATCH_MATCH_STATE_NOTIFICATION_PROTOCOL_H_
