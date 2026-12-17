#include "old_game/dungeon/raid/raid_set_waiting_request.h"

#include "infra/network/packet/packet_buf.h"

namespace raid {

// CLIENT_IDA_EVIDENCE: RaidWaitingDialog_OnControlEvent writes one zero byte
// at 0x009BD14C and one zero int32 at 0x009BD15A. The common finalizer follows
// at 0x009BD15F, so the packet-specific body is exactly five bytes.
bool ReadRaidSetWaitingRequest(PacketBuf& packet,
                               RaidSetWaitingRequest* request) {
    if (!request) {
        return false;
    }

    unsigned char value_00 = 0u;
    int value_01 = 0;
    if (packet.get_byte(value_00) != 1 ||
        packet.get_int(value_01) != 1 ||
        !packet.is_business_read_complete() ||
        value_00 != 0u || value_01 != 0) {
        return false;
    }

    RaidSetWaitingRequest decoded;
    decoded.value_00 = static_cast<uint8_t>(value_00);
    decoded.value_01 = static_cast<int32_t>(value_01);
    *request = decoded;
    return true;
}

}  // namespace raid
