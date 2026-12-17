#ifndef OLDSRV_OLD_GAME_PLAYER_CORE_DISCONNECT_REASON_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PLAYER_CORE_DISCONNECT_REASON_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace disconnect_reason_notification_protocol {

// Builds registered target NOTI199:
//   i32 disconnect_reason
//
// The reason remains signed and opaque at the transport boundary.  The client
// owns its localized reason table and reason-specific presentation state.
// Failure leaves destination unchanged.
bool BuildDisconnectReasonNotification(PacketGuard& destination,
                                       int32_t disconnect_reason);

}  // namespace disconnect_reason_notification_protocol

#endif  // OLDSRV_OLD_GAME_PLAYER_CORE_DISCONNECT_REASON_NOTIFICATION_PROTOCOL_H_
