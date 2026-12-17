#include "old_game/dungeon/raid/raid_rejoin_request.h"

#include "infra/network/packet/packet_buf.h"

namespace raid {

// CLIENT_IDA_EVIDENCE: HandleNotiRaidRejoinCandidates writes the full dword
// loaded at 0x00B61274, then immediately calls the common finalizer at
// 0x00B61283. Candidate-record fields outside this dword are not part of the
// request body.
bool ReadRaidRejoinRequest(PacketBuf& packet, RaidRejoinRequest* request) {
    if (!request) {
        return false;
    }

    int value_00 = 0;
    if (packet.get_int(value_00) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }

    RaidRejoinRequest decoded;
    decoded.value_00 = static_cast<int32_t>(value_00);
    *request = decoded;
    return true;
}

}  // namespace raid
