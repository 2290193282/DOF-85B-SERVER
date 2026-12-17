#ifndef OLDSRV_OLD_GAME_PLAYER_SESSION_ANTI_ADDICTION_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_SESSION_ANTI_ADDICTION_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace anti_addiction {

// Builds ENUM_NOTIPACKET_AA_STARTINFO exactly as consumed by the registered
// client handler:
//   u8 start_status; u8 time_tier
// Failure leaves destination unchanged.
bool BuildStartInfoNotification(PacketGuard& destination,
                                uint8_t start_status,
                                uint8_t time_tier);

// Builds ENUM_NOTIPACKET_AA_TIME exactly as consumed by the registered client
// handler:
//   u8 time_tier
// Failure leaves destination unchanged.
bool BuildTimeNotification(PacketGuard& destination, uint8_t time_tier);

}  // namespace anti_addiction

#endif  // OLDSRV_OLD_GAME_PLAYER_SESSION_ANTI_ADDICTION_NOTIFICATION_PROTOCOL_H_
