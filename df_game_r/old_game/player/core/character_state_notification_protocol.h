#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_CHARACTER_STATE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_CHARACTER_STATE_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class InterfacePacketBuf;

namespace character_state_notification_protocol {

// NOTI164: authoritative Unlimit Challenge enable/disable state.
bool BuildUnlimitChallengeStateNotification(InterfacePacketBuf& packet,
                                            uint8_t challenge_state);

// NOTI357: the selected character's persisted visibility bit field.
bool BuildCharacterInvisibleFlagsNotification(InterfacePacketBuf& packet,
                                              uint16_t unique_id,
                                              uint8_t visibility_flags);

}  // namespace character_state_notification_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_CHARACTER_STATE_NOTIFICATION_PROTOCOL_H_
