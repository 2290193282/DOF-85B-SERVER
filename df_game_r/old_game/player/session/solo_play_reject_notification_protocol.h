#ifndef OLDSRV_OLD_GAME_PLAYER_SESSION_SOLO_PLAY_REJECT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_SESSION_SOLO_PLAY_REJECT_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>

class PacketBuf;

namespace solo_play_reject_notification_protocol {

bool BuildSoloPlayRejectNotification(PacketBuf& destination,
                                     const char* encoded_character_name,
                                     size_t encoded_name_length,
                                     int reject_mode,
                                     int message_type);

}  // namespace solo_play_reject_notification_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_SESSION_SOLO_PLAY_REJECT_NOTIFICATION_PROTOCOL_H_
