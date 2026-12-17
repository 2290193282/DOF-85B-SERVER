#include "old_data/PVF/dungeon/advance_altar_dungeon_script.h"

#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/common/strict_rdar_reader.h"

namespace advancealtar {

// IDA_EA: 0x88990BA
// IDA_NAME: _ZN12advancealtar9StageType12getStageTypeERKSsRNS0_1TE
// DEMANGLED: advancealtar::StageType::getStageType(std::string const&,advancealtar::StageType::T &)
bool StageType::getStageType(const std::string& name, T& type) {
    // The original accepts every text token.  Only "survival" selects the
    // survival value; all other tokens, including "normal", select normal.
    type = name == "survival" ? SURVIVAL : NORMAL;
    return true;
}

}  // namespace advancealtar

namespace {

bool ReadRewardItem(const strict_rdar::Token& type_token,
                    advancealtar::_RewardItem& item) {
    if (type_token.type != DNF_TOK_STRING) {
        return false;
    }

    advancealtar::RewardItemType::T type =
        advancealtar::RewardItemType::NORMAL;
    if (!advancealtar::RewardItemType::getRewardItemType(type_token.text,
                                                         type)) {
        return false;
    }

    int item_id = 0;
    int item_count = 0;
    if (!strict_rdar::ReadInteger(&item_id) ||
        !strict_rdar::ReadInteger(&item_count)) {
        return false;
    }

    item.reward_type = type;
    item.item_id = item_id;
    item.item_count = item_count;
    return true;
}

bool ReadRewardList(std::vector<advancealtar::_RewardItem>* rewards,
                    const char* closing_tag) {
    if (rewards == 0 || closing_tag == 0) {
        return false;
    }
    for (;;) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_TYPE) {
            return token.text == closing_tag;
        }
        advancealtar::_RewardItem reward;
        if (!ReadRewardItem(token, reward)) {
            return false;
        }
        rewards->push_back(reward);
    }
}

}  // namespace

// IDA_EA: 0x88F20A4
// IDA_NAME: _Z28ImportAdvanceAltarDungeonTagP15STDungeonScriptSsPKc
// DEMANGLED: ImportAdvanceAltarDungeonTag(STDungeonScript *,std::string,char const*)
int ImportAdvanceAltarDungeonTag(STDungeonScript* script,
                                 std::string tag,
                                 const char* filename) {
    (void)filename;

    if (tag == "[defense dungeon]") {
        script->defense_dungeon = ScanInt(static_cast<bool*>(0)) != 0;
        return 1;
    }

    if (tag == "[advance altar type]") {
        std::string type_name;
        if (ScanStr(&type_name) == 1) {
            advancealtar::StageType::T type = advancealtar::StageType::NORMAL;
            if (advancealtar::StageType::getStageType(type_name, type)) {
                script->value_2ac = type;
            }
        }
        return 1;
    }

    if (tag == "[advance altar map]") {
        for (;;) {
            std::string difficulty_name;
            if (ScanStr(&difficulty_name) != 1) {
                break;
            }

            advancealtar::StageDifficulty::T difficulty =
                advancealtar::StageDifficulty::NONE;
            if (!advancealtar::StageDifficulty::getDifficulty(difficulty_name,
                                                               difficulty)) {
                break;
            }

            bool scanned = false;
            const int first_value = ScanInt(&scanned);
            if (!scanned) {
                break;
            }
            const int second_value = ScanInt(&scanned);
            if (!scanned) {
                break;
            }

            script->value_2b0[difficulty] = first_value;
            script->value_2bc[difficulty] = second_value;
        }
        return 1;
    }

    if (tag == "[advance altar clear reward]") {
        advancealtar::ClearRewardData parsed;
        bool difficulty_seen[3] = {false, false, false};
        for (;;) {
            const strict_rdar::Token difficulty_tag =
                strict_rdar::ReadToken();
            if (difficulty_tag.type != DNF_TOK_TYPE) {
                return 0;
            }
            if (difficulty_tag.text ==
                "[/advance altar clear reward]") {
                script->clear_reward_data = parsed;
                return 1;
            }

            int difficulty = -1;
            const char* closing_tag = 0;
            if (difficulty_tag.text == "[easy]") {
                difficulty = 0;
                closing_tag = "[/easy]";
            } else if (difficulty_tag.text == "[medium]") {
                difficulty = 1;
                closing_tag = "[/medium]";
            } else if (difficulty_tag.text == "[hard]") {
                difficulty = 2;
                closing_tag = "[/hard]";
            } else {
                return 0;
            }
            if (difficulty_seen[difficulty] ||
                !ReadRewardList(&parsed.reward_items[difficulty],
                                closing_tag)) {
                return 0;
            }
            difficulty_seen[difficulty] = true;
        }
    }

    if (tag == "[advance altar survival map]") {
        for (;;) {
            bool scanned = false;
            const int map_index = ScanInt(&scanned);
            if (!scanned) {
                break;
            }
            script->value_2c8.push_back(map_index);
        }
        return 1;
    }

    if (tag != "[advance altar survival clear reward]") {
        return 0;
    }

    advancealtar::SurvivalRewardData parsed;
    for (;;) {
        const strict_rdar::Token outer_tag = strict_rdar::ReadToken();
        if (outer_tag.type != DNF_TOK_TYPE) {
            return 0;
        }
        if (outer_tag.text ==
            "[/advance altar survival clear reward]") {
            script->survival_reward_data = parsed;
            return 1;
        }
        if (outer_tag.text != "[type]") {
            return 0;
        }

        advancealtar::RoundRewardData round_reward;
        if (!strict_rdar::ReadType("[round]") ||
            !strict_rdar::ReadInteger(&round_reward.begin_round) ||
            !strict_rdar::ReadInteger(&round_reward.end_round) ||
            !strict_rdar::ReadType("[/round]") ||
            !strict_rdar::ReadType("[list]") ||
            !ReadRewardList(&round_reward.reward_items, "[/list]") ||
            !strict_rdar::ReadType("[/type]")) {
            return 0;
        }
        parsed.round_reward_data.push_back(round_reward);
    }
}
