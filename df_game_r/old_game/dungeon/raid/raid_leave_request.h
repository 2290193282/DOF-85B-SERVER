#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_LEAVE_REQUEST_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_LEAVE_REQUEST_H_

class PacketBuf;

namespace raid {

// CMD LEAVE_RAID has no packet-specific body. This function rejects any
// trailing byte after the common command header.
bool ReadRaidLeaveRequest(PacketBuf& packet);

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_LEAVE_REQUEST_H_
