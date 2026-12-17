#include "old_game/activity/reward/growth_booster_abi.h"

#include "old_data/PVF/pvp_mission/fair_pvp_equipment_script.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "common/manager/global_tools.h"

#include <stdint.h>
#include <stdio.h>

#include <string>

namespace {

class GrowthPowerUnloadGuard {
public:
    ~GrowthPowerUnloadGuard() { unloadRDARScriptFile(); }
};

bool ReadGrowthPowerInt(int& output) {
    bool success = false;
    output = ScanInt(&success);
    return success;
}

bool ReadGrowthPowerIntOrClose(const char* close_tag,
                               int& output,
                               bool& closed) {
    bool is_type = false;
    bool success = false;
    std::string type;
    output = ScanTypeOrInt(is_type, type, success, true);
    if (!success) {
        return false;
    }
    if (is_type) {
        closed = type == close_tag;
        return closed;
    }
    closed = false;
    return true;
}

int ReadGrowthPowerTag(std::string& tag) {
    int token_type = 3;
    int integer_value = 0;
    if (!ScanAnyData(token_type, tag, integer_value, true)) {
        return 0;
    }
    return token_type == 2 ? 1 : -1;
}

int ReadGrowthPowerString(std::string& value) {
    int token_type = 3;
    int integer_value = 0;
    if (!ScanAnyData(token_type, value, integer_value, true)) {
        return 0;
    }
    return token_type == 0 ? 1 : -1;
}

bool ImportEnchantCharmRewards(STGrowthPowerData& data) {
    while (true) {
        STEnchantCharmReward reward;
        bool closed = false;
        if (!ReadGrowthPowerIntOrClose("[/enchant charm reward]",
                                       reward.section_index,
                                       closed)) {
            return false;
        }
        if (closed) {
            return !data.enchant_charm_rewards.empty();
        }
        if (!ReadGrowthPowerInt(reward.item_index) ||
            !ReadGrowthPowerInt(reward.item_count)) {
            return false;
        }
        for (std::vector<STEnchantCharmReward>::const_iterator it =
                 data.enchant_charm_rewards.begin();
             it != data.enchant_charm_rewards.end(); ++it) {
            if (it->section_index == reward.section_index) {
                return false;
            }
        }
        data.enchant_charm_rewards.push_back(reward);
    }
}

bool ImportBreakAwaySections(STGrowthPowerData& data) {
    while (true) {
        int section_index = 0;
        bool closed = false;
        if (!ReadGrowthPowerIntOrClose("[/breakaway section]",
                                       section_index,
                                       closed)) {
            return false;
        }
        if (closed) {
            return !data.break_away_sections.empty();
        }
        int low_level = 0;
        int high_level = 0;
        if (!ReadGrowthPowerInt(low_level) ||
            !ReadGrowthPowerInt(high_level) || high_level < low_level) {
            return false;
        }
        STBreakAwaySection section;
        section.index = static_cast<uint8_t>(section_index);
        section.low_level = static_cast<uint8_t>(low_level);
        section.high_level = static_cast<uint8_t>(high_level);
        data.break_away_sections.push_back(section);
    }
}

bool ImportExpRewards(STGrowthPowerData& data) {
    while (true) {
        int section_index = 0;
        bool closed = false;
        if (!ReadGrowthPowerIntOrClose("[/exp reward]",
                                       section_index,
                                       closed)) {
            return false;
        }
        if (closed) {
            return !data.exp_rewards.empty();
        }
        int gained_exp_bonus_rate = 0;
        int clear_reward_exp_bonus_rate = 0;
        int additional_reward_rate = 0;
        if (!ReadGrowthPowerInt(gained_exp_bonus_rate) ||
            !ReadGrowthPowerInt(clear_reward_exp_bonus_rate) ||
            !ReadGrowthPowerInt(additional_reward_rate)) {
            return false;
        }
        STExpReward reward;
        reward.section_index = static_cast<uint8_t>(section_index);
        reward.gained_exp_bonus_rate =
            static_cast<uint8_t>(gained_exp_bonus_rate);
        reward.clear_reward_exp_bonus_rate =
            static_cast<uint8_t>(clear_reward_exp_bonus_rate);
        reward.additional_reward_rate =
            static_cast<uint8_t>(additional_reward_rate);
        data.exp_rewards.push_back(reward);
    }
}

bool ImportGrowthPowerPackageRewards(STGrowthPowerData& data) {
    while (true) {
        std::string tag;
        if (ReadGrowthPowerTag(tag) != 1) {
            return false;
        }
        if (tag == "[/package reward]") {
            return !data.package_rewards.empty();
        }
        if (tag != "[group]") {
            return false;
        }

        std::string job_tag;
        // The job identity is a STRING whose value includes brackets (for
        // example "[swordman]"); it is not a structural TYPE token.
        if (ReadGrowthPowerString(job_tag) != 1 ||
            !checkValiedJobName(job_tag.c_str())) {
            fprintf(stderr,
                    "[PVF][GrowthPower] invalid package job tag=%s groups=%u\n",
                    job_tag.c_str(),
                    static_cast<unsigned int>(data.package_rewards.size()));
            return false;
        }
        const int character_job = getCharacterJob(job_tag.c_str());
        int rank = 0;
        if (!ReadGrowthPowerInt(rank)) {
            fprintf(stderr,
                    "[PVF][GrowthPower] missing package rank job=%s\n",
                    job_tag.c_str());
            return false;
        }
        const int package_key =
            makeFairPVPEquipmentPackageKey(character_job, rank);

        FairPvpEquipmentPackageList package_list;
        if (ReadGrowthPowerTag(tag) != 1 ||
            tag != "[package selection]") {
            fprintf(stderr,
                    "[PVF][GrowthPower] package selection missing job=%s "
                    "rank=%d tag=%s\n",
                    job_tag.c_str(), rank, tag.c_str());
            return false;
        }
        while (tag == "[package selection]") {
            FairPvpEquipmentPackage package;
            while (true) {
                int item_index = 0;
                bool closed = false;
                if (!ReadGrowthPowerIntOrClose("[/package selection]",
                                               item_index,
                                               closed)) {
                    return false;
                }
                if (closed) {
                    break;
                }
                int item_count = 0;
                if (!ReadGrowthPowerInt(item_count)) {
                    fprintf(stderr,
                            "[PVF][GrowthPower] package item count missing "
                            "job=%s rank=%d item=%d\n",
                            job_tag.c_str(), rank, item_index);
                    return false;
                }
                STStackablePackageData package_data;
                package_data.item_index = item_index;
                package_data.item_count = item_count;
                package.push_back(package_data);
            }
            if (package.empty()) {
                return false;
            }
            package_list.push_back(package);

            if (ReadGrowthPowerTag(tag) != 1) {
                return false;
            }
        }
        if (tag != "[/group]" || package_list.empty() ||
            data.package_rewards.find(package_key) !=
                data.package_rewards.end()) {
            fprintf(stderr,
                    "[PVF][GrowthPower] package group close/duplicate "
                    "job=%s rank=%d key=%d tag=%s selections=%u\n",
                    job_tag.c_str(), rank, package_key, tag.c_str(),
                    static_cast<unsigned int>(package_list.size()));
            return false;
        }
        data.package_rewards.insert(
            std::make_pair(package_key, package_list));
    }
}

}  // namespace

namespace {

struct BoosterScriptToken {
    BoosterScriptToken() : type(DNF_TOK_ERROR), int_value(0), text() {}

    DNFLEX_TOKEN type;
    int int_value;
    std::string text;
};

BoosterScriptToken ReadBoosterToken() {
    BoosterScriptToken token;
    float float_value = 0.0f;
    token.type = ScanAll(&token.int_value, &float_value, &token.text);
    return token;
}

bool IsBoosterInteger(const BoosterScriptToken& token) {
    return token.type == DNF_TOK_DECIMAL ||
           token.type == DNF_TOK_HEXADECIMAL;
}

bool IsBoosterTag(const BoosterScriptToken& token, const char* expected) {
    return token.type == DNF_TOK_TYPE && token.text == expected;
}

bool ReadBoosterByte(uint8_t* output, bool allow_zero) {
    const BoosterScriptToken token = ReadBoosterToken();
    if (output == 0 || !IsBoosterInteger(token) || token.int_value < 0 ||
        token.int_value > 255 || (!allow_zero && token.int_value == 0)) {
        return false;
    }
    *output = static_cast<uint8_t>(token.int_value);
    return true;
}

bool ReadBoosterScalarSection(const char* close_tag,
                              uint8_t* output,
                              bool allow_zero) {
    return ReadBoosterByte(output, allow_zero) &&
           IsBoosterTag(ReadBoosterToken(), close_tag);
}

bool ReadBoosterPoints(BoosterGageData* data) {
    while (1) {
        const BoosterScriptToken first = ReadBoosterToken();
        if (IsBoosterTag(first, "[/booster point]")) {
            return !data->booster_points.empty();
        }
        if (!IsBoosterInteger(first) || first.int_value <= 0) {
            return false;
        }

        uint8_t point = 0;
        if (!ReadBoosterByte(&point, true)) {
            return false;
        }
        BoosterPoint entry;
        entry.item_index = static_cast<uint32_t>(first.int_value);
        entry.point = point;
        data->booster_points.push_back(entry);
    }
}

}  // namespace

// IDA_EA: 0x8911EE3
// IDA_NAME: _Z17importGrowthPowerPcP17STGrowthPowerData
// DEMANGLED: importGrowthPower(char *,STGrowthPowerData *)
int importGrowthPower(char* filename, STGrowthPowerData* data) {
    if (!data) {
        return 0;
    }

    if (!loadRDARScriptFile("", filename)) {
        fprintf(stderr, "[PVF][GrowthPower] load failed file=%s\n",
                filename ? filename : "<null>");
        return 0;
    }
    GrowthPowerUnloadGuard unload;

    data->break_away_sections.clear();
    data->exp_rewards.clear();
    data->package_rewards.clear();
    data->enchant_charm_rewards.clear();

    enum GrowthPowerField {
        kEnchantCharmReward = 1u << 0,
        kBreakAwaySection = 1u << 1,
        kExpReward = 1u << 2,
        kPackageReward = 1u << 3
    };
    const unsigned int required_fields =
        kEnchantCharmReward | kBreakAwaySection | kExpReward |
        kPackageReward;
    unsigned int seen_fields = 0;

    while (true) {
        std::string tag;
        const int scan_result = ReadGrowthPowerTag(tag);
        if (scan_result == 0) {
            break;
        }
        if (scan_result < 0) {
            fprintf(stderr,
                    "[PVF][GrowthPower] non-tag root token after fields=0x%x\n",
                    seen_fields);
            return 0;
        }

        unsigned int field = 0;
        bool imported = false;
        if (tag == "[enchant charm reward]") {
            field = kEnchantCharmReward;
            imported = ImportEnchantCharmRewards(*data);
        } else if (tag == "[breakaway section]") {
            field = kBreakAwaySection;
            imported = ImportBreakAwaySections(*data);
        } else if (tag == "[exp reward]") {
            field = kExpReward;
            imported = ImportExpRewards(*data);
        } else if (tag == "[package reward]") {
            field = kPackageReward;
            imported = ImportGrowthPowerPackageRewards(*data);
        } else {
            fprintf(stderr,
                    "[PVF][GrowthPower] unknown root tag=%s fields=0x%x\n",
                    tag.c_str(), seen_fields);
            return 0;
        }
        if (!imported || (seen_fields & field) != 0u) {
            fprintf(stderr,
                    "[PVF][GrowthPower] field import failed tag=%s "
                    "duplicate=%d fields=0x%x enchant=%u breakaway=%u "
                    "exp=%u packages=%u\n",
                    tag.c_str(), (seen_fields & field) != 0u ? 1 : 0,
                    seen_fields,
                    static_cast<unsigned int>(
                        data->enchant_charm_rewards.size()),
                    static_cast<unsigned int>(data->break_away_sections.size()),
                    static_cast<unsigned int>(data->exp_rewards.size()),
                    static_cast<unsigned int>(data->package_rewards.size()));
            return 0;
        }
        seen_fields |= field;
    }

    const bool complete = seen_fields == required_fields &&
                          data->enchant_charm_rewards.size() == 6u &&
                          data->break_away_sections.size() == 1u &&
                          data->exp_rewards.size() == 6u;
    if (!complete) {
        fprintf(stderr,
                "[PVF][GrowthPower] incomplete fields=0x%x required=0x%x "
                "enchant=%u breakaway=%u exp=%u packages=%u\n",
                seen_fields, required_fields,
                static_cast<unsigned int>(data->enchant_charm_rewards.size()),
                static_cast<unsigned int>(data->break_away_sections.size()),
                static_cast<unsigned int>(data->exp_rewards.size()),
                static_cast<unsigned int>(data->package_rewards.size()));
    }
    return complete ? 1 : 0;
}

// IDA_EA: 0x8913A7E
// IDA_NAME: _Z17importBoosterGagePcP15BoosterGageData
// DEMANGLED: importBoosterGage(char *,BoosterGageData *)
int importBoosterGage(char* filename, BoosterGageData* data) {
    if (!data || !filename) {
        return 0;
    }

    if (!loadRDARScriptFile("", filename)) {
        return 0;
    }

    data->booster_points.clear();
    data->max_gage = 0;
    data->sub_gage = 0;
    data->reward_multiple = 0;
    data->random_box_type = 0;

    if (!IsBoosterTag(ReadBoosterToken(), "[max gage]") ||
        !ReadBoosterScalarSection("[/max gage]", &data->max_gage, false) ||
        !IsBoosterTag(ReadBoosterToken(), "[sub gage]") ||
        !ReadBoosterScalarSection("[/sub gage]", &data->sub_gage, false) ||
        !IsBoosterTag(ReadBoosterToken(), "[reward multiple]") ||
        !ReadBoosterScalarSection("[/reward multiple]",
                                  &data->reward_multiple,
                                  false) ||
        !IsBoosterTag(ReadBoosterToken(), "[booster point]") ||
        !ReadBoosterPoints(data) ||
        !IsBoosterTag(ReadBoosterToken(), "[randombox type]") ||
        !ReadBoosterByte(&data->random_box_type, false) ||
        ReadBoosterToken().type != DNF_TOK_EOF) {
        return 0;
    }
    return 1;
}
