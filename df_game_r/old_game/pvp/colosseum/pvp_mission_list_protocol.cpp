#include "old_game/pvp/colosseum/pvp_mission_list_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/PacketHeader.h"
#include "infra/network/packet/packet_buf.h"

#include <limits.h>
#include <new>
#include <stddef.h>

namespace pvp {
namespace colosseum {
namespace {

enum {
    kMissionRecordBaseBytes = 10,
    kMissionRecordOptionalBytes = 4,
    kPacketIntegrityReserveBytes = 4,
};

bool ValidateAndMeasureMissionList(
    bool optional_progress_gate_enabled,
    const std::vector<PvpMissionListWireRecord>& missions,
    size_t* body_size) {
    if (!body_size || missions.size() > static_cast<size_t>(UCHAR_MAX)) {
        return false;
    }

    const size_t maximum_body_size = static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
    size_t measured_size = 1u;  // u8 record count

    for (size_t index = 0u; index < missions.size(); ++index) {
        const PvpMissionListWireRecord& mission = missions[index];
        if (mission.optional_progress_present > 1u ||
            (!optional_progress_gate_enabled &&
             mission.optional_progress_present != 0u)) {
            return false;
        }

        size_t record_size = static_cast<size_t>(kMissionRecordBaseBytes);
        if (optional_progress_gate_enabled &&
            mission.optional_progress_present != 0u) {
            record_size += static_cast<size_t>(kMissionRecordOptionalBytes);
        }
        if (record_size > maximum_body_size - measured_size) {
            return false;
        }
        measured_size += record_size;
    }

    *body_size = measured_size;
    return true;
}

bool WriteMissionListFrame(
    PacketBuf& packet,
    bool optional_progress_gate_enabled,
    const std::vector<PvpMissionListWireRecord>& missions,
    size_t expected_body_size) {
    if (packet.clear() == 0 ||
        packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                          ENUM_NOTIPACKET_PVP_MISSION_LIST) != 1 ||
        packet.put_byte(static_cast<int>(missions.size())) != 1) {
        return false;
    }

    for (size_t index = 0u; index < missions.size(); ++index) {
        const PvpMissionListWireRecord& mission = missions[index];
        if (packet.put_short(static_cast<int>(mission.mission_index)) != 1 ||
            packet.put_int(static_cast<int>(mission.progress_0)) != 1 ||
            packet.put_int(static_cast<int>(mission.progress_1)) != 1) {
            return false;
        }
        if (optional_progress_gate_enabled &&
            mission.optional_progress_present != 0u &&
            packet.put_int(static_cast<int>(mission.optional_progress)) != 1) {
            return false;
        }
    }

    if (packet.get_index() !=
        PacketBuf::PACKET_HEADER_SIZE + static_cast<int>(expected_body_size)) {
        return false;
    }
    return packet.finalize(true) != 0 && packet.is_finallized() &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered target NOTI323 reads u8 count, then each
// row as u16+i32+i32 with an optional i32 controlled by an external gate and
// per-row flag.  No legacy NOTI320 32-byte clear-state tail is consumed.
bool BuildPvpMissionListNotification(
    PacketBuf& packet,
    bool optional_progress_gate_enabled,
    const std::vector<PvpMissionListWireRecord>& missions) {
    size_t body_size = 0u;
    if (!ValidateAndMeasureMissionList(optional_progress_gate_enabled,
                                       missions, &body_size)) {
        return false;
    }

    // Build away from the caller's packet.  Only a completely finalized
    // candidate is copied back, so invalid input, capacity rejection, or an
    // unexpected PacketBuf write/finalize failure cannot expose a partial
    // NOTI323 frame to the caller.
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built = WriteMissionListFrame(
        *candidate, optional_progress_gate_enabled, missions, body_size);
    if (built) {
        packet.clear();
        packet.copy(*candidate);
    }
    delete candidate;
    return built;
}

}  // namespace colosseum
}  // namespace pvp
