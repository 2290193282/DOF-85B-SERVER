#ifndef OLDSRV_BOSS_ROOM_CONDITION_POLICY_H_
#define OLDSRV_BOSS_ROOM_CONDITION_POLICY_H_

#include "old_data/PVF/map/datamanager/map_runtime.h"

namespace boss_room_condition_policy {

inline bool HasConditionMonsters(const CDungeon* dungeon) {
    if (!dungeon) return false;
    if (dungeon->isLegacyBossRoomConditionEnabled()) return true;
    const DungeonBossRoomEntranceConfig& config =
        dungeon->getBossRoomEntranceConfig();
    // [no check enter boss room] removes the entrance lock, not the hunt
    // objectives/conditional residents needed by the authored clear action.
    return config.present && config.no_check_enter_boss_room &&
        config.clear_condition.condition_type ==
            DUNGEON_BOSS_CLEAR_CONDITION_HUNT_MONSTER &&
        !config.clear_condition.hunt_monsters.empty();
}

}  // namespace boss_room_condition_policy
#endif
