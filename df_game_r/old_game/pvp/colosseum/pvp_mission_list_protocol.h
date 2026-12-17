#ifndef OLDSRV_OLD_GAME_PVP_COLOSSEUM_PVP_MISSION_LIST_PROTOCOL_H_
#define OLDSRV_OLD_GAME_PVP_COLOSSEUM_PVP_MISSION_LIST_PROTOCOL_H_

#include <stdint.h>

#include <vector>

class PacketBuf;

namespace pvp {
namespace colosseum {

// Transport-only NOTI323 row.  optional_progress_present is the caller's
// already-resolved per-row flag; this layer does not discover the feature
// owner or infer the gate from mission data.
struct PvpMissionListWireRecord {
    uint16_t mission_index;
    // Target client semantics recovered from HandleNotiPvpMissionList and
    // HandleNotiUpdatePvpMission: current progress, then completion target.
    int32_t progress_0;
    int32_t progress_1;
    uint8_t optional_progress_present;
    int32_t optional_progress;
};

// Builds the complete ENUM_NOTIPACKET_PVP_MISSION_LIST frame:
//   u8 count;
//   repeat count { u16 mission_index; i32 progress_0; i32 progress_1;
//                  if (optional_progress_gate_enabled &&
//                      optional_progress_present) i32 optional_progress; }
//
// The gate and each presence flag must be supplied explicitly by the caller.
// A set per-row flag while the gate is disabled is rejected.  The legacy
// NOTI320 32-byte clear-state tail is deliberately not part of this writer.
// Failure leaves packet unchanged.
bool BuildPvpMissionListNotification(
    PacketBuf& packet,
    bool optional_progress_gate_enabled,
    const std::vector<PvpMissionListWireRecord>& missions);

}  // namespace colosseum
}  // namespace pvp

#endif  // OLDSRV_OLD_GAME_PVP_COLOSSEUM_PVP_MISSION_LIST_PROTOCOL_H_
