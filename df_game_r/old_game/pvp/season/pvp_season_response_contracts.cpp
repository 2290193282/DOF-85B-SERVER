#include "old_game/pvp/season/pvp_season_response_contracts.h"

#include <stddef.h>

#include "infra/network/packet/packet_buf.h"

namespace pvp {
namespace season {
namespace {

bool HasCapacity(PacketBuf& packet, size_t bytes) {
    const int start = packet.get_index();
    if (start < 0 || start > PacketBuf::PACKET_BUFFER_LIMIT) {
        return false;
    }
    return bytes <= static_cast<size_t>(PacketBuf::PACKET_BUFFER_LIMIT - start);
}

bool Rollback(PacketBuf& packet, int start) {
    packet.set_index(start);
    return false;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: CMD625's registered response handler consumes one
// int32 value after result == 0.  Result/error framing remains CUser-owned.
bool WritePvpDailyWinCountSuccess(PacketBuf& packet,
                                  const PvpDailyWinCountResponse& response) {
    const int start = packet.get_index();
    if (!HasCapacity(packet, 4u)) {
        return false;
    }
    if (packet.put_int(static_cast<int>(response.value_00)) != 1) {
        return Rollback(packet, start);
    }
    return true;
}

}  // namespace season
}  // namespace pvp
