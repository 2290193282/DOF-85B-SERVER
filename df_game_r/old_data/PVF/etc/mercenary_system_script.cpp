#include "old_data/PVF/etc/mercenary_system_script.h"

#include "old_data/PVF/common/rdar_script.h"

#include <limits.h>
#include <stdint.h>

#include <string>
#include <utility>


namespace {

struct MercenaryScriptToken {
    MercenaryScriptToken()
        : type(DNF_TOK_ERROR), int_value(0), float_value(0.0f), text() {}

    DNFLEX_TOKEN type;
    int int_value;
    float float_value;
    std::string text;
};

MercenaryScriptToken ReadToken() {
    MercenaryScriptToken token;
    token.type =
        ScanAll(&token.int_value, &token.float_value, &token.text);
    return token;
}

bool IsInteger(const MercenaryScriptToken& token) {
    return token.type == DNF_TOK_DECIMAL ||
           token.type == DNF_TOK_HEXADECIMAL;
}

bool IsTag(const MercenaryScriptToken& token, const char* expected) {
    return token.type == DNF_TOK_TYPE && token.text == expected;
}

bool ReadInteger(int* output) {
    const MercenaryScriptToken token = ReadToken();
    if (output == 0 || !IsInteger(token)) {
        return false;
    }
    *output = token.int_value;
    return true;
}

bool ReadNumber(float* output) {
    const MercenaryScriptToken token = ReadToken();
    if (output == 0) {
        return false;
    }
    if (token.type == DNF_TOK_FLOAT) {
        *output = token.float_value;
        return true;
    }
    if (IsInteger(token)) {
        *output = static_cast<float>(token.int_value);
        return true;
    }
    return false;
}

bool ReadString(std::string* output) {
    const MercenaryScriptToken token = ReadToken();
    if (output == 0 || token.type != DNF_TOK_STRING) {
        return false;
    }
    *output = token.text;
    return true;
}

bool AddUnsigned(uint32_t* total, int value) {
    if (total == 0 || value < 0 ||
        static_cast<uint32_t>(value) > UINT_MAX - *total) {
        return false;
    }
    *total += static_cast<uint32_t>(value);
    return true;
}

bool ReadWeightedEntries(
    const char* close_tag,
    std::vector<std::pair<int, int> >* entries,
    uint32_t* total_probability) {
    if (entries == 0 || total_probability == 0) {
        return false;
    }
    while (1) {
        const MercenaryScriptToken first = ReadToken();
        if (IsTag(first, close_tag)) {
            return !entries->empty();
        }
        if (!IsInteger(first) || first.int_value <= 0) {
            return false;
        }
        int probability = 0;
        if (!ReadInteger(&probability) || probability <= 0 ||
            !AddUnsigned(total_probability, probability)) {
            return false;
        }
        entries->push_back(std::make_pair(probability, first.int_value));
    }
}

bool ReadRewardGroup(stMercenaryRewardGroup* group) {
    if (group == 0) {
        return false;
    }
    int group_probability = 0;
    if (!ReadInteger(&group_probability) || group_probability <= 0 ||
        !ReadString(&group->group_name)) {
        return false;
    }
    group->first_dword = static_cast<uint32_t>(group_probability);

    bool saw_mob_list = false;
    bool saw_item_list = false;
    while (1) {
        const MercenaryScriptToken tag = ReadToken();
        if (IsTag(tag, "[/reward group]")) {
            return saw_mob_list || saw_item_list;
        }
        if (IsTag(tag, "[mob index]") && !saw_mob_list) {
            saw_mob_list = true;
            if (!ReadWeightedEntries("[/mob index]",
                                     &group->first_rewards,
                                     &group->second_dword)) {
                return false;
            }
        } else if (IsTag(tag, "[item index]") && !saw_item_list) {
            saw_item_list = true;
            if (!ReadWeightedEntries("[/item index]",
                                     &group->second_rewards,
                                     &group->third_dword)) {
                return false;
            }
        } else {
            return false;
        }
    }
}

bool ReadCompetitionArea(stMercenaryCompetitionArea* area) {
    if (area == 0) {
        return false;
    }
    bool saw_world_map = false;
    bool saw_visible = false;
    bool saw_area_level = false;
    uint32_t group_probability_total = 0;

    while (1) {
        const MercenaryScriptToken tag = ReadToken();
        if (IsTag(tag, "[/competition area]")) {
            if (!saw_world_map) {
                return false;
            }
            const bool random_area = area->area_index == 0xffffu;
            if (!random_area &&
                (!saw_area_level || area->reward_groups.empty())) {
                return false;
            }
            area->value_10 = group_probability_total;
            return true;
        }
        if (IsTag(tag, "[world map]") && !saw_world_map) {
            int world_map = 0;
            if (!ReadInteger(&world_map) || world_map < -1 ||
                world_map > 0xffff) {
                return false;
            }
            area->area_index = static_cast<uint16_t>(world_map);
            saw_world_map = true;
        } else if (IsTag(tag, "[visible]") && !saw_visible) {
            int visible = 0;
            if (!ReadInteger(&visible) || visible < 0 || visible > 1) {
                return false;
            }
            area->visible = static_cast<uint8_t>(visible);
            saw_visible = true;
        } else if (IsTag(tag, "[area level]") && !saw_area_level) {
            int area_level = 0;
            if (!ReadInteger(&area_level) || area_level < 0 ||
                area_level > 0xffff) {
                return false;
            }
            area->value_14 = static_cast<uint16_t>(area_level);
            saw_area_level = true;
        } else if (IsTag(tag, "[reward group]")) {
            stMercenaryRewardGroup group;
            if (!ReadRewardGroup(&group) ||
                !AddUnsigned(&group_probability_total,
                             static_cast<int>(group.first_dword))) {
                return false;
            }
            area->reward_groups.push_back(group);
        } else {
            return false;
        }
    }
}

bool ReadRateSection(const char* close_tag,
                     std::vector<std::pair<int, float> >* rates) {
    if (rates == 0) {
        return false;
    }
    while (1) {
        const MercenaryScriptToken first = ReadToken();
        if (IsTag(first, close_tag)) {
            return !rates->empty();
        }
        if (!IsInteger(first)) {
            return false;
        }
        float multiplier = 0.0f;
        if (!ReadNumber(&multiplier) || multiplier < 0.0f) {
            return false;
        }
        rates->push_back(std::make_pair(first.int_value, multiplier));
    }
}

bool ReadCriticalSection(stMercenarySystemInfo* info) {
    if (info == 0 || !ReadString(&info->script_name)) {
        return false;
    }
    info->value_3c = 0;
    while (1) {
        const MercenaryScriptToken first = ReadToken();
        if (IsTag(first, "[/mercenary reward critical]")) {
            return !info->third_rates.empty();
        }
        if (!IsInteger(first) || first.int_value <= 0) {
            return false;
        }
        float multiplier = 0.0f;
        if (!ReadNumber(&multiplier) || multiplier < 0.0f ||
            !AddUnsigned(&info->value_3c, first.int_value)) {
            return false;
        }
        info->third_rates.push_back(
            std::make_pair(first.int_value, multiplier));
    }
}

}  // namespace


// IDA_EA: 0x89F6C50
// IDA_NAME: _Z30importMercenarySystemEtcScriptPKcP21stMercenarySystemInfo
// DEMANGLED: importMercenarySystemEtcScript(char const*,stMercenarySystemInfo*)
int importMercenarySystemEtcScript(const char* filename,
                                   stMercenarySystemInfo* info) {
    if (!loadRDARScriptFile("", filename)) {
        return 9;
    }
    if (!info) {
        return 12;
    }

    info->duration_sec = 3600;
    info->default_count = 200;
    info->level_ranges.clear();
    info->first_rates.clear();
    info->second_rates.clear();
    info->script_name.clear();
    info->third_rates.clear();
    info->value_3c = 0;
    info->competition_areas.clear();
    info->default_drop_rate_per_hour = 0;

    bool saw_base_time = false;
    bool saw_default_drop_rate = false;
    bool saw_period_rates = false;
    bool saw_avatar_rates = false;
    bool saw_critical_rates = false;
    while (1) {
        const MercenaryScriptToken token = ReadToken();
        if (token.type == DNF_TOK_EOF) {
            if (!saw_base_time || !saw_default_drop_rate ||
                !saw_period_rates || !saw_avatar_rates ||
                info->level_ranges.empty() ||
                info->competition_areas.empty()) {
                return 209;
            }
            return 0;
        }
        if (token.type != DNF_TOK_TYPE) {
            return 209;
        }
        const std::string& tag = token.text;
        if (tag == "[base time unit]") {
            int base_time_unit = 0;
            if (saw_base_time || !ReadInteger(&base_time_unit)) {
                return 41;
            }
            if (base_time_unit <= 0) {
                return 44;
            }
            info->duration_sec = static_cast<uint32_t>(base_time_unit);
            saw_base_time = true;
        } else if (tag == "[level base GoldItem Prob]") {
            int level = 0;
            int first = 0;
            int second = 0;
            if (!ReadInteger(&level) || level <= 0 || level > 0xffff) {
                return 54;
            }
            if (!ReadInteger(&first) || first < 0) {
                return 58;
            }
            if (!ReadInteger(&second) || second < 0) {
                return 62;
            }
            info->level_ranges.push_back(std::make_pair(
                level, std::make_pair(first, second)));
            if (static_cast<int>(info->default_count) > level) {
                info->default_count = static_cast<uint16_t>(level);
            }
        } else if (tag ==
                   "[mercenary default dropRate per hour]") {
            int default_drop_rate = 0;
            if (saw_default_drop_rate ||
                !ReadInteger(&default_drop_rate) ||
                default_drop_rate < 0 ||
                !IsTag(ReadToken(),
                       "[/mercenary default dropRate per hour]")) {
                return 80;
            }
            info->default_drop_rate_per_hour = default_drop_rate;
            saw_default_drop_rate = true;
        } else if (tag == "[mercenary reward per period]") {
            if (saw_period_rates ||
                !ReadRateSection("[/mercenary reward per period]",
                                 &info->first_rates)) {
                return 80;
            }
            saw_period_rates = true;
        } else if (tag == "[mercenary reward avatar bonus]") {
            if (saw_avatar_rates ||
                !ReadRateSection("[/mercenary reward avatar bonus]",
                                 &info->second_rates)) {
                return 97;
            }
            saw_avatar_rates = true;
        } else if (tag == "[mercenary reward critical]") {
            if (saw_critical_rates || !ReadCriticalSection(info)) {
                return 108;
            }
            saw_critical_rates = true;
        } else if (tag == "[competition area]") {
            stMercenaryCompetitionArea area;
            if (!ReadCompetitionArea(&area)) {
                return 143;
            }
            info->competition_areas.push_back(area);
        } else {
            return 209;
        }
    }
}
