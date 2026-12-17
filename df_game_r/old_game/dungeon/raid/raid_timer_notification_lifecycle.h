#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_TIMER_NOTIFICATION_LIFECYCLE_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_TIMER_NOTIFICATION_LIFECYCLE_H_

#include <stddef.h>
#include <stdint.h>

#include <vector>

class PacketGuard;

namespace raid {

struct RaidPhaseRuntimeSnapshot;

// Owns a complete, pre-finalized projection of one RaidPhaseRuntimeSnapshot.
// Callers build the entire batch before committing a gameplay transition, so
// allocation or serialization failure cannot publish a partial timer view.
class RaidTimerNotificationBatch {
public:
    RaidTimerNotificationBatch();
    ~RaidTimerNotificationBatch();

    size_t size() const;
    PacketGuard* packet(size_t index);

private:
    friend bool BuildRaidTimerNotificationBatch(
        const RaidPhaseRuntimeSnapshot&,
        uint64_t,
        RaidTimerNotificationBatch*);

    typedef std::vector<PacketGuard*> PacketList;

    void Clear();

    PacketList packets_;

    RaidTimerNotificationBatch(const RaidTimerNotificationBatch&);
    RaidTimerNotificationBatch& operator=(
        const RaidTimerNotificationBatch&);
};

// Projects the authoritative runtime clock to target notifications:
//   running -> global NOTI595 key(0,0), every PVF SET TIMER key, NOTI596 type 0
//   break   -> global NOTI595 key(0,0), NOTI596 type 1
//   cleared/timed-out -> an intentionally empty batch
// now_seconds must be the epoch used by the same advanced runtime snapshot.
bool BuildRaidTimerNotificationBatch(
    const RaidPhaseRuntimeSnapshot& snapshot,
    uint64_t now_seconds,
    RaidTimerNotificationBatch* batch);

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_TIMER_NOTIFICATION_LIFECYCLE_H_
