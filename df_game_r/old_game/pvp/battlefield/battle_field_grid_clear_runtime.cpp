#include "old_game/pvp/battlefield/battle_field.h"

#include "old_data/PVF/map/datamanager/dungeon_runtime.h"

// IDA_EA: 0x830A0E8
// IDA_NAME: _ZN13CBattle_Field16check_grid_clearEv
// DEMANGLED: CBattle_Field::check_grid_clear(void)
int CBattle_Field::check_grid_clear() {
    MapInfo* const map_info = GetCurrentMapInfo();
    if (!map_info) {
        return 0;
    }
    dungeon_runtime::MapMoveMonster cart_projection;
    const bool has_golden_cart =
        dungeon_runtime::IsGoldenCommerceDungeon(dungeon_index_) &&
        dungeon_runtime::GetMapMoveMonsterProjection(
            dungeon_index_, 0, &cart_projection);
    for (std::map<int, map_monster>::const_iterator it =
             map_info->monsters_.begin();
         it != map_info->monsters_.end(); ++it) {
        const map_monster& monster = it->second;

        // CN12 MAP [monster team] == 0 denotes player-side NPCs.  The
        // official entrance maps 8001 / 17129 / 17163 retain 3 / 1 / 3 of
        // these after every enemy dies (LOG.zip, 2026-09-12).  They stay in
        // MapInfo for script interactions, but are not room-clear targets.
        // Enemy APCs use the ordinary enemy team 100 as well.
        if (monster.assigned_team_ == 0) {
            continue;
        }

        // The cart is a protected map-move controller object, not an enemy
        // clear target.  It remains in MapInfo for UID/HP/SDC authority, but
        // must not keep every escort room (including the boss room) uncleared.
        if (has_golden_cart &&
            monster.monster_id_ == cart_projection.monster_id) {
            continue;
        }

        // Original check_grid_clear copies map_monster at EBP-0x360 and
        // compares the dword at EBP-0x334: +0x2c is assigned_team_, not
        // +0x30 spawn_weight_.  Fixed enemy APCs have weight 0 and must still
        // block room/boss clear (CN12 Ghent MAP32503, APC10409).
        if (monster.assigned_team_ == 100 && monster.packet_value_13_ == 0) {
            return 0;
        }
    }
    return 1;
}
