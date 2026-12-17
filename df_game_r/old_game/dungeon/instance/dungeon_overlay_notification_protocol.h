#ifndef OLDSRV_OLD_GAME_DUNGEON_INSTANCE_DUNGEON_OVERLAY_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_DUNGEON_INSTANCE_DUNGEON_OVERLAY_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketGuard;

namespace dungeon_overlay_notification_protocol {

enum {
    kMaximumMinimapIconRecords = 32767,
};

struct MinimapIconInfoRecord {
    uint8_t icon_value_00;
    uint8_t icon_value_01;
    int32_t monster_code;
};

bool BuildGaugeObjectBarDataNotification(PacketGuard& destination,
                                         int32_t gauge_value);

bool BuildMinimapIconInfoNotification(PacketGuard& destination,
                                      const MinimapIconInfoRecord* records,
                                      size_t record_count);

bool BuildPhaseStartSummonLineNotification(PacketGuard& destination,
                                           int32_t summon_line_id,
                                           uint8_t phase_state,
                                           int32_t duration_seconds);

}  // namespace dungeon_overlay_notification_protocol

#endif  // OLDSRV_OLD_GAME_DUNGEON_INSTANCE_DUNGEON_OVERLAY_NOTIFICATION_PROTOCOL_H_
