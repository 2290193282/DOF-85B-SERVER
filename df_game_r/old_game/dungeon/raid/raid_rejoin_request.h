#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_REJOIN_REQUEST_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_REJOIN_REQUEST_H_

#include <stdint.h>

class PacketBuf;

namespace raid {

struct RaidRejoinRequest {
    int32_t value_00;
};

// Reads only the REJOIN_RAID packet-specific body. The client evidence proves
// the field width but not its official business name.
bool ReadRaidRejoinRequest(PacketBuf& packet, RaidRejoinRequest* request);

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_REJOIN_REQUEST_H_
