#include "old_game/dungeon/raid/raid_start_request.h"

#include "infra/network/packet/packet_buf.h"

namespace raid {

// CLIENT_IDA_EVIDENCE: WriteCmdStartRaid @0x00690763 calls the common
// finalizer immediately after beginning the command. raidConfigIndex and
// Raid state checks in RaidManager_RequestStartRaid are local-only values.
bool ReadRaidStartRequest(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

}  // namespace raid
