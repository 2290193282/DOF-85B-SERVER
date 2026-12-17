#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_CREATE_REQUEST_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_CREATE_REQUEST_H_

#include <stdint.h>

#include <string>

class PacketBuf;

namespace raid {

struct RaidCreateRequest {
    int32_t raid_config_index;
    std::string raid_name_cp936;
};

// Reads only the CMD CREATE_RAID payload. Packet registration and the common
// response envelope remain owned by PacketDispatcher.
bool ReadRaidCreateRequest(PacketBuf& packet, RaidCreateRequest* request);

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_CREATE_REQUEST_H_
