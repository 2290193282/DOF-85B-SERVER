#include "old_data/PVF/town/datamanager/village_attacked_script.h"

#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_game/world/region/world_value_types.h"

#include <stdint.h>

#include <string>

namespace {

enum VillageAttackedImportResult {
    kVillageAttackedImportSuccess = 0,
    kVillageAttackedImportOpenFailed = 6527,
    kVillageAttackedImportMalformed = 6544,
    kVillageAttackedImportUnexpectedTag = 6548,
    kVillageAttackedImportIncomplete = 6552
};

bool ScanRequiredInt32(int32_t& output) {
    bool success = false;
    output = static_cast<int32_t>(ScanInt(&success));
    return success;
}

// Reads the first integer of a variable-length row or its exact closing tag.
// The RDAR lexer consumes a token on every scan, so using ScanTypeOrInt here
// is required to prove that a section was closed by the expected tag.
bool ScanIntegerOrClose(const char* close_tag,
                        int32_t& output,
                        bool& closed) {
    bool is_type = false;
    bool success = false;
    std::string type;
    const int value = ScanTypeOrInt(is_type, type, success, true);
    if (!success) {
        return false;
    }
    if (is_type) {
        closed = type == close_tag;
        return closed;
    }
    closed = false;
    output = static_cast<int32_t>(value);
    return true;
}

int ScanTopLevelTag(std::string& tag) {
    int token_type = 3;
    int integer_value = 0;
    if (!ScanAnyData(token_type, tag, integer_value, true)) {
        return 0;
    }
    return token_type == 2 ? 1 : -1;
}

bool ImportAttackedMapInfo(stVillageAttacked_t& script) {
    while (true) {
        stAttackedMapInfo_t row;
        int32_t value = 0;
        bool closed = false;
        if (!ScanIntegerOrClose("[/attacked map info]",
                                value,
                                closed)) {
            return false;
        }
        if (closed) {
            return !script.empty();
        }
        row.village = static_cast<uint32_t>(value);
        if (!ScanRequiredInt32(value)) {
            return false;
        }
        row.area = static_cast<uint32_t>(value);
        if (!ScanRequiredInt32(value)) {
            return false;
        }
        row.monster_group = static_cast<uint32_t>(value);
        if (!ScanRequiredInt32(value)) {
            return false;
        }
        row.reward_group = static_cast<uint32_t>(value);
        script.push_back(row);
    }
}

bool ImportSpecificAttackedGroupInfo(stVillageAttacked_t& script) {
    while (true) {
        STSpecificAttackedGroupInfo row;
        bool closed = false;
        if (!ScanIntegerOrClose("[/specific attacked group info]",
                                row.group_index,
                                closed)) {
            return false;
        }
        if (closed) {
            return !script.specific_attacked_group_info.empty();
        }
        for (int index = 0; index < 4; ++index) {
            if (!ScanRequiredInt32(row.parameters[index])) {
                return false;
            }
        }
        script.specific_attacked_group_info.push_back(row);
    }
}

bool ImportSpecificAttackedGroupRewards(stVillageAttacked_t& script) {
    while (true) {
        STSpecificAttackedGroupReward row;
        bool closed = false;
        if (!ScanIntegerOrClose("[/specific attacked group reward]",
                                row.group_index,
                                closed)) {
            return false;
        }
        if (closed) {
            return !script.specific_attacked_group_rewards.empty();
        }
        for (int index = 0; index < 3; ++index) {
            if (!ScanRequiredInt32(row.parameters[index])) {
                return false;
            }
        }
        script.specific_attacked_group_rewards.push_back(row);
    }
}

bool ImportUnusualSpecificMonsterRewards(stVillageAttacked_t& script) {
    while (true) {
        std::string tag;
        const int scan_result = ScanTopLevelTag(tag);
        if (scan_result != 1) {
            return false;
        }
        if (tag == "[/unusual specific monster reward]") {
            return !script.unusual_specific_monster_rewards.empty();
        }
        if (tag != "[monster index]") {
            return false;
        }

        STUnusualSpecificMonsterReward monster;
        if (!ScanRequiredInt32(monster.monster_index)) {
            return false;
        }
        while (true) {
            STUnusualSpecificMonsterRewardItem reward;
            bool closed = false;
            if (!ScanIntegerOrClose("[/monster index]",
                                    reward.item_index,
                                    closed)) {
                return false;
            }
            if (closed) {
                break;
            }
            if (!ScanRequiredInt32(reward.weight)) {
                return false;
            }
            monster.rewards.push_back(reward);
        }
        if (monster.rewards.empty()) {
            return false;
        }
        script.unusual_specific_monster_rewards.push_back(monster);
    }
}

bool ImportBossMonsterKillRewardMail(stVillageAttacked_t& script) {
    while (true) {
        STBossMonsterKillRewardMail row;
        bool closed = false;
        if (!ScanIntegerOrClose("[/boss monster kill reward mail]",
                                row.condition_index,
                                closed)) {
            return false;
        }
        if (closed) {
            return !script.boss_monster_kill_reward_mail.empty();
        }
        if (!ScanRequiredInt32(row.item_index) ||
            !ScanRequiredInt32(row.item_count)) {
            return false;
        }
        script.boss_monster_kill_reward_mail.push_back(row);
    }
}

bool ImportPoppingDropItems(stVillageAttacked_t& script) {
    while (true) {
        STVillageAttackedPoppingDropItem row;
        bool closed = false;
        if (!ScanIntegerOrClose("[/popping drop item]",
                                row.parameters[0],
                                closed)) {
            return false;
        }
        if (closed) {
            return !script.popping_drop_items.empty();
        }
        for (int index = 1; index < 4; ++index) {
            if (!ScanRequiredInt32(row.parameters[index])) {
                return false;
            }
        }
        script.popping_drop_items.push_back(row);
    }
}

bool ImportDungeonClearCountRewards(stVillageAttacked_t& script) {
    while (true) {
        STDungeonClearCountReward row;
        bool closed = false;
        if (!ScanIntegerOrClose("[/dungeon clear count reward]",
                                row.clear_count,
                                closed)) {
            return false;
        }
        if (closed) {
            return !script.dungeon_clear_count_rewards.empty();
        }
        if (!ScanRequiredInt32(row.item_index) ||
            !ScanRequiredInt32(row.item_count)) {
            return false;
        }
        script.dungeon_clear_count_rewards.push_back(row);
    }
}

bool ImportTimeEventAttackedMonsterList(stVillageAttacked_t& script) {
    STTimeEventAttackedMonsterList group;
    if (!ScanRequiredInt32(group.event_index)) {
        return false;
    }
    while (true) {
        STTimeEventAttackedMonster row;
        bool closed = false;
        if (!ScanIntegerOrClose("[/time event attacked monster list]",
                                row.parameters[0],
                                closed)) {
            return false;
        }
        if (closed) {
            break;
        }
        for (int index = 1; index < 9; ++index) {
            if (!ScanRequiredInt32(row.parameters[index])) {
                return false;
            }
        }
        group.monsters.push_back(row);
    }
    if (group.monsters.empty()) {
        return false;
    }
    script.time_event_attacked_monster_lists.push_back(group);
    return true;
}

bool ImportTimeEventAttackedMonsterMapLinks(stVillageAttacked_t& script) {
    STTimeEventAttackedMonsterMapLinkList group;
    if (!ScanRequiredInt32(group.event_index)) {
        return false;
    }
    while (true) {
        STTimeEventAttackedMonsterMapLink row;
        bool closed = false;
        // The released CN script uses the same tag for opening and closing.
        if (!ScanIntegerOrClose("[time event attacked monster map link]",
                                row.monster_index,
                                closed)) {
            return false;
        }
        if (closed) {
            break;
        }
        if (!ScanRequiredInt32(row.village) ||
            !ScanRequiredInt32(row.area) ||
            !ScanRequiredInt32(row.dungeon_index)) {
            return false;
        }
        group.links.push_back(row);
    }
    if (group.links.empty()) {
        return false;
    }
    script.time_event_attacked_monster_map_links.push_back(group);
    return true;
}

}  // namespace

// IDA_EA: 0x89093EE
// IDA_NAME: _Z27importVillageAttackedScriptPKcR19stVillageAttacked_t
// DEMANGLED: importVillageAttackedScript(char const*,stVillageAttacked_t &)
int importVillageAttackedScript(const char* filename,
                                stVillageAttacked_t& script) {
    if (!loadRDARScriptFile("", filename)) {
        return kVillageAttackedImportOpenFailed;
    }

    script.clear_script_data();
    bool saw_attacked_map_info = false;
    bool saw_specific_group_info = false;
    bool saw_specific_group_reward = false;
    bool saw_unusual_reward = false;
    bool saw_boss_mail = false;
    bool saw_popping_drop = false;
    bool saw_clear_reward = false;

    std::string tag;
    while (true) {
        const int scan_result = ScanTopLevelTag(tag);
        if (scan_result == 0) {
            break;
        }
        if (scan_result < 0) {
            return kVillageAttackedImportMalformed;
        }

        if (tag == "[attacked map info]" && !saw_attacked_map_info) {
            saw_attacked_map_info = ImportAttackedMapInfo(script);
            if (!saw_attacked_map_info) {
                return kVillageAttackedImportMalformed;
            }
        } else if (tag == "[specific attacked group info]" &&
                   !saw_specific_group_info) {
            saw_specific_group_info = ImportSpecificAttackedGroupInfo(script);
            if (!saw_specific_group_info) {
                return kVillageAttackedImportMalformed;
            }
        } else if (tag == "[specific attacked group reward]" &&
                   !saw_specific_group_reward) {
            saw_specific_group_reward =
                ImportSpecificAttackedGroupRewards(script);
            if (!saw_specific_group_reward) {
                return kVillageAttackedImportMalformed;
            }
        } else if (tag == "[unusual specific monster reward]" &&
                   !saw_unusual_reward) {
            saw_unusual_reward =
                ImportUnusualSpecificMonsterRewards(script);
            if (!saw_unusual_reward) {
                return kVillageAttackedImportMalformed;
            }
        } else if (tag == "[boss monster kill reward mail]" &&
                   !saw_boss_mail) {
            saw_boss_mail = ImportBossMonsterKillRewardMail(script);
            if (!saw_boss_mail) {
                return kVillageAttackedImportMalformed;
            }
        } else if (tag == "[popping drop item]" && !saw_popping_drop) {
            saw_popping_drop = ImportPoppingDropItems(script);
            if (!saw_popping_drop) {
                return kVillageAttackedImportMalformed;
            }
        } else if (tag == "[dungeon clear count reward]" &&
                   !saw_clear_reward) {
            saw_clear_reward = ImportDungeonClearCountRewards(script);
            if (!saw_clear_reward) {
                return kVillageAttackedImportMalformed;
            }
        } else if (tag == "[time event attacked monster list]") {
            if (!ImportTimeEventAttackedMonsterList(script)) {
                return kVillageAttackedImportMalformed;
            }
        } else if (tag == "[time event attacked monster map link]") {
            if (!ImportTimeEventAttackedMonsterMapLinks(script)) {
                return kVillageAttackedImportMalformed;
            }
        } else {
            return kVillageAttackedImportUnexpectedTag;
        }
    }

    if (!saw_attacked_map_info || !saw_specific_group_info ||
        !saw_specific_group_reward || !saw_unusual_reward ||
        !saw_boss_mail || !saw_popping_drop || !saw_clear_reward ||
        script.time_event_attacked_monster_lists.size() != 3u ||
        script.time_event_attacked_monster_map_links.size() != 3u) {
        return kVillageAttackedImportIncomplete;
    }
    return kVillageAttackedImportSuccess;
}
