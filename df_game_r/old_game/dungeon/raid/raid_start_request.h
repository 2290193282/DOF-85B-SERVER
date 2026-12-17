#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_START_REQUEST_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_START_REQUEST_H_

class PacketBuf;

namespace raid {

// CMD START_RAID has no packet-specific request body. Runtime state and Raid
// configuration checks are business-owner preconditions, not wire fields.
bool ReadRaidStartRequest(PacketBuf& packet);

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_START_REQUEST_H_
