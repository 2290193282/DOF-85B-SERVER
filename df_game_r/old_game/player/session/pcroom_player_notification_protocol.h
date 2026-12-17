#ifndef OLDSRV_OLD_GAME_PLAYER_SESSION_PCROOM_PLAYER_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_SESSION_PCROOM_PLAYER_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;

namespace pcroom_player_notification_protocol {

// text is encoded in the configured client code page.  The target reader's
// 32-byte scratch boundary accepts encoded_length values from 0 through 31.
bool BuildPcRoomPlayerLoginLogoutNotification(PacketBuf& destination,
                                              uint8_t event_kind,
                                              uint8_t logout_kind,
                                              const char* encoded_text,
                                              size_t encoded_length);

}  // namespace pcroom_player_notification_protocol

#endif
