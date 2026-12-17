#ifndef OLDSRV_OLD_GAME_GM_ITEM_GM_ITEM_SIMULATION_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_GM_ITEM_GM_ITEM_SIMULATION_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace gm_item_simulation_notification_protocol {

struct GmItemSimulationRecord {
    int32_t record_key;
    int32_t sample_count;
    int32_t hit_count;
};

// The target client computes hit_count / percentage_denominator for each
// record.  The available GM framework has no authoritative simulation owner,
// so this exact transport remains deliberately uncalled.
bool BuildGmItemSimulationNotification(
    PacketGuard& destination,
    int32_t header_value,
    uint32_t percentage_denominator,
    const GmItemSimulationRecord* records,
    size_t record_count);

}  // namespace gm_item_simulation_notification_protocol

#endif  // OLDSRV_OLD_GAME_GM_ITEM_GM_ITEM_SIMULATION_NOTIFICATION_PROTOCOL_H_
