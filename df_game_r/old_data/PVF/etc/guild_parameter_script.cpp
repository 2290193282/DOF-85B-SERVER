#include "old_data/PVF/etc/guild_parameter_script.h"

#include "old_data/PVF/common/rdar_script.h"

#include <string.h>

#include <string>
#include <vector>


typedef char GuildParameterScript_Size_Must_Be_0x128[
    (sizeof(GuildParameterScript) == 0x128) ? 1 : -1];

// IDA_EA: 0x83704AE
// IDA_NAME: _ZN20GuildParameterScript5clearEv
// DEMANGLED: GuildParameterScript::clear(void)
GuildParameterScript* GuildParameterScript::clear() {
    guild_create_cost = 0;
    guild_point_acquirement_ratio = 0;
    guild_exp_prob_count = 0;
    guild_level_demand_for_agit = 0;
    guild_exp_book.clear();
    guild_level_demand_for_buying_exp_book = 0;
    agit_upgrade_info.clear();
    guild_storage_upgrade_info.clear();
    guild_exp_weight.clear();
    guild_exp_member_weight.clear();
    guild_levelup_price.clear();
    today_guild_member_weight = 0.0;
    guild_fund_condition[0] = 0;
    guild_fund_condition[1] = 0;
    guild_fund_condition[2] = 0;
    guild_fund_condition_weight = 0.0;
    guild_mail = 0;
    beginner_guild_alarm.clear();
    memset(guild_levelup_params, 0, 0x88u);
    return this;
}

// IDA_EA: 0x837058A
// IDA_NAME: _ZN20GuildParameterScriptC2Ev
// DEMANGLED: GuildParameterScript::GuildParameterScript(void)
GuildParameterScript::GuildParameterScript()
    : guild_exp_book(),
      agit_upgrade_info(),
      guild_storage_upgrade_info(),
      guild_exp_weight(),
      guild_exp_member_weight(),
      guild_levelup_price(),
      beginner_guild_alarm() {
    clear();
}

// IDA_EA: 0x837D542
// IDA_NAME: _ZN20GuildParameterScriptD2Ev
// DEMANGLED: GuildParameterScript::~GuildParameterScript()
GuildParameterScript::~GuildParameterScript() {
}

// IDA_EA: 0x89795DE
// IDA_NAME: _ZN20GuildParameterScript17getGuildExpWeightEi
// DEMANGLED: GuildParameterScript::getGuildExpWeight(int)
int32_t GuildParameterScript::getGuildExpWeight(int32_t level) {
    std::map<int, int>::iterator it = guild_exp_weight.find(level);
    if (it != guild_exp_weight.end()) {
        return it->second;
    }
    return 0;
}

// IDA_EA: 0x8979648
// IDA_NAME: _ZN20GuildParameterScript20getGuildLevelUpParamEi
// DEMANGLED: GuildParameterScript::getGuildLevelUpParam(int)
STGuildLevelUpParam* GuildParameterScript::getGuildLevelUpParam(
    int32_t level) {
    if (level <= 0 || level > 16) {
        return 0;
    }
    return &guild_levelup_params[level - 1];
}

// IDA_EA: 0x8979672
// IDA_NAME: _ZN20GuildParameterScript15getGuildExpBookEi
// DEMANGLED: GuildParameterScript::getGuildExpBook(int)
int32_t GuildParameterScript::getGuildExpBook(int32_t value) {
    std::map<int, int>::iterator it = guild_exp_book.find(value);
    if (it != guild_exp_book.end()) {
        return it->second;
    }
    return 0;
}

// IDA_EA: 0x89796DC
// IDA_NAME: _ZN20GuildParameterScript23getGuildAgitUpgradeInfoEi
// DEMANGLED: GuildParameterScript::getGuildAgitUpgradeInfo(int)
STAgitUpgradeInfo* GuildParameterScript::getGuildAgitUpgradeInfo(
    int32_t value) {
    if (value - 1 >= static_cast<int32_t>(agit_upgrade_info.size())) {
        return 0;
    }
    return &agit_upgrade_info.at(value - 1);
}

// IDA_EA: 0x8979726
// IDA_NAME: _ZN20GuildParameterScript23getGuildCargoUpradeInfoEi
// DEMANGLED: GuildParameterScript::getGuildCargoUpradeInfo(int)
STGuildStorageUpgradeInfo* GuildParameterScript::getGuildCargoUpradeInfo(
    int32_t value) {
    for (std::vector<STGuildStorageUpgradeInfo>::iterator it =
             guild_storage_upgrade_info.begin();
         it != guild_storage_upgrade_info.end();
         ++it) {
        if (it->values[0] == value) {
            return &*it;
        }
    }
    return 0;
}

// IDA_EA: 0x89797A4
// IDA_NAME: _ZN20GuildParameterScript15getLevelupPriceEii
// DEMANGLED: GuildParameterScript::getLevelupPrice(int,int)
int32_t GuildParameterScript::getLevelupPrice(int32_t index, int32_t value) {
    for (int32_t i = static_cast<int32_t>(guild_levelup_price.size()) - 1;
         i >= 0;
         --i) {
        if (guild_levelup_price[i].first <= value) {
            return 10000 * guild_levelup_price[i].second[index];
        }
    }
    return 10000 * guild_levelup_price[0].second[index];
}

// IDA_EA: 0x8979864
// IDA_NAME: _ZN20GuildParameterScript12getExpWeightEi
// DEMANGLED: GuildParameterScript::getExpWeight(int)
long double GuildParameterScript::getExpWeight(int32_t value) {
    for (int32_t i = static_cast<int32_t>(guild_exp_member_weight.size()) - 1;
         i >= 0;
         --i) {
        if (guild_exp_member_weight[i].first <= value) {
            return guild_exp_member_weight[i].second;
        }
    }
    return guild_exp_member_weight[0].second;
}

// IDA_EA: 0x8978D48
// IDA_NAME: _Z26importGuildParameterScriptP20GuildParameterScriptPKc
// DEMANGLED: importGuildParameterScript(GuildParameterScript *,char const*)
int importGuildParameterScript(GuildParameterScript* script,
                               const char* filename) {
    if (!script || !loadRDARScriptFile("", filename)) {
        return 0;
    }

    GuildParameterScript* target = script;
    target->clear();

    enum GuildField {
        kGuildFundCondition = 1u << 0,
        kBeginnerGuildAlarm = 1u << 1,
        kTodayGuildMemberWeight = 1u << 2,
        kGuildCreateCost = 1u << 3,
        kGuildLevelupCost = 1u << 4,
        kGuildLevelupPrice = 1u << 5,
        kGuildPointAcquirementRatio = 1u << 6,
        kGuildExpProb = 1u << 7,
        kGuildExpWeight = 1u << 8,
        kGuildExpMemberWeight = 1u << 9,
        kGuildMail = 1u << 10,
        kGuildLevelDemandForAgit = 1u << 11,
        kGuildLevelDemandForBook = 1u << 12,
        kGuildExpBook = 1u << 13,
        kAgitUpgradeInfo = 1u << 14,
        kGuildStorageUpgradeInfo = 1u << 15,
        kGuildParameterEnd = 1u << 16
    };
    const unsigned int required_fields =
        kGuildFundCondition | kBeginnerGuildAlarm |
        kTodayGuildMemberWeight | kGuildCreateCost |
        kGuildLevelupCost | kGuildLevelupPrice |
        kGuildPointAcquirementRatio | kGuildExpProb |
        kGuildExpWeight | kGuildExpMemberWeight | kGuildMail |
        kGuildLevelDemandForAgit | kGuildLevelDemandForBook |
        kGuildExpBook | kAgitUpgradeInfo |
        kGuildStorageUpgradeInfo | kGuildParameterEnd;
    unsigned int seen_fields = 0;

    std::string tag;
    while (true) {
        int token_type = 3;
        int token_value = 0;
        if (!ScanAnyData(token_type, tag, token_value, true)) {
            break;
        }
        if (token_type != 2) {
            return 0;
        }

        unsigned int field = 0;
        if (tag == "[guild fund condition]") {
            field = kGuildFundCondition;
            bool success = false;
            for (int index = 0; index < 3; ++index) {
                target->guild_fund_condition[index] = ScanInt(&success);
                if (!success) {
                    return 0;
                }
            }
            target->guild_fund_condition_weight = ScanFloat(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[beginner guild alarm]") {
            field = kBeginnerGuildAlarm;
            while (true) {
                bool is_type = false;
                std::string alarm_or_type;
                if (!ScanTypeOrStr(is_type, alarm_or_type, true)) {
                    return 0;
                }
                if (is_type) {
                    if (alarm_or_type != "[/beginner guild alarm]") {
                        return 0;
                    }
                    break;
                }
                target->beginner_guild_alarm.push_back(alarm_or_type);
            }
            if (target->beginner_guild_alarm.size() != 6u) {
                return 0;
            }
        } else if (tag == "[today guild member weight]") {
            field = kTodayGuildMemberWeight;
            bool success = false;
            target->today_guild_member_weight = ScanFloat(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[guild create cost]") {
            field = kGuildCreateCost;
            bool success = false;
            target->guild_create_cost = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[guild levelup cost]") {
            field = kGuildLevelupCost;
            bool levels[17] = {};
            for (int index = 0; index < 17; ++index) {
                bool success = false;
                const int level = ScanInt(&success);
                if (!success || level <= 0 || level > 17 ||
                    levels[level - 1]) {
                    return 0;
                }
                levels[level - 1] = true;
                target->guild_levelup_params[level - 1].value_04 =
                    ScanInt(&success);
                if (!success) {
                    return 0;
                }
                target->guild_levelup_params[level - 1].value_00 =
                    ScanInt(&success);
                if (!success) {
                    return 0;
                }
            }
        } else if (tag == "[guild levelup price]") {
            field = kGuildLevelupPrice;
            while (true) {
                bool is_type = false;
                bool success = false;
                std::string close_tag;
                const int member_count = ScanTypeOrInt(
                    is_type, close_tag, success, true);
                if (!success) {
                    return 0;
                }
                if (is_type) {
                    if (close_tag != "[/guild levelup price]") {
                        return 0;
                    }
                    break;
                }
                std::vector<int> prices;
                prices.reserve(17u);
                for (int index = 0; index < 17; ++index) {
                    prices.push_back(ScanInt(&success));
                    if (!success) {
                        return 0;
                    }
                }
                target->guild_levelup_price.push_back(
                    std::make_pair(member_count, prices));
            }
            if (target->guild_levelup_price.empty()) {
                return 0;
            }
        } else if (tag == "[guild point acquirement ratio]") {
            field = kGuildPointAcquirementRatio;
            bool success = false;
            target->guild_point_acquirement_ratio =
                ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[guild exp prob]") {
            field = kGuildExpProb;
            bool success = false;
            target->guild_exp_prob_count =
                static_cast<int8_t>(ScanInt(&success));
            if (!success || target->guild_exp_prob_count <= 0) {
                return 0;
            }
        } else if (tag == "[guild exp weight]") {
            field = kGuildExpWeight;
            if (!(seen_fields & kGuildExpProb) ||
                target->guild_exp_prob_count <= 0) {
                return 0;
            }
            for (int index = 0; target->guild_exp_prob_count > index;
                 ++index) {
                bool success = false;
                const int start = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                const int end = ScanInt(&success);
                if (!success || end < start) {
                    return 0;
                }
                const int weight = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                for (int level = start; level <= end; ++level) {
                    std::pair<std::map<int, int>::iterator, bool> result =
                        target->guild_exp_weight.insert(
                            std::make_pair(level, weight));
                    if (!result.second) {
                        return 0;
                    }
                }
            }
        } else if (tag == "[guild exp member weight]") {
            field = kGuildExpMemberWeight;
            while (true) {
                bool is_type = false;
                bool success = false;
                std::string close_tag;
                const int member_count = ScanTypeOrInt(
                    is_type, close_tag, success, true);
                if (!success) {
                    return 0;
                }
                if (is_type) {
                    if (close_tag != "[/guild exp member weight]") {
                        return 0;
                    }
                    break;
                }
                const double weight = ScanFloat(&success);
                if (!success) {
                    return 0;
                }
                target->guild_exp_member_weight.push_back(
                    std::make_pair(member_count, weight));
            }
            if (target->guild_exp_member_weight.empty()) {
                return 0;
            }
        } else if (tag == "[guild mail]") {
            field = kGuildMail;
            bool success = false;
            target->guild_mail = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[guild level demand for agit]") {
            field = kGuildLevelDemandForAgit;
            bool success = false;
            target->guild_level_demand_for_agit =
                ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[guild exp book]") {
            field = kGuildExpBook;
            for (int index = 0; index < 3; ++index) {
                bool success = false;
                const int key = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                const int value = ScanInt(&success);
                if (!success ||
                    !target->guild_exp_book.insert(
                         std::make_pair(key, value)).second) {
                    return 0;
                }
            }
        } else if (tag ==
                   "[guild level demand for buying guild exp book]") {
            field = kGuildLevelDemandForBook;
            bool success = false;
            target->guild_level_demand_for_buying_exp_book =
                ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[agit upgrade info]") {
            field = kAgitUpgradeInfo;
            for (int index = 0; index < 5; ++index) {
                STAgitUpgradeInfo info;
                bool success = false;
                for (int value_index = 0; value_index < 4;
                     ++value_index) {
                    info.values[value_index] = ScanInt(&success);
                    if (!success) {
                        return 0;
                    }
                }
                target->agit_upgrade_info.push_back(info);
            }
        } else if (tag == "[guild storage upgrade info]") {
            field = kGuildStorageUpgradeInfo;
            while (true) {
                STGuildStorageUpgradeInfo info;
                bool is_type = false;
                bool success = false;
                std::string close_tag;
                info.values[0] = ScanTypeOrInt(
                    is_type, close_tag, success, true);
                if (!success) {
                    return 0;
                }
                if (is_type) {
                    if (close_tag != "[/guild storage upgrade info]") {
                        return 0;
                    }
                    break;
                }
                for (int value_index = 1; value_index < 5;
                     ++value_index) {
                    info.values[value_index] = ScanInt(&success);
                    if (!success) {
                        return 0;
                    }
                }
                target->guild_storage_upgrade_info.push_back(info);
            }
            if (target->guild_storage_upgrade_info.empty()) {
                return 0;
            }
        } else if (tag == "[guild parameter end]") {
            field = kGuildParameterEnd;
        } else {
            return 0;
        }

        if ((seen_fields & field) != 0u) {
            return 0;
        }
        seen_fields |= field;
        if (field == kGuildParameterEnd) {
            break;
        }
    }

    if (seen_fields != required_fields ||
        target->agit_upgrade_info.size() != 5u ||
        target->guild_storage_upgrade_info.size() != 3u ||
        target->guild_exp_member_weight.size() != 16u ||
        target->guild_levelup_price.size() != 16u ||
        target->guild_exp_weight.size() != 99u) {
        return 0;
    }

    int trailing_type = 3;
    int trailing_value = 0;
    std::string trailing_text;
    return ScanAnyData(trailing_type,
                       trailing_text,
                       trailing_value,
                       true) == 0
               ? 1
               : 0;
}
