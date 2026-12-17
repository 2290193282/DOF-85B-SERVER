#ifndef OLDSRV_OLD_GAME_SOCIAL_PARTY_PARTY_TELEPORT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_SOCIAL_PARTY_PARTY_TELEPORT_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace party_teleport_notification_protocol {

enum {
    kPartyTeleportClientSeatCount = 8,
    kMaximumEffectTargets = 255,
};

struct PartyTeleportMemberStatus {
    uint16_t unique_id;
    uint8_t member_state;
};

bool BuildPartyTeleportStatusNotification(
    PacketGuard& destination,
    uint8_t teleport_village,
    uint8_t teleport_state,
    const PartyTeleportMemberStatus
        members[kPartyTeleportClientSeatCount],
    uint8_t error_code);

bool BuildShowEffectNotification(PacketGuard& destination,
                                 uint8_t effect_type,
                                 const uint16_t* target_unique_ids,
                                 size_t target_count);

}  // namespace party_teleport_notification_protocol

#endif  // OLDSRV_OLD_GAME_SOCIAL_PARTY_PARTY_TELEPORT_NOTIFICATION_PROTOCOL_H_
