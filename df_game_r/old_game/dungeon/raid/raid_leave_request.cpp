#include "old_game/dungeon/raid/raid_leave_request.h"

#include "infra/network/packet/packet_buf.h"

namespace raid {

// CLIENT_IDA_EVIDENCE: writers 0x006902D0/0x00690353/0x00695D5B call the
// common finalizer immediately after the 13-byte CMD header. The command sent
// afterward at 0x006902EF owns a separate header and is not a tail field.
bool ReadRaidLeaveRequest(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

}  // namespace raid
