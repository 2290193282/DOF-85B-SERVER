#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_STATE_SYNC_NOTIFICATION_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_STATE_SYNC_NOTIFICATION_H_

#include <stddef.h>
#include <stdint.h>

#include <vector>

class PacketGuard;

namespace raid {

struct RaidPhaseRuntimeSnapshot;

// Owns the complete initial board-state projection of one started (or
// rejoined) Raid phase runtime: one NOTI584 dungeon-state list followed by
// one NOTI582 symbol list.  Both packets are fully serialized before the
// caller commits the gameplay transition, so a partial board view can never
// be published.
class RaidStateSyncNotificationBatch {
public:
    RaidStateSyncNotificationBatch();
    ~RaidStateSyncNotificationBatch();

    size_t size() const;
    PacketGuard* packet(size_t index);

private:
    friend bool BuildRaidStateSyncNotificationBatch(
        const RaidPhaseRuntimeSnapshot&,
        RaidStateSyncNotificationBatch*);

    typedef std::vector<PacketGuard*> PacketList;

    void Clear();

    PacketList packets_;

    RaidStateSyncNotificationBatch(const RaidStateSyncNotificationBatch&);
    RaidStateSyncNotificationBatch& operator=(
        const RaidStateSyncNotificationBatch&);
};

// Projects every runtime dungeon state and symbol onto the target client's
// status-board wire model.  Dungeon states use the client-proven encoding
// (open=0, close=1, hide=2, clear=3); symbols require a resolved PVF wire id.
bool BuildRaidStateSyncNotificationBatch(
    const RaidPhaseRuntimeSnapshot& snapshot,
    RaidStateSyncNotificationBatch* batch);

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_STATE_SYNC_NOTIFICATION_H_
