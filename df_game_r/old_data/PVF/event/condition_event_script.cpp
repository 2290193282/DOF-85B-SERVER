#include "old_data/PVF/event/condition_event_script.h"

#include "old_data/PVF/common/rdar_script.h"

#include <string>
#include <utility>

namespace {

struct ConditionDungeonToken {
    ConditionDungeonToken() : type(DNF_TOK_ERROR), int_value(0), text() {}

    DNFLEX_TOKEN type;
    int int_value;
    std::string text;
};

ConditionDungeonToken ReadConditionDungeonToken() {
    ConditionDungeonToken token;
    float float_value = 0.0f;
    token.type = ScanAll(&token.int_value, &float_value, &token.text);
    return token;
}

bool IsConditionDungeonInteger(const ConditionDungeonToken& token) {
    return token.type == DNF_TOK_DECIMAL ||
           token.type == DNF_TOK_HEXADECIMAL;
}

bool IsConditionDungeonTag(const ConditionDungeonToken& token,
                           const char* expected) {
    return token.type == DNF_TOK_TYPE && token.text == expected;
}

bool ReadConditionDungeonIndexList(ConditionLevelChkDungeon* info) {
    while (1) {
        const ConditionDungeonToken token = ReadConditionDungeonToken();
        if (IsConditionDungeonTag(token, "[/unable dungeon]")) {
            return !info->dungeon_indexes.empty();
        }
        if (!IsConditionDungeonInteger(token) || token.int_value < 0) {
            return false;
        }
        info->dungeon_indexes.push_back(token.int_value);
    }
}

bool ReadConditionDungeonMaxLevels(ConditionLevelChkDungeon* info) {
    while (1) {
        const ConditionDungeonToken dungeon = ReadConditionDungeonToken();
        if (IsConditionDungeonTag(dungeon,
                                  "[/apply max level by dungeon]")) {
            return !info->max_level_by_dungeon.empty();
        }
        const ConditionDungeonToken maximum = ReadConditionDungeonToken();
        if (!IsConditionDungeonInteger(dungeon) || dungeon.int_value < 0 ||
            !IsConditionDungeonInteger(maximum) || maximum.int_value <= 0 ||
            !info->max_level_by_dungeon.insert(
                std::make_pair(dungeon.int_value, maximum.int_value)).second) {
            return false;
        }
    }
}

}  // namespace


// IDA_EA: 0x890E868
// IDA_NAME: _Z26importConditionEventScriptPKcP20stConditionEventInfo
// DEMANGLED: importConditionEventScript(char const*,stConditionEventInfo *)
int importConditionEventScript(const char* filename,
                               stConditionEventInfo* info) {
    if (!loadRDARScriptFile("", filename)) {
        return 0;
    }

    std::string tag;
    std::string unused;
    (void)unused;
    bool success = false;

    while (ScanType(tag, true) == 1) {
        if (tag == "[id]") {
            const int value = ScanInt(&success);
            if (!success) {
                break;
            }
            info->first_dword = value;
        } else if (tag == "[condition match]") {
            while (1) {
                const int key = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int first = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int second = ScanInt(&success);
                if (!success) {
                    break;
                }
                info->condition_matches.insert(
                    std::make_pair(key, std::make_pair(first, second)));
            }
        } else if (tag == "[condition reward]") {
            while (1) {
                const int key = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int item_id = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int item_count = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int mail_reward = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int quick_party = ScanInt(&success);
                if (!success) {
                    break;
                }

                stConditionEventRewardInfo reward;
                reward.first_dword = item_id;
                reward.second_dword = item_count;
                reward.first_flag = mail_reward != 0;
                reward.second_flag = quick_party != 0;
                info->condition_rewards.insert(std::make_pair(key, reward));
            }
        } else if (tag == "[condition quick party add reward]") {
            while (1) {
                const int key = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int item_id = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int item_count = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int mail_reward = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int quick_party = ScanInt(&success);
                if (!success) {
                    break;
                }

                stConditionEventRewardInfo reward;
                reward.first_dword = item_id;
                reward.second_dword = item_count;
                reward.first_flag = mail_reward != 0;
                reward.second_flag = quick_party != 0;
                info->quick_party_rewards.insert(
                    std::make_pair(key, reward));
            }
        }
    }

    return 1;
}

// IDA_EA: 0x8913891
// IDA_NAME: _Z36importConditionEventChkDungeonScriptPKcP24ConditionLevelChkDungeon
// DEMANGLED: importConditionEventChkDungeonScript(char const*,ConditionLevelChkDungeon *)
int importConditionEventChkDungeonScript(const char* filename,
                                         ConditionLevelChkDungeon* info) {
    if (filename == 0 || info == 0 ||
        !loadRDARScriptFile("", filename)) {
        return 0;
    }

    info->dungeon_indexes.clear();
    info->max_level_by_dungeon.clear();
    if (!IsConditionDungeonTag(ReadConditionDungeonToken(),
                               "[apply level]")) {
        return 0;
    }
    const ConditionDungeonToken min_level = ReadConditionDungeonToken();
    if (!IsConditionDungeonInteger(min_level) || min_level.int_value < 0) {
        return 0;
    }
    info->min_level = min_level.int_value;
    if (!IsConditionDungeonTag(ReadConditionDungeonToken(),
                               "[unable dungeon]") ||
        !ReadConditionDungeonIndexList(info) ||
        !IsConditionDungeonTag(ReadConditionDungeonToken(),
                               "[apply max level by dungeon]") ||
        !ReadConditionDungeonMaxLevels(info) ||
        ReadConditionDungeonToken().type != DNF_TOK_EOF) {
        return 0;
    }
    return 1;
}
