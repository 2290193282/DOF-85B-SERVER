#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_FATIGUE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_FATIGUE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace fatigue_notification_protocol {

// NOTI299 has no packet-specific body.  The target client only displays the
// localized member-bonus fatigue-limit message.
bool BuildMemberBonusFatigueLimitNotification(PacketGuard& destination);

// NOTI856 carries the raw u8 consumed by the target client.  The client
// stores (recovery_fatigue_enabled > 0), so retaining the raw byte keeps the
// exact wire contract without inventing a server-side boolean policy.
bool BuildRecoveryFatigueNotification(
    PacketGuard& destination,
    uint8_t recovery_fatigue_enabled);

// NOTI857 carries the recovered fatigue amount as one little-endian u16.
bool BuildRecoveryFatigueUseNotification(
    PacketGuard& destination,
    uint16_t recovered_fatigue_amount);

}  // namespace fatigue_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_FATIGUE_NOTIFICATION_PROTOCOL_H_
