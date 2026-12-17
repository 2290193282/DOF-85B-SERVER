#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_AURA_COOLTIME_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_AURA_COOLTIME_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace aura_cooltime_notification_protocol {

struct AuraCooltimeEntry {
    uint8_t aura_type;
    int32_t cooldown_value;
};

// Exact NOTI379 transport.  The retained tree has no authoritative aura
// cooldown snapshot owner, so the codec intentionally has no caller.
bool BuildAuraTypeCooltimeNotification(PacketGuard& destination,
                                       const AuraCooltimeEntry* entries,
                                       size_t entry_count);

}  // namespace aura_cooltime_notification_protocol

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_AURA_COOLTIME_NOTIFICATION_PROTOCOL_H_
