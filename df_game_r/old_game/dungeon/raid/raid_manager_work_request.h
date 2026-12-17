#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_MANAGER_WORK_REQUEST_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_MANAGER_WORK_REQUEST_H_

#include <stdint.h>

class PacketBuf;

namespace raid {

enum RaidManagerWorkOperation {
    RAID_MANAGER_ASSIGN_PARTY_GROUP = 0,
    RAID_MANAGER_REMOVE_MEMBER = 1,
};

struct RaidManagerWorkRequest {
    int32_t operation;
    uint16_t target_user_id;
    uint16_t party_group;
};

// Reads exactly three int32 fields and the packet end.  The second field is
// always a zero-extended target member user id.  Operation 0 carries the
// destination formation group (0=waiting, 1..5=Raid party); operation 1 is
// the leader-only remove-member action and requires a zero third field.
bool ReadRaidManagerWorkRequest(PacketBuf& packet,
                                RaidManagerWorkRequest* request);

// Reports whether a decoded request is one of the two shapes emitted by the
// target client.  Authorization and lifecycle checks remain RaidManager-owned.
bool IsRaidManagerWorkTargetClientShape(
    const RaidManagerWorkRequest& request);

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_MANAGER_WORK_REQUEST_H_
