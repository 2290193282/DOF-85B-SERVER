#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_SET_WAITING_REQUEST_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_SET_WAITING_REQUEST_H_

#include <stdint.h>

class PacketBuf;

namespace raid {

struct RaidSetWaitingRequest {
    uint8_t value_00;
    int32_t value_01;
};

// Reads only the SET_RAID_WAITING packet-specific body. The two constants
// retain neutral names until their business meaning is proven.
bool ReadRaidSetWaitingRequest(PacketBuf& packet,
                               RaidSetWaitingRequest* request);

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_SET_WAITING_REQUEST_H_
