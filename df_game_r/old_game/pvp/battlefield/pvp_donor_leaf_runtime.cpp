#include "old_game/pvp/battlefield/battle_field.h"
#include "old_game/pvp/battlefield/war_field_runtime.h"
#include "old_game/pvp/match/league_match_static_state_runtime.h"

// These donor leaves restore existing old-server member identities.  Their
// current typed owners and layouts remain authoritative; none emits packets
// or introduces a new gameplay caller.

// IDA_EA: 0x830A708
// IDA_NAME: _ZN13CBattle_Field11GetFieldMobEiR11map_monster
// Donor: CBattle_Field/GetFieldMob.inc
bool CBattle_Field::GetFieldMob(int unique_id, map_monster& monster_out) {
    std::map<int, map_monster>::iterator monster;
    monster = GetCurrentMapInfo()->monsters_.find(unique_id);
    if (monster == GetCurrentMapInfo()->monsters_.end()) {
        return false;
    }
    {
        map_monster copy(monster->second);
        monster_out = copy;
    }
    return true;
}

// IDA_EA: 0x86B9578
// IDA_NAME: _ZN8WarField11GetFieldMobEiR11map_monster
// Donor: WarField/GetFieldMob.inc.  Only the shared MapInfo at +0x08 is
// accessed; the restored WarField's additional room state stays untouched.
bool WarField::GetFieldMob(int unique_id, map_monster& monster_out) {
    std::map<int, map_monster>::iterator monster;
    monster = map_info_.monsters_.find(unique_id);
    if (monster == map_info_.monsters_.end()) {
        return false;
    }
    {
        map_monster copy(monster->second);
        monster_out = copy;
    }
    return true;
}

// IDA_EA: 0x855E49E
// IDA_NAME: _ZN12CLeagueMatch16_GetOppositeTeamEi
// Donor: CLeagueMatch/_GetOppositeTeam.inc
int CLeagueMatch::_GetOppositeTeam(int team) {
    switch (team) {
    case 1:
        return 2;
    case 2:
        return 1;
    default:
        break;
    }
    return team;
}
