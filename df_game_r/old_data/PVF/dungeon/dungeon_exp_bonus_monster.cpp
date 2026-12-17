#include "old_data/PVF/dungeon/dungeon_exp_bonus_monster.h"

#include <set>
#include <string>
#include <vector>

#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"

DungeonExpBonusMonster::DungeonExpBonusMonster()
    : monster_id(-1), exp_bonus(0) {}

// CLIENT_EA: tag id 0xEF0/case 3824 dispatches at 0x02134386 to
// 0x021385B3.  Each client 0x1c record reads numeric monster_id, requires
// literal [EXP], then reads one int32 at 0x02138637 before append
// @0x02138664.  The semantic server record omits client container internals.
int ImportDungeonExpBonusMonsterTag(STDungeonScript* script,
                                    const std::string& tag) {
    if (tag != "[dungeon exp bonus monster]") {
        return 0;
    }
    if (!script || !script->dungeon_exp_bonus_monsters.empty()) {
        return -1;
    }

    std::vector<DungeonExpBonusMonster> parsed;
    std::set<int32_t> monster_ids;
    for (;;) {
        bool is_type = false;
        bool success = false;
        std::string text;
        const int monster_id =
            ScanTypeOrInt(is_type, text, success, true);
        if (is_type) {
            if (text != "[/dungeon exp bonus monster]" || parsed.empty()) {
                return -1;
            }
            script->dungeon_exp_bonus_monsters.swap(parsed);
            return 1;
        }
        if (!success || monster_id <= 0 ||
            !monster_ids.insert(static_cast<int32_t>(monster_id)).second) {
            return -1;
        }

        std::string value_type;
        if (ScanType(value_type, true) != 1 || value_type != "[EXP]") {
            return -1;
        }
        const int exp_bonus = ScanInt(&success);
        if (!success || exp_bonus <= 0) {
            return -1;
        }

        DungeonExpBonusMonster record;
        record.monster_id = static_cast<int32_t>(monster_id);
        record.exp_bonus = static_cast<int32_t>(exp_bonus);
        parsed.push_back(record);
    }
}
