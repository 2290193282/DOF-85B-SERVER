#include "old_data/PVF/stackable/stackable_script.h"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <set>

#include "common/config.h"
#include "old_data/PVF/common/arad_script_loader.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/common/script_value.h"
#include "common/manager/change_status_data.h"
#include "common/manager/global_tools.h"
#include "common/manager/striker_public_abi.h"

namespace {

const int kChangeCreatureActionType = 63;

struct StackableTagType {
    const char* tag;
    int type;
};

// CLIENT_EA: GetStackableActionTypeByName @ 0x01FF0280.
// This is the complete target-client comparison table. Do not append a
// server-invented value: CMD516 sends this byte back and the item prototype
// must compare against the same client enum.
const StackableTagType kStackableActionTypes[] = {
    {"[megaphone]", 22}, {"[account megaphone]", 23},
    {"[upgrade cargo]", 45}, {"[chatemoticon]", 46},
    {"[seria room deco]", 44}, {"[open guide book]", 48},
    {"[class change]", 49}, {"[character name change]", 54},
    {"[bingo]", 55}, {"[portable upgrade]", 56},
    {"[add fatigue]", 58}, {"[add mileage]", 71},
    {"[init dimension dungeon count]", 59},
    {"[candle golden wax]", 7}, {"[add avatar socket]", 33},
    {"[LotteryCount]", 57}, {"[level up ticket]", 39},
    {"[equipment purify]", 35},
    {"[emancipate growth item upgrade]", 61},
    {"[tournament ticket]", 60}, {"[cargo transport stone]", 62},
    {"[emblem collector]", 69}, {"[emblem convertor]", 47},
    {"[limited cube]", 4}, {"[change creature]", 63},
    {"[change creature random]", 84}, {"[change avatar]", 64},
    {"[counting coin]", 65}, {"[expert job store doll]", 66},
    {"[3rd chronicle ability enchant]", 3},
    {"[extend item period]", 68}, {"[repair equipment]", 72},
    {"[up layer despair dungeon]", 70},
    {"[protect equipment]", 73},
    {"[amplify protect equipment]", 74},
    {"[init roption unique change count]", 75},
    {"[repair coupon]", 38}, {"[quest clear]", 76},
    {"[achievement quest clear]", 96}, {"[riding]", 97},
    {"[move map]", 99}, {"[all quest clear]", 98},
    {"[add enter limit dungeonincount]", 101},
    {"[reset second grow skill cooltime]", 80},
    {"[create passive object]", 81},
    {"[random upgrade separate]", 82}, {"[ridable item]", 83},
    {"[change growth equipment]", 86},
    {"[upgrade wedding ring]", 87}, {"[love point coupon]", 89},
    {"[teleport to partner]", 90}, {"[bingo stamp]", 91},
    {"[portable genuine damage upgrade upgrede]", 92},
    {"[portable amplify]", 93}, {"[infinite upgrade]", 94},
    {"[infinite upgrade recipe]", 95}, {"[rent point]", 103},
    {"[creature growth]", 104}, {"[random recovery fatigue]", 105},
    {"[decrease tower of scream enter count]", 106},
    {"[quest clear coupon]", 107},
    {"[level up decision change]", 108},
    {"[throw random reward]", 109},
    {"[celebrate big transition]", 110},
    {"[change phoenix period]", 111}, {"[give goldcoin]", 112},
    {"[charm charging]", 113}, {"[set quest trigger]", 102},
    {"[absolute bind cube]", 114}, {"[lucky enchant deed]", 115},
    {"[increase chance lottery]", 117},
    {"[first awaken clear]", 116},
    {"[clear layer despair dungeon]", 118},
    {"[any quest clear]", 119}, {"[new portable upgrade]", 120},
    {"[new portable amplify]", 121},
    {"[new protect equipment]", 122},
    {"[new amplify protect equipment]", 123},
};

// Registered target files put these names below [action type], but the target
// client mapper above has no comparison for them. The loader diagnoses the
// producer and rejects the file instead of silently assigning action zero.
const char* const kClientUnmappedStackableActionTags[] = {
    "[add auctionpoint]", "[avatar inventory expansion]",
    "[decrease pcroom honey time]", "[free repair equipment]",
    "[event extexsion day item]", "[steampunk]",
};

const StackableTagType kStackableItemTypes[] = {
    {"[waste]", 0}, {"[waste instant item]", 0},
    {"[material]", 1}, {"[material instant item]", 1},
    {"[material expert job]", 2}, {"[recipe]", 3},
    {"[throw]", 4}, {"[set]", 5}, {"[legacy]", 6},
    {"[stackable legacy]", 7}, {"[stackable]", 7}, {"[quest]", 8},
    {"[creature]", 9}, {"[feed]", 10}, {"[etc]", 11},
    {"[only effect]", 12}, {"[upgradable legacy]", 13},
    {"[cera package]", 14}, {"[cera booster]", 15},
    {"[booster]", 16}, {"[booster random]", 17},
    {"[unlimited waste]", 18}, {"[quest receive]", 19},
    {"[avatar emblem]", 20}, {"[unlimited etc]", 21},
    {"[disguise]", 22}, {"[global effect]", 23},
    {"[expert town potion]", 24}, {"[contract]", 25},
    {"[multi upgradable legacy]", 26},
    {"[random upgradable legacy]", 26},
    {"[random goblin upgradable legacy]", 26},
    {"[random ss upgradable legacy]", 26},
    {"[multi upgradable legacy bonus cera]", 27},
    {"[enchant waste]", 28}, {"[upgrade limit cube]", 29},
    {"[tarot card lottery]", 30}, {"[tarot card]", 31},
    {"[town and dungeon]", 32},
    {"[unlimited town and dungeon]", 33},
    {"[booster selection]", 34}, {"[creature expitem]", 35},
    {"[dye]", 36}, {"[teleport potion]", 37},
    {"[usable cera package]", 38},
    {"[auto use special buff]", 39},
    {"[avatar gift]", 40},
    {"[equipment effect]", 41},
    {"[coupon]", 42},
    {"[random reward item]", 43},
    {"[gold kaleido]", 44},
    {"[quiz item]", 45},
    {"[random disguise]", 46},
    {"[couple room item]", 47},
    {"[scale effect]", 48},
    {"[roulette buff]", 49},
    {"[item upgrad buff usual upgrade]", 50},
    {"[item upgrad buff amplify upgrade]", 51},
    {"[apc legacy]", 52},
};

bool IsAvatarGiftType(int32_t value) {
    // The target CN client accepts these seven catalog filters.  Values 7/8
    // have no registered owner in this PVF and are not inferred as aliases.
    return (value >= 1 && value <= 6) || value == 9;
}

bool IsOneOfClientUnmappedPayloadValues(
    const std::vector<int>& values,
    const int* allowed,
    size_t allowed_count) {
    if (values.size() != 1u) {
        return false;
    }
    for (size_t index = 0u; index < allowed_count; ++index) {
        if (values[0] == allowed[index]) {
            return true;
        }
    }
    return false;
}

bool ValidateClientUnmappedAction(const STStackableScript& script) {
    const std::string& name = script.client_unmapped_action_name;
    const std::vector<int>& payload = script.values_1f0;
    if (name.empty()) {
        return true;
    }
    if (script.value_1ec != 0) {
        return false;
    }
    if (name == "[event extexsion day item]") {
        return script.value_1e4 == 0 && script.item.values_a8[0] == 0 &&
               script.use_action_packet_ == 0 && payload.empty();
    }
    if (name == "[steampunk]") {
        return script.value_1e4 == 24 && script.item.values_a8[0] == 0 &&
               script.use_action_packet_ == 1 && payload.empty();
    }
    if (name == "[add auctionpoint]") {
        const int allowed[] = {1, 10, 20, 50, 90, 100, 1000, 5000};
        return script.value_1e4 == 0 && script.item.values_a8[0] == 0 &&
               script.use_action_packet_ == 1 &&
               IsOneOfClientUnmappedPayloadValues(
                   payload, allowed, sizeof(allowed) / sizeof(allowed[0]));
    }
    if (name == "[avatar inventory expansion]") {
        const int allowed[] = {1};
        return script.value_1e4 == 11 && script.item.values_a8[0] == 0 &&
               script.use_action_packet_ == 1 &&
               IsOneOfClientUnmappedPayloadValues(
                   payload, allowed, sizeof(allowed) / sizeof(allowed[0]));
    }
    if (name == "[free repair equipment]") {
        return script.value_1e4 == 11 && script.item.values_a8[0] == 1 &&
               script.use_action_packet_ == 0 && payload.empty();
    }
    if (name == "[decrease pcroom honey time]") {
        const int allowed[] = {600, 1200, 1800, 2400, 3000, 3600};
        return script.value_1e4 == 11 && script.item.values_a8[0] == 0 &&
               script.use_action_packet_ == 0 &&
               script.metadata.must_use_at_pcbang == 1 &&
               IsOneOfClientUnmappedPayloadValues(
                   payload, allowed, sizeof(allowed) / sizeof(allowed[0]));
    }
    return false;
}

template <std::size_t Count>
bool ContainsStackableTag(const char* const (&tags)[Count],
                          const std::string& tag) {
    for (std::size_t index = 0; index < Count; ++index) {
        if (tag == tags[index]) return true;
    }
    return false;
}

int FindStackableType(const StackableTagType* types,
                      std::size_t count,
                      const std::string& tag) {
    for (std::size_t index = 0; index < count; ++index) {
        if (tag == types[index].tag) return types[index].type;
    }
    return -1;
}

int ReadRequiredStackableInteger(int32_t* output) {
    bool success = false;
    const int value = ScanInt(&success);
    if (!success) {
        return 0;
    }
    *output = value;
    return 1;
}

int ReadSharedEffectAnimationInteger(int32_t* output) {
    if (output == 0) {
        return 0;
    }

    // CLIENT_EA: ImportStackableScript_ParseSharedEffectAnimation
    // @ 0x02058450 calls PVF_TryReadInt32 @ 0x01F9C5B0 for this fourth
    // column.  The target archive has two official encodings: ordinary
    // numeric tokens in item 10002497 and signed decimal STRING tokens in
    // item 10004383.  The client consumes but does not materialize the latter
    // rows.  The server must validate and preserve both released forms rather
    // than dropping the whole registered item or weakening global ScanInt.
    bool is_string = false;
    bool success = false;
    std::string text;
    const int numeric_value = ScanStrOrInt(
        is_string, text, success, true);
    if (!success) {
        return 0;
    }
    if (!is_string) {
        *output = numeric_value;
        return 1;
    }
    if (text.empty()) {
        return 0;
    }

    errno = 0;
    char* end = 0;
    const long long parsed = ::strtoll(text.c_str(), &end, 10);
    if (errno == ERANGE || end == text.c_str() || end == 0 || *end != '\0') {
        return 0;
    }
    if (parsed >= INT_MIN && parsed <= INT_MAX) {
        *output = static_cast<int32_t>(parsed);
        return 1;
    }
    if (parsed >= 0 &&
        static_cast<unsigned long long>(parsed) <=
            static_cast<unsigned long long>(UINT_MAX)) {
        *output = static_cast<int32_t>(static_cast<uint32_t>(parsed));
        return 1;
    }
    return 0;
}

int StackableElementTypeFromName(const std::string& value) {
    if (value == "fire") return 0;
    if (value == "water") return 1;
    if (value == "dark") return 2;
    if (value == "light") return 3;
    if (value == "none" || value == "all") return 4;
    return -1;
}

int ReadElementAttackPoisonRow(
    StackableElementAttackPoisonMetadata* output) {
    StackableElementAttackPoisonMetadata row;
    std::string element_name;
    std::string target_selector;
    bool success = false;

    if (ScanStr(&element_name) != 1) return 0;
    row.element_type = StackableElementTypeFromName(element_name);
    row.effect_magnitude = ScanInt(&success);
    if (!success) return 0;
    row.duration_milliseconds = ScanInt(&success);
    if (!success) return 0;
    if (ScanStr(&target_selector) != 1) return 0;
    row.targets_myself = target_selector == "myself" ? 1 : 0;
    row.candidate_threshold = ScanInt(&success);
    if (!success) return 0;
    row.special_mode = ScanInt(&success);
    if (!success) return 0;

    *output = row;
    return 1;
}

int ReadEmancipateMaximum(std::map<int32_t, uint8_t>* output,
                          int32_t kind) {
    bool success = false;
    const int32_t value = ScanInt(&success);
    if (!success) return 0;
    output->insert(std::make_pair(kind, static_cast<uint8_t>(value)));
    return 1;
}

enum StackableParsedTokenType {
    STACKABLE_PARSED_STRING = 0,
    STACKABLE_PARSED_INTEGER = 1,
    STACKABLE_PARSED_TAG = 2,
};

int ReadStackableRandomApcRows(
    const char* expected_closing_tag,
    std::vector<StackableRandomApcMetadata>* output) {
    std::vector<StackableRandomApcMetadata> rows;
    while (true) {
        bool is_type = false;
        bool success = false;
        std::string closing_tag;
        StackableRandomApcMetadata row;
        row.ai_character_id = ScanTypeOrInt(
            is_type, closing_tag, success, true);
        if (!success) {
            return 0;
        }
        if (is_type) {
            if (closing_tag != expected_closing_tag || rows.empty()) {
                return 0;
            }
            output->insert(output->end(), rows.begin(), rows.end());
            return 1;
        }
        row.raw_parameter_1 = ScanInt(&success);
        if (!success) return 0;
        row.raw_parameter_2 = ScanInt(&success);
        if (!success) return 0;
        row.raw_parameter_3 = ScanInt(&success);
        if (!success) return 0;
        row.raw_parameter_4 = ScanInt(&success);
        if (!success) return 0;
        row.raw_parameter_5 = ScanInt(&success);
        if (!success) return 0;
        row.enabled = 1;
        rows.push_back(row);
    }
}

bool StackableScheduledFlavorTextTimeLess(
    const StackableScheduledFlavorTextMetadata& left,
    const StackableScheduledFlavorTextMetadata& right) {
    // The target comparator uses <=.  A strict comparator is required by the
    // C++ sorting contract, so equal timestamps retain encounter order on
    // the server while preserving the proved ascending-time invariant.
    return left.local_time32 < right.local_time32;
}

void SortStackableScheduledFlavorTextRows(
    std::vector<StackableScheduledFlavorTextMetadata>* output) {
    std::stable_sort(output->begin(), output->end(),
                     StackableScheduledFlavorTextTimeLess);
}

int ReadStackableScheduledFlavorTextRows(
    std::vector<StackableScheduledFlavorTextMetadata>* output) {
    std::vector<StackableScheduledFlavorTextMetadata> rows;
    while (true) {
        int token_type = -1;
        int numeric_value = 0;
        std::string token_text;
        if (!ScanAnyData(token_type, token_text, numeric_value, true)) {
            return 0;
        }
        if (token_type == STACKABLE_PARSED_TAG) {
            if (token_text != "[/scheduled flavor text]" || rows.empty()) {
                return 0;
            }
            output->insert(output->end(), rows.begin(), rows.end());
            SortStackableScheduledFlavorTextRows(output);
            return 1;
        }
        if (token_type != STACKABLE_PARSED_STRING) {
            return 0;
        }

        StackableScheduledFlavorTextMetadata row;
        row.source_datetime = token_text;
        if (!ScanAnyData(token_type, token_text, numeric_value, true) ||
            token_type != STACKABLE_PARSED_STRING) {
            return 0;
        }
        row.flavor_text = token_text;
        if (!ParseUsableDateTime19ToTime32(row.source_datetime,
                                           &row.local_time32)) {
            return 0;
        }
        rows.push_back(row);
    }
}

int ReadStackableActionLimitIndexSet(std::set<int32_t>* output) {
    std::set<int32_t> values;
    while (true) {
        bool is_type = false;
        bool success = false;
        std::string closing_tag;
        const int32_t value = ScanTypeOrInt(
            is_type, closing_tag, success, true);
        if (!success) {
            return 0;
        }
        if (is_type) {
            if (closing_tag != "[/stackable action limit index]" ||
                values.empty()) {
                return 0;
            }
            output->insert(values.begin(), values.end());
            return 1;
        }
        values.insert(value);
    }
}

int ReadStackableActionPairIndexMap(
    std::map<int32_t, int32_t>* output) {
    std::map<int32_t, int32_t> values;
    while (true) {
        bool is_type = false;
        bool success = false;
        std::string closing_tag;
        const int32_t lookup_index = ScanTypeOrInt(
            is_type, closing_tag, success, true);
        if (!success) {
            return 0;
        }
        if (is_type) {
            if (closing_tag != "[/stackable action pair indexes]" ||
                values.empty()) {
                return 0;
            }
            output->insert(values.begin(), values.end());
            return 1;
        }
        const int32_t paired_index = ScanTypeOrInt(
            is_type, closing_tag, success, true);
        if (!success || is_type) {
            return 0;
        }
        values.insert(std::make_pair(lookup_index, paired_index));
    }
}

int ReadStackableActionResultLimitIndexes(
    std::map<int32_t, std::vector<int32_t> >* indexes_by_group,
    std::map<int32_t, int32_t>* value_totals_by_group) {
    while (true) {
        bool success = false;
        const int32_t group_key = ScanInt(&success);
        if (!success) {
            return 1;
        }
        const int32_t raw_limit_index = ScanInt(&success);
        if (!success) {
            return 0;
        }
        const int32_t value_delta = ScanInt(&success);
        if (!success) {
            return 0;
        }

        (*indexes_by_group)[group_key].push_back(raw_limit_index);
        std::pair<std::map<int32_t, int32_t>::iterator, bool> inserted =
            value_totals_by_group->insert(
                std::make_pair(group_key, value_delta));
        if (!inserted.second) {
            // Preserve the client's 32-bit modular addition without relying
            // on undefined signed-overflow behavior in the server compiler.
            inserted.first->second = static_cast<int32_t>(
                static_cast<uint32_t>(inserted.first->second) +
                static_cast<uint32_t>(value_delta));
        }
    }
}

void ReadStackableUsableDungeonIds(StackableScriptMetadata* metadata) {
    metadata->usable_dungeon_ids.clear();
    while (true) {
        bool success = false;
        const int32_t dungeon_or_restriction_id = ScanInt(&success);
        if (!success) {
            if (!metadata->usable_dungeon_ids.empty()) {
                metadata->usable_dungeon_tooltip_enabled = 1;
            }
            return;
        }
        // This namespace is not a strict dungeon.lst foreign key: the target
        // corpus legitimately includes 3054, 3056, and 3057.
        metadata->usable_dungeon_ids.insert(dungeon_or_restriction_id);
    }
}

int ReadStackableUsableEquipmentTypes(StackableScriptMetadata* metadata) {
    // Publish only a completely closed block.  These values become a
    // runtime allow-list, so accepting an unknown label or a mismatched
    // terminator would silently broaden/narrow item usability.
    std::vector<int32_t> parsed_types;
    while (true) {
        int token_type = -1;
        int numeric_value = 0;
        std::string token_text;
        if (!ScanAnyData(token_type, token_text, numeric_value, true)) {
            return 0;
        }
        if (token_type == STACKABLE_PARSED_STRING) {
            const int equipment_type = GetEquipmentType(token_text.c_str());
            if (equipment_type <
                    oldsrv::config::kOrdinaryEquipmentTypeFirst ||
                equipment_type >
                    oldsrv::config::kOrdinaryEquipmentTypeLast) {
                return 0;
            }
            parsed_types.push_back(equipment_type);
            continue;
        }
        if (token_type == STACKABLE_PARSED_TAG) {
            if (token_text != "[/usable equip type]") {
                return 0;
            }
            metadata->usable_equipment_types.insert(
                metadata->usable_equipment_types.end(),
                parsed_types.begin(), parsed_types.end());
            metadata->usable_equipment_types_configured = 1;
            return 1;
        }
        return 0;
    }
}

void ReadStackableUsableServerTypes(
    std::vector<StackableAction::UsableServerType>* output) {
    std::string server_type;
    while (ScanStr(&server_type) == 1) {
        output->push_back(
            static_cast<StackableAction::UsableServerType>(
                getStackableActionUsableServerType(server_type)));
    }
}

int ReadClosedStackableIntegerVector(
    const char* expected_closing_tag,
    size_t row_width,
    std::vector<int>* output) {
    std::vector<int> values;
    std::string closing_tag;
    while (true) {
        bool is_type = false;
        bool success = false;
        const int value = ScanTypeOrInt(
            is_type, closing_tag, success, true);
        if (!success) {
            return 0;
        }
        if (is_type) {
            if (closing_tag != expected_closing_tag || values.empty() ||
                row_width == 0u || (values.size() % row_width) != 0u) {
                return 0;
            }
            output->swap(values);
            return 1;
        }
        values.push_back(value);
    }
}

int ReadRequiredStackableClosingTag(const char* expected_closing_tag) {
    bool is_type = false;
    bool success = false;
    std::string closing_tag;
    ScanTypeOrInt(is_type, closing_tag, success, true);
    return success && is_type && closing_tag == expected_closing_tag;
}

int ReadClosedConvertBoostItems(
    std::vector<StackableConvertBoostItemMetadata>* output) {
    std::vector<StackableConvertBoostItemMetadata> rows;
    while (true) {
        bool is_type = false;
        bool success = false;
        std::string closing_tag;
        const int item_index = ScanTypeOrInt(
            is_type, closing_tag, success, true);
        if (!success) {
            return 0;
        }
        if (is_type) {
            if (closing_tag != "[/convert boost item]" || rows.empty()) {
                return 0;
            }
            output->swap(rows);
            return 1;
        }

        StackableConvertBoostItemMetadata row;
        row.item_index = item_index;
        if (ScanStr(&row.start_time) != 1 ||
            ScanStr(&row.end_time) != 1) {
            return 0;
        }
        rows.push_back(row);
    }
}

int ReadClosedSharedEffectAnimations(
    std::vector<StackableSharedEffectAnimationMetadata>* output) {
    std::vector<StackableSharedEffectAnimationMetadata> rows;
    while (true) {
        bool is_type = false;
        bool success = false;
        std::string closing_tag;
        const int raw_value_0 = ScanTypeOrInt(
            is_type, closing_tag, success, true);
        if (!success) {
            return 0;
        }
        if (is_type) {
            if (closing_tag != "[/shared effect ani]" || rows.empty()) {
                return 0;
            }
            output->swap(rows);
            return 1;
        }

        StackableSharedEffectAnimationMetadata row;
        row.raw_value_0 = raw_value_0;
        if (ScanStr(&row.animation_path) != 1 ||
            ScanStr(&row.raw_string_2) != 1 ||
            !ReadSharedEffectAnimationInteger(&row.raw_value_3) ||
            ScanStr(&row.mode) != 1) {
            return 0;
        }
        rows.push_back(row);
    }
}

int ReadClosedRandomImagePercentRows(
    std::vector<StackableRandomImagePercentMetadata>* output) {
    std::vector<StackableRandomImagePercentMetadata> rows;
    bool has_pending_integer = false;
    int pending_integer = 0;
    while (true) {
        StackableRandomImagePercentMetadata row;
        if (has_pending_integer) {
            row.raw_value_0 = pending_integer;
            has_pending_integer = false;
        } else {
            int token_type = -1;
            int value = 0;
            std::string text;
            if (!ScanAnyData(token_type, text, value, true)) {
                return 0;
            }
            if (token_type == STACKABLE_PARSED_TAG) {
                if (text != "[/chn random image percent]" || rows.empty()) {
                    return 0;
                }
                output->insert(output->end(), rows.begin(), rows.end());
                return 1;
            }
            if (token_type != STACKABLE_PARSED_INTEGER) {
                return 0;
            }
            row.raw_value_0 = value;
        }

        int token_type = -1;
        int value = 0;
        std::string text;
        if (!ScanAnyData(token_type, text, value, true) ||
            token_type != STACKABLE_PARSED_INTEGER) {
            return 0;
        }
        row.raw_value_1 = value;
        if (!ScanAnyData(token_type, text, value, true) ||
            token_type != STACKABLE_PARSED_INTEGER) {
            return 0;
        }
        row.raw_value_2 = value;

        while (true) {
            if (!ScanAnyData(token_type, text, value, true)) {
                return 0;
            }
            if (token_type == STACKABLE_PARSED_STRING) {
                if (row.animation_paths.size() == 3u) {
                    return 0;
                }
                row.animation_paths.push_back(text);
                continue;
            }
            if (row.animation_paths.size() < 2u ||
                row.animation_paths.size() > 3u) {
                return 0;
            }
            rows.push_back(row);
            if (token_type == STACKABLE_PARSED_INTEGER) {
                pending_integer = value;
                has_pending_integer = true;
                break;
            }
            if (token_type == STACKABLE_PARSED_TAG &&
                text == "[/chn random image percent]") {
                output->insert(output->end(), rows.begin(), rows.end());
                return 1;
            }
            return 0;
        }
    }
}

int ReadClosedDisguiseAppendages(
    std::vector<StackableDisguiseAppendageMetadata>* output) {
    std::vector<StackableDisguiseAppendageMetadata> rows;
    while (true) {
        int token_type = -1;
        int value = 0;
        std::string text;
        if (!ScanAnyData(token_type, text, value, true)) {
            return 0;
        }
        if (token_type == STACKABLE_PARSED_TAG) {
            if (text != "[/disguise appendage]" || rows.empty()) {
                return 0;
            }
            output->insert(output->end(), rows.begin(), rows.end());
            return 1;
        }
        if (token_type != STACKABLE_PARSED_STRING) {
            return 0;
        }

        StackableDisguiseAppendageMetadata row;
        row.property = text;
        if (!ScanAnyData(token_type, text, value, true) ||
            token_type != STACKABLE_PARSED_STRING) {
            return 0;
        }
        row.operation = text;
        if (!ScanAnyData(token_type, text, value, true) ||
            token_type != STACKABLE_PARSED_INTEGER) {
            return 0;
        }
        row.value = value;
        rows.push_back(row);
    }
}

int ReadClosedEmancipateGrowApplyGroups(
    std::vector<StackableEmancipateGrowApplyMetadata>* output) {
    std::vector<StackableEmancipateGrowApplyMetadata> rows;
    while (true) {
        int token_type = -1;
        int value = 0;
        std::string text;
        if (!ScanAnyData(token_type, text, value, true) ||
            token_type != STACKABLE_PARSED_TAG) {
            return 0;
        }
        if (text == "[/emancipate grow apply]") {
            if (rows.empty()) {
                return 0;
            }
            output->insert(output->end(), rows.begin(), rows.end());
            return 1;
        }
        if (text != "[group]") {
            return 0;
        }

        StackableEmancipateGrowApplyMetadata row;
        for (int index = 0; index != 6; ++index) {
            if (!ScanAnyData(token_type, text, value, true) ||
                token_type != STACKABLE_PARSED_INTEGER) {
                return 0;
            }
            row.values[index] = value;
        }
        rows.push_back(row);
    }
}

int ReadClosedEmancipateMaterialRevisions(
    std::vector<StackableEmancipateMaterialRevisionMetadata>* output) {
    std::vector<StackableEmancipateMaterialRevisionMetadata> rows;
    while (true) {
        int token_type = -1;
        int value = 0;
        std::string text;
        if (!ScanAnyData(token_type, text, value, true)) {
            return 0;
        }
        if (token_type == STACKABLE_PARSED_TAG) {
            if (text != "[/emancipate material revision]" || rows.empty()) {
                return 0;
            }
            output->insert(output->end(), rows.begin(), rows.end());
            return 1;
        }
        if (token_type != STACKABLE_PARSED_INTEGER) {
            return 0;
        }

        StackableEmancipateMaterialRevisionMetadata row;
        row.raw_value_0 = static_cast<int32_t>(value);
        if (!ScanAnyData(token_type, text, value, true) ||
            token_type != STACKABLE_PARSED_INTEGER) {
            return 0;
        }
        row.raw_value_1 = static_cast<int32_t>(value);
        rows.push_back(row);
    }
}

int ReadClosedStackableAppendagePaths(
    std::vector<std::string>* output) {
    std::vector<std::string> paths;
    while (true) {
        int token_type = -1;
        int value = 0;
        std::string text;
        if (!ScanAnyData(token_type, text, value, true)) {
            return 0;
        }
        if (token_type == STACKABLE_PARSED_TAG) {
            if (text != "[/stackable appendage]" || paths.empty()) {
                return 0;
            }
            output->insert(output->end(), paths.begin(), paths.end());
            return 1;
        }
        if (token_type != STACKABLE_PARSED_STRING || text.size() < 4u ||
            text.compare(text.size() - 4u, 4u, ".apd") != 0) {
            return 0;
        }
        paths.push_back(text);
    }
}

int ReadClosedRandomBoxIntegerBlock(std::vector<int32_t>* output) {
    std::vector<int32_t> values;
    while (true) {
        int token_type = -1;
        int value = 0;
        std::string text;
        if (!ScanAnyData(token_type, text, value, true)) {
            return 0;
        }
        if (token_type == STACKABLE_PARSED_TAG) {
            if (text != "[/int data]" || values.size() < 3u ||
                ((values.size() - 3u) % 4u) != 0u) {
                return 0;
            }
            output->swap(values);
            return 1;
        }
        if (token_type != STACKABLE_PARSED_INTEGER) {
            return 0;
        }
        values.push_back(static_cast<int32_t>(value));
    }
}

int ReadClosedRandomBoxRemoval(std::vector<int32_t>* output) {
    std::vector<int32_t> values;
    while (true) {
        int token_type = -1;
        int value = 0;
        std::string text;
        if (!ScanAnyData(token_type, text, value, true)) {
            return 0;
        }
        if (token_type == STACKABLE_PARSED_TAG) {
            if (text != "[/sealing removal item]" || values.empty() ||
                values[0] < 0 ||
                values.size() !=
                    1u + 2u * static_cast<size_t>(values[0])) {
                return 0;
            }
            output->swap(values);
            return 1;
        }
        if (token_type != STACKABLE_PARSED_INTEGER) {
            return 0;
        }
        values.push_back(static_cast<int32_t>(value));
    }
}

int ReadClosedRandomBox(StackableRandomBoxMetadata* output,
                        const char* expected_closing_tag) {
    StackableRandomBoxMetadata parsed;
    bool has_removal = false;
    while (true) {
        int token_type = -1;
        int value = 0;
        std::string text;
        if (!ScanAnyData(token_type, text, value, true) ||
            token_type != STACKABLE_PARSED_TAG) {
            return 0;
        }
        if (text == expected_closing_tag) {
            if (parsed.integer_blocks.empty()) {
                return 0;
            }
            parsed.configured = 1;
            *output = parsed;
            return 1;
        }
        if (text == "[int data]") {
            std::vector<int32_t> values;
            if (!ReadClosedRandomBoxIntegerBlock(&values)) {
                return 0;
            }
            parsed.integer_blocks.push_back(values);
        } else if (text == "[sealing removal item]") {
            if (has_removal ||
                !ReadClosedRandomBoxRemoval(&parsed.sealing_removal_values)) {
                return 0;
            }
            has_removal = true;
        } else if (text == "[not enough item msg]") {
            if (!parsed.not_enough_item_message.empty() ||
                ScanStr(&parsed.not_enough_item_message) != 1) {
                return 0;
            }
            if (!ScanAnyData(token_type, text, value, true) ||
                token_type != STACKABLE_PARSED_TAG ||
                text != expected_closing_tag ||
                parsed.integer_blocks.empty()) {
                return 0;
            }
            parsed.configured = 1;
            *output = parsed;
            return 1;
        } else {
            return 0;
        }
    }
}

int ReadClosedBoosterCategoryAutoget(std::vector<int32_t>* output) {
    std::vector<int32_t> categories;
    while (true) {
        int token_type = -1;
        int value = 0;
        std::string text;
        if (!ScanAnyData(token_type, text, value, true) ||
            token_type != STACKABLE_PARSED_TAG) {
            return 0;
        }
        if (text == "[/booster category autoget from item]") {
            if (categories.empty()) {
                return 0;
            }
            output->insert(output->end(), categories.begin(), categories.end());
            return 1;
        }
        if (text != "[category]" ||
            !ScanAnyData(token_type, text, value, true) ||
            token_type != STACKABLE_PARSED_INTEGER) {
            return 0;
        }
        categories.push_back(static_cast<int32_t>(value));
        if (!ScanAnyData(token_type, text, value, true) ||
            token_type != STACKABLE_PARSED_TAG || text != "[/category]") {
            return 0;
        }
    }
}

enum StackableNestedImportResult {
    STACKABLE_NESTED_IMPORT_SUCCESS = 0,
    STACKABLE_NESTED_IMPORT_READ_FAILURE = 1,
    STACKABLE_NESTED_IMPORT_RANGE_FAILURE = 2,
    STACKABLE_NESTED_IMPORT_TOTAL_FAILURE = 3,
};

bool IsOfficialEnchantRandomNonCanonicalTotal(
    int item_id,
    const StackableEnchantRandomMetadata& metadata,
    int32_t* weight_total) {
    int32_t actual_total = 0;
    for (int index = 0; index < metadata.enchant_row_count; ++index) {
        actual_total += metadata.weights[index];
    }
    if (weight_total) {
        *weight_total = actual_total;
    }

    // These three registrations are complete records in the official CN
    // archive.  Their authored probability totals are deliberately retained
    // verbatim: the target client reports the nested return code 105, ignores
    // it in the outer importer, and keeps the fully populated 0x80-byte owner.
    switch (item_id) {
        case 2682943:
        case 2683517:
            return metadata.enchant_row_count == 3 &&
                   actual_total == 99999;
        case 2683049:
            return metadata.enchant_row_count == 4 &&
                   actual_total == 99200;
        default:
            return false;
    }
}

int ReadStackableEnchantRandom(StackableEnchantRandomMetadata* output) {
    if (!output) {
        return STACKABLE_NESTED_IMPORT_READ_FAILURE;
    }

    // CLIENT_EA: StackableEnchantRandom_ParseScript @0x02216A70 clears the
    // fixed 0x80-byte owner when every outer block begins, then writes each
    // child directly into that owner.  Its caller at 0x0205C91E deliberately
    // ignores the field-level return code, so a late validation failure keeps
    // the prefix already decoded from the PVF instead of rejecting the item.
    output->clear();
    std::string section;
    bool has_pending_section = false;
    while (true) {
        if (has_pending_section) {
            has_pending_section = false;
        } else {
            int token_type = -1;
            int numeric_value = 0;
            if (!ScanAnyData(
                    token_type, section, numeric_value, true) ||
                token_type != STACKABLE_PARSED_TAG) {
                return STACKABLE_NESTED_IMPORT_READ_FAILURE;
            }
        }
        if (section == "[/enchant random]") {
            return STACKABLE_NESTED_IMPORT_SUCCESS;
        }
        if (section == "[/er_enchant]") {
            continue;
        }
        if (section == "[er_grade]") {
            while (true) {
                bool is_type = false;
                bool success = false;
                std::string next_section;
                const int value = ScanTypeOrInt(
                    is_type, next_section, success, false);
                if (!success) {
                    return STACKABLE_NESTED_IMPORT_READ_FAILURE;
                }
                if (is_type) {
                    section = next_section;
                    has_pending_section = true;
                    break;
                }
                if (output->grade_count >= 7) {
                    return STACKABLE_NESTED_IMPORT_RANGE_FAILURE;
                }
                output->grades[output->grade_count++] = value;
            }
            continue;
        }
        if (section == "[er_slot]") {
            bool success = false;
            output->slot = ScanInt(&success);
            if (!success) {
                return STACKABLE_NESTED_IMPORT_READ_FAILURE;
            }
            if (output->slot > 3) {
                return STACKABLE_NESTED_IMPORT_RANGE_FAILURE;
            }
            continue;
        }
        if (section == "[er_seal]") {
            bool success = false;
            output->seal = ScanInt(&success);
            if (!success) {
                return STACKABLE_NESTED_IMPORT_READ_FAILURE;
            }
            continue;
        }
        if (section == "[er_enchant]") {
            bool success = false;
            output->enchant_row_count = ScanInt(&success);
            if (!success) {
                return STACKABLE_NESTED_IMPORT_READ_FAILURE;
            }
            if (output->enchant_row_count > 20) {
                return STACKABLE_NESTED_IMPORT_RANGE_FAILURE;
            }

            int32_t weight_total = 0;
            for (int index = 0; index < output->enchant_row_count; ++index) {
                const int grade = ScanInt(&success);
                if (!success) {
                    return STACKABLE_NESTED_IMPORT_READ_FAILURE;
                }
                if (index == 0) {
                    output->first_enchant_grade = grade;
                    if (static_cast<int64_t>(output->first_enchant_grade) +
                            output->enchant_row_count - 1 >
                        20) {
                        return STACKABLE_NESTED_IMPORT_RANGE_FAILURE;
                    }
                }
                output->weights[index] = ScanInt(&success);
                if (!success) {
                    return STACKABLE_NESTED_IMPORT_READ_FAILURE;
                }
                weight_total += output->weights[index];
            }
            if (weight_total != 100000) {
                return STACKABLE_NESTED_IMPORT_TOTAL_FAILURE;
            }
            continue;
        }
        return STACKABLE_NESTED_IMPORT_READ_FAILURE;
    }
}

int ReadStackableEquipmentLevelProbability(
    StackableEquipmentLevelEmancipateMetadata* output) {
    bool saw_row = false;
    while (true) {
        bool is_type = false;
        bool success = false;
        std::string closing_tag;
        const int equipment_level = ScanTypeOrInt(
            is_type, closing_tag, success, true);
        if (!success) {
            return 0;
        }
        if (is_type) {
            if (closing_tag != "[/probability]" || !saw_row) {
                return 0;
            }
            return 1;
        }
        if (equipment_level < 0 || equipment_level > UCHAR_MAX) {
            return 0;
        }
        const int probability = ScanTypeOrInt(
            is_type, closing_tag, success, true);
        if (!success || is_type) {
            return 0;
        }
        StackableEquipmentLevelProbability row;
        row.equipment_level = static_cast<uint8_t>(equipment_level);
        row.probability = probability;
        output->probability_rows.push_back(row);
        saw_row = true;
    }
}

int ReadStackableEquipmentCondition(
    StackableEquipmentLevelEmancipateMetadata* output) {
    std::map<int32_t, uint8_t> conditions;
    bool saw_condition = false;
    std::string section;
    while (ScanType(section, true) == 1) {
        if (section == "[/equipment condition]") {
            if (!saw_condition) return 0;
            output->condition_by_kind.insert(
                conditions.begin(), conditions.end());
            return 1;
        }
        int32_t kind = -1;
        if (section == "[rarity]") {
            kind = STACKABLE_EQUIPMENT_CONDITION_RARITY;
        } else if (section == "[minimum level]") {
            kind = STACKABLE_EQUIPMENT_CONDITION_MINIMUM_LEVEL;
        } else if (section == "[maximum level]") {
            kind = STACKABLE_EQUIPMENT_CONDITION_MAXIMUM_LEVEL;
        } else {
            return 0;
        }
        bool success = false;
        const int value = ScanInt(&success);
        if (!success || value < 0 || value > UCHAR_MAX) {
            return 0;
        }
        conditions.insert(
            std::make_pair(kind, static_cast<uint8_t>(value)));
        saw_condition = true;
    }
    return 0;
}

int ReadClosedStackableEmancipateIgnoreIndexes(
    StackableEquipmentLevelEmancipateMetadata* output) {
    while (true) {
        bool is_type = false;
        bool success = false;
        std::string closing_tag;
        const int value = ScanTypeOrInt(
            is_type, closing_tag, success, false);
        if (!success) {
            return 0;
        }
        if (is_type) {
            const bool exact_close = closing_tag == "[/ignore index]";
            if (!exact_close) return 0;
            return 1;
        }
        output->ignored_indices.insert(value);
    }
}

int ReadStackableEquipmentLevelEmancipate(
    StackableEquipmentLevelEmancipateMetadata* output) {
    StackableEquipmentLevelEmancipateMetadata parsed = *output;
    bool saw_section = false;
    std::string section;
    while (ScanType(section, true) == 1) {
        if (section == "[/equipment level emancipate]") {
            if (!saw_section) return 0;
            *output = parsed;
            return 1;
        }
        if (section == "[probability]") {
            if (!ReadStackableEquipmentLevelProbability(&parsed)) return 0;
            saw_section = true;
        } else if (section == "[equipment upgrade level]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (!success || value < 0 || value > UCHAR_MAX) return 0;
            parsed.equipment_upgrade_level = static_cast<uint8_t>(value);
            saw_section = true;
        } else if (section == "[equipment condition]") {
            if (!ReadStackableEquipmentCondition(&parsed)) return 0;
            saw_section = true;
        } else if (section == "[ignore index]") {
            if (!ReadClosedStackableEmancipateIgnoreIndexes(&parsed)) return 0;
            saw_section = true;
        } else {
            return 0;
        }
    }
    return 0;
}

void NormalizeStackableJobLabel(std::string* label) {
    for (size_t index = 0u; index < label->size(); ++index) {
        char& value = (*label)[index];
        if (value >= 'A' && value <= 'Z') {
            value = static_cast<char>(value - 'A' + 'a');
        }
    }
}

int ReadClosedImpossibleJobs(std::set<int>* output) {
    std::set<int> jobs;
    while (true) {
        int token_type = -1;
        int value = 0;
        std::string text;
        if (!ScanAnyData(token_type, text, value, true)) {
            return 0;
        }
        if (token_type == STACKABLE_PARSED_TAG) {
            if (text != "[/impossible jobs]") {
                return 0;
            }
            output->insert(jobs.begin(), jobs.end());
            return 1;
        }
        if (token_type != STACKABLE_PARSED_STRING || text.empty()) {
            return 0;
        }
        NormalizeStackableJobLabel(&text);
        // `[impossible jobs]` owns bare labels (`at swordman`), unlike
        // `[usable job]`, whose values are bracketed type tokens.  The
        // bracketed resolver maps every bare label to the synthetic common
        // slot and incorrectly rejects all thirteen real jobs.
        const int job = ::getCharacterJobToEnumValue(text);
        if (job < 0 || job >= oldsrv::config::kCharacterJobCount) {
            return 0;
        }
        jobs.insert(job);
    }
}

int ScanStackableEnchantNextType(std::string* output) {
    if (output == 0) {
        return 0;
    }

    // CLIENT_EA: PVF_ScanNextTypeTagW @ 0x01F9AE20.  Stackable enchant
    // parameters intentionally reuse equipment handlers that may consume
    // only the first value from a released min/max-looking pair.  The client
    // then scans forward over the residual scalar to the next TYPE.  Keep
    // that recovery local to the enchant grammar; the ordinary strict RDAR
    // scanners must not silently accept trailing values in other schemas.
    for (;;) {
        int ignored_integer = 0;
        float ignored_float = 0.0f;
        std::string text;
        const DNFLEX_TOKEN token = ScanAll(
            &ignored_integer, &ignored_float, &text);
        if (token == DNF_TOK_TYPE) {
            output->swap(text);
            return 1;
        }
        if (token == DNF_TOK_EOF || token == DNF_TOK_ERROR) {
            return 0;
        }
    }
}

int ReadStackableEnchantParameterBody(
    StackableEnchantParameterInfo* record,
    const char* expected_closing_tag,
    const char* filename) {
    int parameter_first = 0;
    int parameter_second = 0;
    std::string parameter_tag;
    bool has_pending_tag = false;
    while (has_pending_tag ||
           ScanStackableEnchantNextType(&parameter_tag) == 1) {
        has_pending_tag = false;
        if (parameter_tag == expected_closing_tag) {
            return 1;
        }
        const int result = importEquipmentParameterInfoWithScriptData(
            &record->parameter,
            &record->scripts,
            parameter_tag,
            filename,
            parameter_first,
            parameter_second);
        if (result <= 0) {
            return 0;
        }
        has_pending_tag = result == 2;
    }
    return 0;
}

int ReadStackableEnchantIndex(StackableEnchantTable* table,
                              int enchant_index,
                              const char* filename) {
    std::vector<StackableEnchantParameterInfo>& normal_rows = (*table)[22];
    StackableEnchantParameterInfo normal;
    if (static_cast<size_t>(enchant_index) < normal_rows.size()) {
        normal = normal_rows[static_cast<size_t>(enchant_index)];
    } else if (static_cast<size_t>(enchant_index) != normal_rows.size()) {
        return 0;
    }

    int parameter_first = 0;
    int parameter_second = 0;
    bool saw_pvp = false;
    std::string parameter_tag;
    bool has_pending_tag = false;
    while (has_pending_tag ||
           ScanStackableEnchantNextType(&parameter_tag) == 1) {
        has_pending_tag = false;
        if (parameter_tag == "[/enchant index]") {
            if (static_cast<size_t>(enchant_index) == normal_rows.size()) {
                normal_rows.push_back(normal);
            } else {
                normal_rows[static_cast<size_t>(enchant_index)] = normal;
            }
            return 1;
        }
        if (parameter_tag == "[pvp]") {
            if (saw_pvp) {
                return 0;
            }
            saw_pvp = true;
            std::vector<StackableEnchantParameterInfo>& pvp_rows =
                (*table)[21];
            StackableEnchantParameterInfo pvp;
            if (static_cast<size_t>(enchant_index) < pvp_rows.size()) {
                pvp = pvp_rows[static_cast<size_t>(enchant_index)];
            }
            if (!ReadStackableEnchantParameterBody(
                    &pvp, "[/pvp]", filename)) {
                return 0;
            }
            if (pvp_rows.size() <= static_cast<size_t>(enchant_index)) {
                pvp_rows.resize(static_cast<size_t>(enchant_index) + 1u);
            }
            pvp_rows[static_cast<size_t>(enchant_index)] = pvp;
            continue;
        }

        const int result = importEquipmentParameterInfoWithScriptData(
            &normal.parameter,
            &normal.scripts,
            parameter_tag,
            filename,
            parameter_first,
            parameter_second);
        if (result <= 0) {
            return 0;
        }
        has_pending_tag = result == 2;
    }
    return 0;
}

int ReadStackableEnchantTable(StackableEnchantTable* table,
                              const char* filename) {
    int expected_index = 0;
    std::string table_tag;
    while (ScanStackableEnchantNextType(&table_tag) == 1) {
        if (table_tag == "[/enchant table]") {
            return 1;
        }
        if (table_tag != "[enchant index]") {
            return 0;
        }
        bool success = false;
        const int enchant_index = ScanInt(&success);
        if (!success || enchant_index != expected_index ||
            !ReadStackableEnchantIndex(table, enchant_index, filename)) {
            return 0;
        }
        ++expected_index;
    }
    return 0;
}

}  // namespace

// IDA_EA: 0x898F218
// IDA_NAME: _ZN17STStackableScriptC2Ev
// DEMANGLED: STStackableScript::STStackableScript(void)
STStackableScript::STStackableScript()
    : item(),
      arad(),
      values_194(),
      rabbit_boxes_1a0(),
      continuous_option_1bd(),
      continuous_option_1c0(),
      string_1dc(),
      values_1f0(),
      usable_places_1fc(),
      passive_objects_20c(),
      usable_server_types_218(),
      values_228(),
      strings_234(),
      values_248(),
      values_254(),
      values_260(),
      package_data_26c(),
      package_data_278(),
      booster_284(),
      package_data_2a8(),
      recovery_2b4(),
      recovery_2c8(),
      status_recovery_2dc(),
      status_generate_2f0(),
      buff_308(),
      summon_monster_318(),
      summon_apc_334(),
      stat_changes_350(),
      string_36c(),
      pairs_378(),
      map_3a8(),
      pairs_3c4(),
      limit_cube_3d8(),
      enchant_map_3f8(),
      string_414(),
      booster_select_420(),
      pair_440(),
      value_47c(),
      avatar_option_change_480(),
      set_484(),
      set_49c(),
      string_4b8(),
      module_parameters_4c0(),
      set_4d8(),
      values_500(),
      set_510(),
      limit_dungeon_ids(),
      add_socket_limited_avatar_ids(),
      exclusive_dungeon_ids(),
      avatar_booster_preview_item_ids(),
      monthly_item_metadata(),
      metadata(),
      enchant_table(),
      monster_card_ids(),
      coupon_category(0),
      upgrade_success_bonus_100000(0),
      apc_legacy_candidates(),
      client_unmapped_action_name() {
    Clear();
}

// IDA_EA: 0x898F8E6
// IDA_NAME: _ZN17STStackableScriptC2ERS_
// DEMANGLED: STStackableScript::STStackableScript(STStackableScript&)
STStackableScript::STStackableScript(STStackableScript& other)
    : STStackableScript() {
    *this = other;
}

// IDA_EA: 0x899013C
// IDA_NAME: _ZN17STStackableScriptD2Ev
// DEMANGLED: STStackableScript::~STStackableScript()
STStackableScript::~STStackableScript() {
    for (std::map<int, EquipmentParameterInfo*>::iterator it =
             module_parameters_4c0.begin();
         it != module_parameters_4c0.end();
         ++it) {
        delete it->second;
        it->second = 0;
    }
    module_parameters_4c0.clear();
}

// IDA_EA: 0x899087A
// IDA_NAME: _ZN17STStackableScript5ClearEv
// DEMANGLED: STStackableScript::Clear(void)
STStackableScript* STStackableScript::Clear() {
    item.Clear();
    value_190 = 0;
    arad.AradStClear();
    values_194.clear();
    rabbit_boxes_1a0.clear();
    values_1ac[0] = 0;
    values_1ac[1] = 0;
    values_1ac[2] = 0;
    values_1ac[3] = -1;
    value_1bc = 0;
    continuous_option_1bd.clear();
    continuous_option_1c0.clear();
    value_1c3 = 0;
    exp_bonus_enabled_1c4 = 0;
    exp_bonus_rate_1c8 = 0.0f;
    value_1cc = 0;
    pc_exp_bonus_rate_1d0 = 0.0f;
    value_1d4 = 0;
    value_1d8 = 0;
    string_1dc.clear();
    value_1e0 = 0;
    value_1e4 = STACKABLE_SERVER_ITEM_TYPE_INVALID;
    value_1e8 = 0;
    value_1ec = 0;
    values_1f0.clear();
    usable_places_1fc.clear();
    use_action_packet_ = 0;
    daily_delete_item_ = 0;
    passive_objects_20c.clear();
    usable_server_types_218.clear();
    value_224 = 0;
    values_228.clear();
    strings_234[0].clear();
    strings_234[1].clear();
    strings_234[2].clear();
    values_240[0] = 1;
    values_240[1] = -1;
    values_248.clear();
    values_254.clear();
    values_260.clear();
    package_data_26c.clear();
    package_data_278.clear();
    booster_284.clear();
    package_data_2a8.clear();
    recovery_2b4.clear();
    recovery_2c8.clear();
    status_recovery_2dc.clear();
    status_generate_2f0.clear();
    buff_308.clear();
    summon_monster_318.clear();
    summon_apc_334.clear();
    value_34c = -1;
    stat_changes_350.clear();
    value_368 = 9999999;
    string_36c.clear();
    value_370 = -1;
    value_374 = -1;
    pairs_378.clear();
    value_384 = 0;
    value_388 = 0;
    value_38c = 1;
    value_390 = -1;
    value_394 = 1;
    value_398 = 0;
    value_39a = 0;
    value_39c = 0;
    value_39e = 0;
    value_39f = 0;
    value_3a0 = 0;
    values_3a4[0] = 0;
    values_3a4[1] = 0;
    map_3a8.clear();
    value_3c0 = 0;
    pairs_3c4.clear();
    value_3d0 = 0;
    values_3d4[0] = 0;
    values_3d4[1] = 1;
    limit_cube_3d8.condition_items.clear();
    limit_cube_3d8.value_0c = 0;
    limit_cube_3d8.value_10 = 0;
    limit_cube_3d8.results.clear();
    enchant_map_3f8.clear();
    value_410 = 0xffu;
    value_411 = 0;
    value_412 = 0;
    string_414.clear();
    value_418 = 0;
    evolution_creature_id = 0;
    booster_select_420 = BoosterSelectInfo();
    value_43c = 0;
    pair_440.first = 0;
    pair_440.second = 0;
    value_448 = 11;
    for (int index = 0; index != 12; ++index) {
        values_44c[index] = -1;
    }
    value_47c = 0;
    avatar_option_change_480.clear();
    set_484.clear();
    set_49c.clear();
    value_4b4 = 0;
    string_4b8.clear();
    value_4bc = 0;
    for (std::map<int, EquipmentParameterInfo*>::iterator it =
             module_parameters_4c0.begin();
         it != module_parameters_4c0.end();
         ++it) {
        delete it->second;
        it->second = 0;
    }
    module_parameters_4c0.clear();
    set_4d8.clear();
    values_4f0[0] = 0;
    values_4f0[1] = 0;
    values_4f0[2] = 0;
    values_4f0[3] = 0;
    values_500.clear();
    value_50c = 0;
    set_510.clear();
    limit_dungeon_ids.clear();
    add_socket_limited_avatar_ids.clear();
    resent_day_value = 0;
    cera_coupon = 0;
    // CLIENT_EA: STStackableScript_Clear @ 0x0155F90D resets the client
    // field to enabled; ImportStackableScript @ 0x0156EE62 clears it only
    // for the explicit tooltip-off policy.
    exclusive_dungeon_tooltip_enabled = 1;
    reserved_55e[0] = 0;
    reserved_55e[1] = 0;
    exclusive_dungeon_ids.clear();
    avatar_booster_preview_item_ids.clear();
    daily_purchase_limit = 0;
    daily_purchase_scope =
        STACKABLE_DAILY_PURCHASE_SCOPE_UNCONFIGURED;
    usable_expired_item = 0;
    hardcore_mode_enabled = 1;
    reserved_58e[0] = 0;
    reserved_58e[1] = 0;
    total_usable_count = -1;
    monthly_item_metadata.clear();
    metadata.clear();
    enchant_table.clear();
    monster_card_ids.clear();
    coupon_category = 0;
    upgrade_success_bonus_100000 = 0;
    apc_legacy_candidates.clear();
    client_unmapped_action_name.clear();
    return this;
}

// IDA_EA: 0x89C418E
// IDA_NAME: _ZN17STStackableScriptaSERKS_
// DEMANGLED: STStackableScript::operator=(STStackableScript const&)
STStackableScript& STStackableScript::operator=(
    const STStackableScript& other) {
    if (this == &other) {
        return *this;
    }

    item = other.item;
    arad = other.arad;
    value_190 = other.value_190;
    values_194 = other.values_194;
    rabbit_boxes_1a0 = other.rabbit_boxes_1a0;
    for (int index = 0; index != 4; ++index) values_1ac[index] = other.values_1ac[index];
    value_1bc = other.value_1bc;
    continuous_option_1bd = other.continuous_option_1bd;
    continuous_option_1c0 = other.continuous_option_1c0;
    value_1c3 = other.value_1c3;
    exp_bonus_enabled_1c4 = other.exp_bonus_enabled_1c4;
    exp_bonus_rate_1c8 = other.exp_bonus_rate_1c8;
    value_1cc = other.value_1cc;
    pc_exp_bonus_rate_1d0 = other.pc_exp_bonus_rate_1d0;
    value_1d4 = other.value_1d4;
    value_1d8 = other.value_1d8;
    string_1dc = other.string_1dc;
    value_1e0 = other.value_1e0;
    value_1e4 = other.value_1e4;
    value_1e8 = other.value_1e8;
    value_1ec = other.value_1ec;
    values_1f0 = other.values_1f0;
    usable_places_1fc = other.usable_places_1fc;
    use_action_packet_ = other.use_action_packet_;
    daily_delete_item_ = other.daily_delete_item_;
    passive_objects_20c = other.passive_objects_20c;
    usable_server_types_218 = other.usable_server_types_218;
    value_224 = other.value_224;
    values_228 = other.values_228;
    strings_234[0] = other.strings_234[0];
    strings_234[1] = other.strings_234[1];
    strings_234[2] = other.strings_234[2];
    values_240[0] = other.values_240[0];
    values_240[1] = other.values_240[1];
    values_248 = other.values_248;
    values_254 = other.values_254;
    values_260 = other.values_260;
    package_data_26c = other.package_data_26c;
    package_data_278 = other.package_data_278;
    booster_284 = other.booster_284;
    package_data_2a8 = other.package_data_2a8;
    recovery_2b4 = other.recovery_2b4;
    recovery_2c8 = other.recovery_2c8;
    status_recovery_2dc = other.status_recovery_2dc;
    status_generate_2f0 = other.status_generate_2f0;
    buff_308 = other.buff_308;
    summon_monster_318 = other.summon_monster_318;
    summon_apc_334 = other.summon_apc_334;
    value_34c = other.value_34c;
    stat_changes_350 = other.stat_changes_350;
    value_368 = other.value_368;
    string_36c = other.string_36c;
    value_370 = other.value_370;
    value_374 = other.value_374;
    pairs_378 = other.pairs_378;
    value_384 = other.value_384;
    value_388 = other.value_388;
    value_38c = other.value_38c;
    value_390 = other.value_390;
    value_394 = other.value_394;
    value_398 = other.value_398;
    value_39a = other.value_39a;
    value_39c = other.value_39c;
    value_39e = other.value_39e;
    value_39f = other.value_39f;
    value_3a0 = other.value_3a0;
    values_3a4[0] = other.values_3a4[0];
    values_3a4[1] = other.values_3a4[1];
    map_3a8 = other.map_3a8;
    value_3c0 = other.value_3c0;
    pairs_3c4 = other.pairs_3c4;
    value_3d0 = other.value_3d0;
    values_3d4[0] = other.values_3d4[0];
    values_3d4[1] = other.values_3d4[1];
    limit_cube_3d8 = other.limit_cube_3d8;
    enchant_map_3f8 = other.enchant_map_3f8;
    value_410 = other.value_410;
    value_411 = other.value_411;
    value_412 = other.value_412;
    string_414 = other.string_414;
    value_418 = other.value_418;
    evolution_creature_id = other.evolution_creature_id;
    booster_select_420 = other.booster_select_420;
    value_43c = other.value_43c;
    pair_440 = other.pair_440;
    value_448 = other.value_448;
    for (int index = 0; index != 12; ++index) values_44c[index] = other.values_44c[index];
    value_47c = other.value_47c;
    avatar_option_change_480 = other.avatar_option_change_480;
    set_484 = other.set_484;
    set_49c = other.set_49c;
    value_4b4 = other.value_4b4;
    string_4b8 = other.string_4b8;
    value_4bc = other.value_4bc;
    for (std::map<int, EquipmentParameterInfo*>::iterator it =
             module_parameters_4c0.begin();
         it != module_parameters_4c0.end();
         ++it) {
        delete it->second;
        it->second = 0;
    }
    module_parameters_4c0.clear();
    for (std::map<int, EquipmentParameterInfo*>::const_iterator it =
             other.module_parameters_4c0.begin();
         it != other.module_parameters_4c0.end();
         ++it) {
        module_parameters_4c0[it->first] =
            it->second ? new EquipmentParameterInfo(*it->second) : 0;
    }
    set_4d8 = other.set_4d8;
    for (int index = 0; index != 4; ++index) values_4f0[index] = other.values_4f0[index];
    values_500 = other.values_500;
    value_50c = other.value_50c;
    set_510 = other.set_510;
    limit_dungeon_ids = other.limit_dungeon_ids;
    add_socket_limited_avatar_ids = other.add_socket_limited_avatar_ids;
    resent_day_value = other.resent_day_value;
    cera_coupon = other.cera_coupon;
    exclusive_dungeon_tooltip_enabled =
        other.exclusive_dungeon_tooltip_enabled;
    reserved_55e[0] = other.reserved_55e[0];
    reserved_55e[1] = other.reserved_55e[1];
    exclusive_dungeon_ids = other.exclusive_dungeon_ids;
    avatar_booster_preview_item_ids =
        other.avatar_booster_preview_item_ids;
    daily_purchase_limit = other.daily_purchase_limit;
    daily_purchase_scope = other.daily_purchase_scope;
    usable_expired_item = other.usable_expired_item;
    hardcore_mode_enabled = other.hardcore_mode_enabled;
    reserved_58e[0] = other.reserved_58e[0];
    reserved_58e[1] = other.reserved_58e[1];
    total_usable_count = other.total_usable_count;
    monthly_item_metadata = other.monthly_item_metadata;
    metadata = other.metadata;
    enchant_table = other.enchant_table;
    monster_card_ids = other.monster_card_ids;
    coupon_category = other.coupon_category;
    upgrade_success_bonus_100000 =
        other.upgrade_success_bonus_100000;
    apc_legacy_candidates = other.apc_legacy_candidates;
    client_unmapped_action_name =
        other.client_unmapped_action_name;
    return *this;
}

// IDA_EA: 0x89AE906
// IDA_NAME: _Z33StackableScriptSpecialMonsterDropP17STStackableScriptSsPKc
// DEMANGLED: StackableScriptSpecialMonsterDrop(STStackableScript *,std::string,char const*)
int StackableScriptSpecialMonsterDrop(STStackableScript* script,
                                      std::string tag,
                                      const char* filename) {
    (void)filename;

    if (tag == "[special monster drop]") {
        bool success = false;
        script->item.special_monster_drop.enabled =
            ScanInt(&success) != 0;
        return success ? 1 : 0;
    }

    std::string value;
    if (tag == "[difficulty for extra drop]") {
        while (ScanStr(&value) == 1) {
            if (value == "[easy]") {
                script->item.special_monster_drop.extra_drop_easy = 1;
            } else if (value == "[medium]") {
                script->item.special_monster_drop.extra_drop_medium = 1;
            } else if (value == "[hard]") {
                script->item.special_monster_drop.extra_drop_hard = 1;
            } else if (value == "[ultimate]") {
                script->item.special_monster_drop.extra_drop_ultimate = 1;
            } else if (value == "[hero]") {
                script->item.special_monster_drop.extra_drop_hero = 1;
            } else if (value == "[all]") {
                script->item.special_monster_drop.extra_drop_easy = 1;
                script->item.special_monster_drop.extra_drop_medium = 1;
                script->item.special_monster_drop.extra_drop_hard = 1;
                script->item.special_monster_drop.extra_drop_ultimate = 1;
                script->item.special_monster_drop.extra_drop_hero = 1;
            }
        }
    } else if (tag == "[dungeon type for extra drop]") {
        while (ScanStr(&value) == 1) {
            if (value == "[normal]") {
                script->item.special_monster_drop.dungeon_normal = 1;
            } else if (value == "[ancient]") {
                script->item.special_monster_drop.dungeon_ancient = 1;
            } else if (value == "[dimension]") {
                script->item.special_monster_drop.dungeon_dimension = 1;
            } else if (value == "[all]") {
                script->item.special_monster_drop.dungeon_normal = 1;
                script->item.special_monster_drop.dungeon_ancient = 1;
                script->item.special_monster_drop.dungeon_dimension = 1;
            }
        }
    }
    return 1;
}

// IDA_EA: 0x89AEB9B
// IDA_NAME: _Z22getStackableActionTypeRSs
// DEMANGLED: getStackableActionType(std::string &)
// CLIENT_EA: 0x01FF0280
// CLIENT_NAME: GetStackableActionTypeByName
int getStackableActionType(std::string& tag) {
    const int type = FindStackableType(
        kStackableActionTypes,
        sizeof(kStackableActionTypes) / sizeof(kStackableActionTypes[0]),
        tag);
    return type < 0 ? 0 : type;
}

// IDA_EA: 0x89AED67
// IDA_NAME: _Z29getStackableActionUsablePlaceRSs
// DEMANGLED: getStackableActionUsablePlace(std::string &)
int getStackableActionUsablePlace(std::string& tag) {
    if (tag == "[village]") return 1;
    if (tag == "[dungeon]") return 2;
    if (tag == "[pvp]") return 3;
    if (tag == "[seria room]") return 4;
    if (tag == "[dont use assult]") return 5;
    return 1;
}

// IDA_EA: 0x89AEE0A
// IDA_NAME: _Z34getStackableActionUsableServerTypeRSs
// DEMANGLED: getStackableActionUsableServerType(std::string &)
int getStackableActionUsableServerType(std::string& tag) {
    if (tag == "[general server]") return 1;
    if (tag == "[event server]") return 2;
    if (tag == "[starter server]") return 3;
    return 1;
}

// IDA_EA: 0x89AEE71
// IDA_NAME: _Z30getStackableIncreaseStatusTypeRSs
// DEMANGLED: getStackableIncreaseStatusType(std::string &)
bool getStackableIncreaseStatusType(std::string& tag) {
    return tag == "[expUp]" || tag == "[expPercentUp]";
}

// IDA_EA: 0x89AEEC8
// IDA_NAME: _Z21ImportStackableScriptP17STStackableScriptPKcbi
// DEMANGLED: ImportStackableScript(STStackableScript *,char const*,bool,int)
int ImportStackableScript(STStackableScript* script,
                          const char* filename,
                          bool unknown,
                          int item_id) {
    if (!script || !filename) {
        return 0;
    }
    if (loadRDARScriptFile(g_szStackableScriptBaseDirectory, filename) != 1) {
        return 0;
    }

    script->Clear();
    std::set<int> impossible_jobs;
    std::string tag;
    bool has_pending_tag = false;
    bool random_box_seen = false;
    bool extra_random_box_closer_seen = false;
    bool allow_extra_random_box_closer = false;
    bool extra_booster_select_category_closer_seen = false;
    bool allow_extra_booster_select_category_closer = false;
    while (has_pending_tag || ScanType(tag, true) == 1) {
        has_pending_tag = false;
        const bool immediately_follows_random_box =
            allow_extra_random_box_closer;
        allow_extra_random_box_closer = false;
        const bool immediately_follows_booster_select_category =
            allow_extra_booster_select_category_closer;
        allow_extra_booster_select_category_closer = false;
        if (tag == "[name]") {
            ScanStr(&script->item.strings_b0[0]);
            if (unknown) {
                break;
            }
        } else if (tag == "[name2]") {
            ScanStr(&script->item.strings_b0[1]);
        } else if (tag == "[explain]" || tag == "[explain2]") {
            ScanStr(&script->item.strings_b0[2]);
        } else if (tag == "[flavor text]") {
            ScanStr(&script->item.strings_b0[3]);
        } else if (tag == "[scheduled flavor text]") {
            if (!ReadStackableScheduledFlavorTextRows(
                    &script->metadata.scheduled_flavor_text_rows)) {
                return 0;
            }
        } else if (tag == "[grade]") {
            script->item.grade = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[attach type]") {
            std::string type;
            if (ScanStr(&type) != 1) {
                return 0;
            }
            if (type == "[free]") {
                script->item.values_08[0] = 0;
            } else if (type == "[trade]") {
                script->item.values_08[0] = 1;
            } else if (type == "[trade delete]") {
                script->item.values_08[0] = 2;
            } else if (type == "[sealing]") {
                script->item.values_08[0] = 3;
            } else if (type == "[account]") {
                script->item.values_08[0] = 5;
            } else if (type == "[trade limit]") {
                script->item.values_08[0] = 7;
            }
        } else if (tag == "[creation rate]") {
            script->item.values_08[1] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[rarity]") {
            script->item.values_08[2] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[weight]") {
            script->item.value_34 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[icon]") {
            if (ScanStr(&script->item.icon) != 1) {
                return 0;
            }
            script->item.icon_index = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[field image]") {
            if (ScanStr(&script->item.field_image) != 1) {
                return 0;
            }
            script->item.field_image_index = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[tarotcard view]") {
            if (ScanStr(&script->item.tarotcard_view) != 1) {
                return 0;
            }
            script->item.tarotcard_view_index = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[usable job]") {
            std::string job_name;
            while (ScanStr(&job_name) == 1) {
                const int job = ::getCharacterJob(job_name.c_str());
                if (job == oldsrv::config::kCharacterJobCommon) {
                    for (int index = 0;
                         index != oldsrv::config::kCharacterJobCount;
                         ++index) {
                        script->item.usable_job_flags[index] = 1;
                    }
                    script->item.value_a4 = 1;
                } else if (job >= 0 &&
                           job < oldsrv::config::kCharacterJobCount) {
                    script->item.usable_job_flags[job] = 1;
                }
            }
        } else if (tag == "[suitable job]") {
            script->item.usable_jobs.clear();
            std::string job_name;
            while (ScanStr(&job_name) == 1) {
                const int job = ::getCharacterJob(job_name.c_str());
                if (job == oldsrv::config::kCharacterJobCommon) {
                    for (int index = 0;
                         index != oldsrv::config::kCharacterJobCount;
                         ++index) {
                        script->item.usable_jobs.insert(index);
                    }
                } else if (job >= 0 &&
                           job < oldsrv::config::kCharacterJobCount) {
                    script->item.usable_jobs.insert(job);
                }
            }
        } else if (tag == "[impossible jobs]") {
            if (!ReadClosedImpossibleJobs(&impossible_jobs)) {
                return 0;
            }
        } else if (tag == "[minimum level]") {
            script->item.values_60[0] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[max having count]") {
            script->item.values_60[1] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[minimum rank]") {
            script->item.values_60[2] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[cool time]") {
            script->item.values_60[3] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[maximum level]") {
            script->values_1ac[1] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[usable period]") {
            script->item.values_f8[0] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[expiration date]") {
            script->item.values_f8[1] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[price]") {
            script->item.values_08[3] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[cash]") {
            script->item.values_08[4] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[medal]") {
            script->item.values_08[5] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[finish point price]") {
            script->item.values_08[6] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[value]") {
            script->item.value_24 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[need material]") {
            if (!ReadRequiredStackableInteger(&script->item.value_28) ||
                !ReadRequiredStackableInteger(&script->item.value_2c) ||
                script->item.value_28 <= 0 || script->item.value_2c <= 0) {
                return 0;
            }
            // Five registered DNF12 files use an explicit close while the
            // other 2,386 occurrences (and every 0828 owner) use the original
            // fixed-width form.  Read exactly one lookahead token so an
            // immediate close can be consumed and an ordinary next tag can
            // be returned to the outer dispatcher without ScanType skipping
            // a malformed third scalar.
            int ignored_integer = 0;
            float ignored_float = 0.0f;
            std::string following_tag;
            const DNFLEX_TOKEN following_token = ScanAll(
                &ignored_integer, &ignored_float, &following_tag);
            if (following_token == DNF_TOK_TYPE) {
                if (following_tag != "[/need material]") {
                    tag = following_tag;
                    has_pending_tag = true;
                }
            } else if (following_token != DNF_TOK_EOF) {
                return 0;
            }
        } else if (tag == "[recieve postal message]") {
            if (ScanStr(&script->item.value_178) != 1) {
                return 0;
            }
        } else if (tag == "[mail from]") {
            if (ScanStr(&script->arad.value_0C) != 1) {
                return 0;
            }
        } else if (tag == "[mail content]") {
            if (ScanStr(&script->arad.value_10) != 1) {
                return 0;
            }
        } else if (tag == "[arad_item_kind]") {
            if (ScanStr(&script->arad.value_08) != 1) {
                return 0;
            }
        } else if (tag == "[arad_use]") {
            bool success = false;
            script->arad.value_00 = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[usable first growtype]") {
            bool success = false;
            script->arad.value_04 =
                static_cast<unsigned char>(ScanInt(&success));
            if (!success) {
                return 0;
            }
        } else if (tag == "[usable date]") {
            ScanInt(static_cast<bool*>(0));
            ScanInt(static_cast<bool*>(0));
        } else if (tag == "[item group name]") {
            std::string group_name;
            if (ScanStr(&group_name) != 1) {
                return 0;
            }
            std::map<std::string, int>* groups = getItemGroupNameTable();
            std::map<std::string, int>::const_iterator found =
                groups->find(group_name);
            if (found == groups->end()) {
                return 0;
            }
            script->item.value_104 = found->second;
        } else if (tag == "[npc gift disallowance]") {
            bool success = false;
            script->item.value_108 =
                static_cast<unsigned char>(ScanInt(&success) != 1);
            if (!success) {
                return 0;
            }
        } else if (tag == "[guild power war point]") {
            script->item.values_c8[1] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[user power war point]") {
            script->item.values_c8[2] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[int data]") {
            script->item.int_data.clear();
            if (script->value_1e4 ==
                    STACKABLE_SERVER_ITEM_TYPE_APC_LEGACY) {
                if (!ReadClosedStackableIntegerVector(
                        "[/int data]", 3u,
                        &script->item.int_data)) {
                    return 0;
                }
            } else {
                bool success = false;
                int value = ScanInt(&success);
                while (success) {
                    script->item.int_data.push_back(value);
                    value = ScanInt(&success);
                }
            }
        } else if (tag == "[string data]") {
            script->item.string_data.clear();
            std::string value;
            while (ScanStr(&value) == 1) {
                script->item.string_data.push_back(value);
            }
        } else if (tag == "[packagable]") {
            script->item.value_100 =
                ScanInt(static_cast<bool*>(0)) != 0;
        } else if (tag == "[icon mark]") {
            if (ScanStr(&script->item.strings_b0[5]) != 1) {
                return 0;
            }
            script->item.values_c8[0] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[auction free]") {
            script->item.value_30 = 1;
        } else if (tag == "[hidden option]") {
            script->item.value_31 = 1;
        } else if (tag == "[impossible contents]") {
            std::string content;
            while (ScanStr(&content) == 1) {
                if (content == "gift") {
                    script->item.value_d4 = 1;
                } else if (content == "trade") {
                    script->item.value_d5 = 1;
                } else if (content == "charac cargo") {
                    script->item.value_de = 1;
                } else if (content == "ban redeemitem") {
                    script->item.value_dc = 1;
                }
            }
        } else if (tag == "[usable upgrade chracter level]") {
            script->item.usable_upgrade_character_level =
                static_cast<unsigned short>(ScanInt(static_cast<bool*>(0)));
        } else if (tag == "[stack limit]") {
            script->value_368 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[cooltime group]") {
            script->values_1ac[3] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[party cooltime]") {
            script->value_1bc =
                ScanInt(static_cast<bool*>(0)) != 0;
        } else if (tag == "[cooltime maintenance]") {
            script->continuous_option_1bd.option_type =
                ScanInt(static_cast<bool*>(0)) != 0;
            script->continuous_option_1bd.option_value =
                ScanInt(static_cast<bool*>(0)) != 0;
            script->continuous_option_1bd.enabled =
                ScanInt(static_cast<bool*>(0)) != 0;
        } else if (tag == "[effect maintenance]") {
            script->continuous_option_1c0.option_type =
                ScanInt(static_cast<bool*>(0)) != 0;
            script->continuous_option_1c0.option_value =
                ScanInt(static_cast<bool*>(0)) != 0;
            script->continuous_option_1c0.enabled =
                ScanInt(static_cast<bool*>(0)) != 0;
            script->value_1c3 = ScanInt(static_cast<bool*>(0)) != 0;
        } else if (tag == "[exp bonus rate]") {
            script->exp_bonus_enabled_1c4 = 1;
            script->exp_bonus_rate_1c8 = ScanFloat(static_cast<bool*>(0));
        } else if (tag == "[pc exp bonus rate]") {
            script->value_1cc = 1;
            script->pc_exp_bonus_rate_1d0 =
                ScanFloat(static_cast<bool*>(0));
        } else if (tag == "[shared effect]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (success) {
                script->value_1d4 = static_cast<unsigned char>(value == 1);
            }
        } else if (tag == "[daily delete item]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (success) {
                script->daily_delete_item_ = static_cast<unsigned char>(value);
            }
        } else if (tag == "[daily purchase limit]") {
            std::string purchase_scope;
            if (ScanStr(&purchase_scope) != 1) {
                return 0;
            }
            bool success = false;
            const int purchase_limit = ScanInt(&success);
            if (!success) {
                return 0;
            }
            // CLIENT_EA: 0x02051598. Only the exact literal `account` maps
            // to account scope. `charac`, `trade`, and any other valid
            // string all map to the client's zero-valued policy.
            script->daily_purchase_scope =
                purchase_scope == "account"
                    ? STACKABLE_DAILY_PURCHASE_SCOPE_ACCOUNT
                    : STACKABLE_DAILY_PURCHASE_SCOPE_CHARACTER_OR_OTHER;
            script->daily_purchase_limit = purchase_limit;
        } else if (tag == "[usable expired item]") {
            // Marker-only tag; the target client consumes no payload.
            script->usable_expired_item = 1;
        } else if (tag == "[hardcore mode disable]") {
            // Marker-only tag. The runtime field is positive by default.
            script->hardcore_mode_enabled = 0;
        } else if (tag == "[total usable count]") {
            int32_t total_usable_count = 0;
            if (!ReadRequiredStackableInteger(&total_usable_count)) {
                return 0;
            }
            script->total_usable_count = total_usable_count;
        } else if (tag == "[enchant random]") {
            const int result = ReadStackableEnchantRandom(
                &script->metadata.enchant_random);
            int32_t weight_total = 0;
            if (result == STACKABLE_NESTED_IMPORT_TOTAL_FAILURE &&
                IsOfficialEnchantRandomNonCanonicalTotal(
                    item_id,
                    script->metadata.enchant_random,
                    &weight_total)) {
                std::fprintf(
                    stdout,
                    "[PVF][Stackable] compatibility file=%s item=%d "
                    "tag=[enchant random] weight_total=%d "
                    "action=retain-complete-record\n",
                    filename,
                    item_id,
                    weight_total);
            } else if (result != STACKABLE_NESTED_IMPORT_SUCCESS) {
                // CLIENT_EA: handler @0x0205C91E ignores this nested parser's
                // return value.  Keep the decoded prefix and let the outer
                // importer consume any remaining registered close tags.
                std::fprintf(
                    stderr,
                    "[PVF][Stackable] field parse warning file=%s "
                    "tag=[enchant random] result=%d action=retain-prefix\n",
                    filename,
                    result);
            }
        } else if (tag == "[/er_enchant]" ||
                   tag == "[/enchant random]") {
            // When the nested parser returns before its close tokens, the
            // target client's outer tag registry accepts both as no-ops.
        } else if (tag == "[equipment level emancipate]") {
            // Repeated outer blocks deliberately do not clear this object.
            if (!ReadStackableEquipmentLevelEmancipate(
                    &script->metadata.equipment_level_emancipate)) {
                return 0;
            }
        } else if (tag == "[custom upgrade type]") {
            // CLIENT_EA: ImportStackableScript handler @0x0205DE56.
            // A string mismatch is the one hard whole-file failure in this
            // batch; recognized and unknown strings are both last-wins.
            std::string upgrade_type;
            if (ScanStr(&upgrade_type) != 1) {
                return 0;
            }
            script->metadata.custom_upgrade_type =
                CustomUpgradeTypeFromName(upgrade_type);
        } else if (tag == "[element attack posion]") {
            // `posion` is the literal target PVF spelling.  A partial row
            // cannot be represented by the runtime metadata owner.
            StackableElementAttackPoisonMetadata row;
            if (!ReadElementAttackPoisonRow(&row)) return 0;
            script->metadata.element_attack_poison_rows.push_back(row);
        } else if (tag == "[emancipate grade max]") {
            if (!ReadEmancipateMaximum(
                    &script->metadata.emancipate_maximum_by_kind, 0)) {
                return 0;
            }
        } else if (tag == "[emancipate amplify max]") {
            if (!ReadEmancipateMaximum(
                    &script->metadata.emancipate_maximum_by_kind, 1)) {
                return 0;
            }
        } else if (tag == "[emancipate genuineGrade max]") {
            if (!ReadEmancipateMaximum(
                    &script->metadata.emancipate_maximum_by_kind, 2)) {
                return 0;
            }
        } else if (tag == "[usable datetime]") {
            std::string raw_datetime;
            int32_t local_time32 = 0;
            if (ScanStr(&raw_datetime) != 1 ||
                !ParseUsableDateTime19ToTime32(raw_datetime,
                                               &local_time32)) {
                return 0;
            }
            script->metadata.usable_datetime.raw_value = raw_datetime;
            script->metadata.usable_datetime.local_time32 = local_time32;
            script->metadata.usable_datetime.configured = 1;
        } else if (tag == "[man summon random apc]") {
            if (!ReadStackableRandomApcRows(
                    "[/man summon random apc]",
                    &script->metadata.male_random_apc_rows)) {
                return 0;
            }
        } else if (tag == "[woman summon random apc]") {
            if (!ReadStackableRandomApcRows(
                    "[/woman summon random apc]",
                    &script->metadata.female_random_apc_rows)) {
                return 0;
            }
        } else if (tag == "[stackable action limit index]") {
            if (!ReadStackableActionLimitIndexSet(
                    &script->metadata.stackable_action_limit_index_set)) {
                return 0;
            }
        } else if (tag == "[stackable action pair indexes]") {
            if (!ReadStackableActionPairIndexMap(
                    &script->metadata.stackable_action_pair_index_map)) {
                return 0;
            }
        } else if (tag == "[stackable action result limit indexes]") {
            if (!ReadStackableActionResultLimitIndexes(
                    &script->metadata
                         .stackable_action_result_limit_indexes_by_group,
                    &script->metadata
                         .stackable_action_result_limit_value_totals_by_group)) {
                return 0;
            }
        } else if (tag == "[usable dungeon]") {
            ReadStackableUsableDungeonIds(&script->metadata);
        } else if (tag == "[usable equip type]") {
            if (!ReadStackableUsableEquipmentTypes(&script->metadata)) {
                return 0;
            }
        } else if (tag == "[usable server type]") {
            ReadStackableUsableServerTypes(
                &script->usable_server_types_218);
        } else if (tag == "[chn random image percent]") {
            if (!ReadClosedRandomImagePercentRows(
                    &script->metadata.random_image_percent_rows)) {
                return 0;
            }
        } else if (tag == "[disguise appendage]") {
            if (!ReadClosedDisguiseAppendages(
                    &script->metadata.disguise_appendages)) {
                return 0;
            }
        } else if (tag == "[emancipate grow apply]") {
            if (!ReadClosedEmancipateGrowApplyGroups(
                    &script->metadata.emancipate_grow_apply_groups)) {
                return 0;
            }
        } else if (tag == "[emancipate material revision]") {
            if (!ReadClosedEmancipateMaterialRevisions(
                    &script->metadata.emancipate_material_revisions)) {
                return 0;
            }
        } else if (tag == "[stackable appendage]") {
            if (!ReadClosedStackableAppendagePaths(
                    &script->metadata.stackable_appendage_paths)) {
                return 0;
            }
        } else if (tag == "[use broadcast]") {
            int32_t use_broadcast = 0;
            if (!ReadRequiredStackableInteger(&use_broadcast)) {
                return 0;
            }
            script->metadata.use_broadcast = use_broadcast;
        } else if (tag == "[package data include usable period]") {
            std::vector<int> raw_rows;
            if (!ReadClosedStackableIntegerVector(
                    "[/package data include usable period]", 3u,
                    &raw_rows)) {
                return 0;
            }
            std::vector<StackablePackageDataWithUsablePeriod> rows;
            rows.reserve(raw_rows.size() / 3u);
            for (size_t index = 0u; index < raw_rows.size(); index += 3u) {
                StackablePackageDataWithUsablePeriod row;
                row.item_index = raw_rows[index];
                row.item_count = raw_rows[index + 1u];
                row.usable_period = raw_rows[index + 2u];
                rows.push_back(row);
            }
            script->metadata.package_data_with_usable_period.swap(rows);
        } else if (tag == "[color tag explain]") {
            if (ScanStr(&script->metadata.color_tag_explain) != 1) {
                return 0;
            }
        } else if (tag == "[action usable dungeon]") {
            if (!ReadClosedStackableIntegerVector(
                    "[/action usable dungeon]", 1u,
                    &script->metadata.action_usable_dungeon_ids)) {
                return 0;
            }
        } else if (tag == "[create date]") {
            if (ScanStr(&script->metadata.create_date) != 1) {
                return 0;
            }
        } else if (tag == "[reinforcement usable item list]") {
            if (!ReadClosedStackableIntegerVector(
                    "[/reinforcement usable item list]", 1u,
                    &script->metadata.reinforcement_usable_item_ids)) {
                return 0;
            }
        } else if (tag == "[equipment separate reinforcement ticket]") {
            StackableEquipmentSeparateReinforcementTicket ticket;
            if (!ReadRequiredStackableInteger(&ticket.primary_value) ||
                !ReadRequiredStackableInteger(&ticket.secondary_value) ||
                ScanStr(&ticket.operation) != 1 ||
                !ReadRequiredStackableInteger(&ticket.reinforcement_value)) {
                return 0;
            }
            script->metadata.equipment_separate_reinforcement_ticket =
                ticket;
            script->metadata
                .equipment_separate_reinforcement_ticket_configured = 1;
        } else if (tag == "[reward equipment count]") {
            if (!ReadRequiredStackableInteger(
                    &script->metadata.reward_equipment_count)) {
                return 0;
            }
        } else if (tag == "[lottery use need item]") {
            StackableLotteryRequiredItem required_item;
            if (!ReadRequiredStackableInteger(&required_item.item_index) ||
                !ReadRequiredStackableInteger(&required_item.item_count)) {
                return 0;
            }
            script->metadata.lottery_required_item = required_item;
            script->metadata.lottery_required_item_configured = 1;
        } else if (tag == "[stackable action limit indexes]") {
            if (!ReadClosedStackableIntegerVector(
                    "[/stackable action limit indexes]", 1u,
                    &script->metadata.stackable_action_limit_indexes)) {
                return 0;
            }
        } else if (tag == "[restrict buy level cashshop]") {
            if (!ReadRequiredStackableInteger(
                    &script->metadata.restrict_buy_level_cashshop)) {
                return 0;
            }
        } else if (tag == "[appendage stackable buff index]") {
            if (!ReadClosedStackableIntegerVector(
                    "[/appendage stackable buff index]", 1u,
                    &script->metadata.appendage_stackable_buff_indexes)) {
                return 0;
            }
        } else if (tag == "[hide booster info]") {
            if (!ReadRequiredStackableInteger(
                    &script->metadata.hide_booster_info)) {
                return 0;
            }
        } else if (tag == "[auto use on drop]") {
            script->metadata.auto_use_on_drop = 1;
        } else if (tag == "[daily rebirth box]") {
            script->metadata.daily_rebirth_box = 1;
        } else if (tag == "[flavor]") {
            script->metadata.flavor = 1;
        } else if (tag == "[payback charac disable]") {
            script->metadata.payback_charac_disable = 1;
        } else if (tag == "[using limit info]") {
            script->metadata.using_limit_info = 1;
        } else if (tag == "[APID string]") {
            std::string apid_string;
            if (ScanStr(&apid_string) != 1 ||
                !ReadRequiredStackableClosingTag("[/APID string]")) {
                return 0;
            }
            script->metadata.apid_string.swap(apid_string);
        } else if (tag == "[action disable map]") {
            if (!ReadClosedStackableIntegerVector(
                    "[/action disable map]", 1u,
                    &script->metadata.action_disable_map_ids)) {
                return 0;
            }
        } else if (tag == "[add price]") {
            int32_t add_price = 0;
            if (!ReadRequiredStackableInteger(&add_price)) {
                return 0;
            }
            script->metadata.add_price = add_price;
            script->metadata.add_price_configured = 1;
        } else if (tag == "[auto rooting]") {
            StackableAutoRootingMetadata auto_rooting;
            if (ScanStr(&auto_rooting.target) != 1 ||
                !ReadRequiredStackableInteger(&auto_rooting.raw_value_1) ||
                !ReadRequiredStackableInteger(&auto_rooting.raw_value_2) ||
                !ReadRequiredStackableClosingTag("[/auto rooting]")) {
                return 0;
            }
            script->metadata.auto_rooting = auto_rooting;
        } else if (tag == "[avatar gift type]") {
            int32_t avatar_gift_type = 0;
            if (!ReadRequiredStackableInteger(&avatar_gift_type) ||
                !IsAvatarGiftType(avatar_gift_type)) {
                return 0;
            }
            script->metadata.avatar_gift_type = avatar_gift_type;
        } else if (tag == "[bp recovery]") {
            StackableBpRecoveryMetadata recovery;
            if (ScanStr(&recovery.operation) != 1 ||
                !ReadRequiredStackableInteger(&recovery.amount) ||
                !ReadRequiredStackableInteger(&recovery.duration) ||
                ScanStr(&recovery.target) != 1) {
                return 0;
            }
            script->metadata.bp_recovery = recovery;
        } else if (tag == "[buff additional value]") {
            StackableBuffAdditionalValueMetadata value;
            if (ScanStr(&value.operation) != 1 ||
                !ReadRequiredStackableInteger(&value.value)) {
                return 0;
            }
            script->metadata.buff_additional_value = value;
        } else if (tag == "[convert boost item]") {
            if (!ReadClosedConvertBoostItems(
                    &script->metadata.convert_boost_items)) {
                return 0;
            }
        } else if (tag == "[correct answer]") {
            if (!ReadRequiredStackableInteger(
                    &script->metadata.correct_answer_item_index)) {
                return 0;
            }
        } else if (tag == "[incorrect answer]") {
            if (!ReadRequiredStackableInteger(
                    &script->metadata.incorrect_answer_item_index)) {
                return 0;
            }
        } else if (tag == "[guild member point]") {
            if (!ReadRequiredStackableInteger(
                    &script->metadata.guild_member_point)) {
                return 0;
            }
        } else if (tag == "[invisible stack limit]") {
            if (!ReadRequiredStackableInteger(
                    &script->metadata.invisible_stack_limit)) {
                return 0;
            }
        } else if (tag == "[is protection of god]") {
            if (!ReadRequiredStackableInteger(
                    &script->metadata.is_protection_of_god)) {
                return 0;
            }
        } else if (tag == "[must use at pcbang]") {
            if (!ReadRequiredStackableInteger(
                    &script->metadata.must_use_at_pcbang)) {
                return 0;
            }
        } else if (tag == "[open broadcasting info]") {
            script->metadata.open_broadcasting_info = 1;
        } else if (tag == "[open confirm window on use]") {
            std::string confirm_window;
            if (ScanStr(&confirm_window) != 1) {
                return 0;
            }
            script->metadata.open_confirm_window_on_use.swap(confirm_window);
        } else if (tag == "[purchase limit belmaias grade]") {
            if (!ReadRequiredStackableInteger(
                    &script->metadata.purchase_limit_belmaias_grade)) {
                return 0;
            }
        } else if (tag == "[recipe output upgradable]") {
            int32_t output_upgradable = 0;
            if (!ReadRequiredStackableInteger(&output_upgradable)) {
                return 0;
            }
            script->metadata.recipe_output_upgradable = output_upgradable;
            script->metadata.recipe_output_upgradable_configured = 1;
        } else if (tag == "[shared effect ani]") {
            if (!ReadClosedSharedEffectAnimations(
                    &script->metadata.shared_effect_animations)) {
                return 0;
            }
        } else if (tag == "[unusable check from own items]") {
            if (!ReadClosedStackableIntegerVector(
                    "[/unusable check from own items]", 1u,
                    &script->metadata.unusable_check_from_own_item_ids)) {
                return 0;
            }
        } else if (tag == "[use action packet]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (success) {
                script->use_action_packet_ =
                    static_cast<unsigned char>(value != 0);
            }
        } else if (tag == "[collision item]") {
            script->values_194.clear();
            bool success = false;
            int value = ScanInt(&success);
            while (success) {
                script->values_194.push_back(value);
                value = ScanInt(&success);
            }
        } else if (tag == "[increase status type]") {
            std::string type;
            if (ScanStr(&type) != 1) {
                return 0;
            }
            script->value_224 = getStackableIncreaseStatusType(type);
            bool success = false;
            int value = ScanInt(&success);
            while (success) {
                script->values_228.push_back(value);
                value = ScanInt(&success);
            }
        } else if (tag == "[my status]") {
            script->status_generate_2f0.enabled = 1;
            script->status_generate_2f0.values.push_back(6.0f);

            std::string status;
            ScanStr(&status);
            const float status_type =
                static_cast<float>(getActiveStatusToEnumValue(status));
            script->status_generate_2f0.value_10 =
                ScanInt(static_cast<bool*>(0));
            script->status_generate_2f0.value_0c =
                ScanInt(static_cast<bool*>(0));
            const float value =
                static_cast<float>(ScanInt(static_cast<bool*>(0)));
            script->status_generate_2f0.values.push_back(status_type);
            script->status_generate_2f0.values.push_back(value);

            std::string option;
            while (ScanStr(&option) == 1) {
                int value_count = 0;
                if (option == "blind" || option == "slow" ||
                    option == "haste") {
                    value_count = 2;
                } else if (option == "stone" || option == "confuse" ||
                           option == "weakness" ||
                           option == "armor break" ||
                           option == "weapon break" || option == "poison" ||
                           option == "lightning" || option == "bleeding") {
                    value_count = 1;
                } else if (option == "burn" || option == "bless" ||
                           option == "curse") {
                    value_count = 4;
                }
                for (int index = 0; index != value_count; ++index) {
                    script->status_generate_2f0.values.push_back(
                        ScanFloat(static_cast<bool*>(0)));
                }
            }
        } else if (tag == "[passive object in stackable]") {
            bool success = true;
            while (success) {
                STPassiveObjectInStackable passive_object;
                passive_object.values_00[0] = ScanInt(&success);
                if (!success) {
                    break;
                }
                // The old branch uses the same token-success flag but only
                // tests it after the leading field, before pushing the row.
                for (int index = 1; index != 5; ++index) {
                    passive_object.values_00[index] = ScanInt(&success);
                }
                script->passive_objects_20c.push_back(passive_object);
            }
        } else if (tag == "[package data]") {
            script->package_data_26c.clear();
            bool success = false;
            int item_index = ScanInt(&success);
            while (success) {
                STStackablePackageData package_data;
                package_data.item_index = item_index;
                package_data.item_count = ScanInt(static_cast<bool*>(0));
                script->package_data_26c.push_back(package_data);
                item_index = ScanInt(&success);
            }
        } else if (tag == "[secret add item]") {
            script->package_data_2a8.clear();
            bool success = false;
            int item_index = ScanInt(&success);
            while (success) {
                STStackablePackageData package_data;
                package_data.item_index = item_index;
                package_data.item_count = ScanInt(static_cast<bool*>(0));
                script->package_data_2a8.push_back(package_data);
                item_index = ScanInt(&success);
            }
        } else if (tag == "[package data selection]") {
            std::vector<STStackablePackageData> package_selection;
            bool success = false;
            int item_index = ScanInt(&success);
            while (success) {
                STStackablePackageData package_data;
                package_data.item_index = item_index;
                package_data.item_count = ScanInt(static_cast<bool*>(0));
                package_selection.push_back(package_data);
                item_index = ScanInt(&success);
            }
            script->package_data_278.push_back(package_selection);
        } else if (tag == "[hp recovery]" || tag == "[mp recovery]") {
            STRecovery& recovery = tag == "[hp recovery]"
                ? script->recovery_2b4
                : script->recovery_2c8;
            std::string sign;
            ScanStr(&sign);
            recovery.sign = static_cast<unsigned char>(sign == "+" ? 0 : 1);
            recovery.value = ScanInt(static_cast<bool*>(0));
            recovery.duration = ScanInt(static_cast<bool*>(0));
            std::string target;
            ScanStr(&target);
            recovery.target = target == "myself" ? 0 : 1;
            recovery.enabled = 1;
        } else if (tag == "[active status recovery]") {
            // IDA writes +0x04/+0x08/+0x0c of STStatusRecovery for the
            // active-status form; +0x00 remains the exception-status slot.
            std::string status;
            ScanStr(&status);
            script->status_recovery_2dc.value =
                getActiveStatusToEnumValue(status);
            script->status_recovery_2dc.target =
                ScanInt(static_cast<bool*>(0));
            std::string target;
            ScanStr(&target);
            script->status_recovery_2dc.value_0c =
                target == "myself" ? 0 : 1;
            script->status_recovery_2dc.enabled = 1;
        } else if (tag == "[except status recovery]") {
            // IDA writes +0x00/+0x08/+0x0c for the exception-status form;
            // +0x04 remains the active-status slot.
            std::string status;
            ScanStr(&status);
            script->status_recovery_2dc.status_type =
                getExcepttionStatusToEnumValue(status);
            script->status_recovery_2dc.target =
                ScanInt(static_cast<bool*>(0));
            std::string target;
            ScanStr(&target);
            script->status_recovery_2dc.value_0c =
                target == "myself" ? 0 : 1;
            script->status_recovery_2dc.enabled = 1;
        } else if (tag == "[buff]") {
            std::string buff;
            ScanStr(&buff);
            script->buff_308.buff_type = getBuffToEnumValue(buff);
            script->buff_308.value = ScanInt(static_cast<bool*>(0));
            std::string target;
            ScanStr(&target);
            script->buff_308.target = target == "myself" ? 0 : 1;
            script->buff_308.enabled = 1;
        } else if (tag == "[monster summons]" ||
                   tag == "[event monster summons]") {
            const int field_count =
                tag == "[monster summons]" ? 5 : 6;
            for (int index = 0; index != field_count; ++index) {
                bool success = false;
                script->summon_monster_318.values_00[index] =
                    ScanInt(&success);
                if (!success) {
                    return 0;
                }
            }
            script->summon_monster_318.enabled = 1;
        } else if (tag == "[summon apc]") {
            for (int index = 0; index != 5; ++index) {
                bool success = false;
                script->summon_apc_334.values_00[index] =
                    ScanInt(&success);
                if (!success) {
                    return 0;
                }
            }
            script->summon_apc_334.enabled = 1;
            // Registered scripts use both forms: five values followed by an
            // exact close, or the same five values followed immediately by
            // the next top-level field/EOF.  Consume only the adjacent close
            // and preserve an omitted-close successor for the outer parser.
            bool close_is_type = false;
            bool close_success = false;
            std::string close_or_next_tag;
            ScanTypeOrInt(close_is_type, close_or_next_tag,
                          close_success, false);
            if (!close_success) {
                if (g_dnfLex.getLastToken() != DNF_TOK_EOF) {
                    return 0;
                }
            } else if (!close_is_type) {
                return 0;
            } else if (close_or_next_tag != "[/summon apc]") {
                tag = close_or_next_tag;
                has_pending_tag = true;
            }
        } else if (tag == "[summon npc]") {
            bool success = false;
            script->value_34c = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[advance altar need gage]") {
            script->values_4f0[0] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[guild exp amount]") {
            script->value_388 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[do not delete]") {
            if (script->value_1e4 == 16) {
                script->values_3d4[1] = 0;
            }
        } else if (tag == "[use 2nd upgrade table]") {
            script->values_3d4[0] = 1;
        } else if (tag == "[limit dungeon]") {
            script->limit_dungeon_ids.clear();
            bool success = false;
            int dungeon_id = ScanInt(&success);
            if (!success) {
                return 0;
            }
            while (success) {
                script->limit_dungeon_ids.insert(dungeon_id);
                dungeon_id = ScanInt(&success);
            }
        } else if (tag == "[bead limited usable item]") {
            script->set_510.clear();
            bool success = false;
            int item_id_value = ScanInt(&success);
            if (!success) {
                return 0;
            }
            while (success) {
                script->set_510.insert(item_id_value);
                item_id_value = ScanInt(&success);
            }
        } else if (tag == "[add socket limited avatar]") {
            script->add_socket_limited_avatar_ids.clear();
            bool success = false;
            int avatar_item_id = ScanInt(&success);
            if (!success) {
                return 0;
            }
            while (success) {
                script->add_socket_limited_avatar_ids.insert(avatar_item_id);
                avatar_item_id = ScanInt(&success);
            }
        } else if (tag == "[resent day]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (!success) {
                return 0;
            }
            script->resent_day_value = value < 0 ? 0 : value;
        } else if (tag == "[cera coupon]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (!success) {
                return 0;
            }
            script->cera_coupon = static_cast<uint8_t>(value > 0);
        } else if (tag == "[exclusive dungeon]") {
            std::string tooltip_policy;
            if (ScanStr(&tooltip_policy) != 1) {
                return 0;
            }
            script->exclusive_dungeon_tooltip_enabled =
                static_cast<uint8_t>(tooltip_policy != "tooltip off");
            script->exclusive_dungeon_ids.clear();
            bool success = false;
            int dungeon_id = ScanInt(&success);
            if (!success) {
                return 0;
            }
            while (success) {
                script->exclusive_dungeon_ids.insert(dungeon_id);
                dungeon_id = ScanInt(&success);
            }
        } else if (tag == "[avatar booster preview]") {
            script->avatar_booster_preview_item_ids.clear();
            bool success = false;
            int avatar_item_id = ScanInt(&success);
            if (!success) {
                return 0;
            }
            while (success) {
                script->avatar_booster_preview_item_ids.push_back(
                    avatar_item_id);
                avatar_item_id = ScanInt(&success);
            }
        } else if (tag == "[disable]") {
            script->value_38c = 0;
            // CLIENT_EA: ImportStackableScript_ParseDisable @ 0x0205B5F8.
            // DNF12 requires and ignores one numeric payload.  The 0828
            // official scripts used a marker-only form, so preserve that
            // source compatibility without losing the following tag.
            bool is_type = false;
            bool scan_success = false;
            std::string following_tag;
            ScanTypeOrInt(is_type, following_tag, scan_success, false);
            if (!scan_success) {
                if (g_dnfLex.getLastToken() != DNF_TOK_EOF) {
                    return 0;
                }
            } else if (is_type) {
                if (following_tag != "[/disable]") {
                    tag = following_tag;
                    has_pending_tag = true;
                }
            } else {
                bool close_is_type = false;
                bool close_success = false;
                std::string close_or_next_tag;
                ScanTypeOrInt(close_is_type, close_or_next_tag,
                              close_success, false);
                if (!close_success) {
                    if (g_dnfLex.getLastToken() != DNF_TOK_EOF) {
                        return 0;
                    }
                } else if (!close_is_type) {
                    return 0;
                } else if (close_or_next_tag != "[/disable]") {
                    tag = close_or_next_tag;
                    has_pending_tag = true;
                }
            }
        } else if (tag == "[use item emoticon index]") {
            script->value_390 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[use effect explain]") {
            script->value_394 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[expert type]") {
            std::string expert_type;
            ScanStr(&expert_type);
            if (expert_type == "[alchemist]") {
                script->value_3c0 = 2;
            } else if (expert_type == "[enchanter]") {
                script->value_3c0 = 1;
            } else if (expert_type == "[doll_controller]") {
                script->value_3c0 = 4;
            } else {
                script->value_3c0 = 0;
            }
        } else if (tag == "[bead item]") {
            bool success = false;
            int first = ScanInt(&success);
            while (success) {
                const int second = ScanInt(&success);
                if (!success) {
                    break;
                }
                script->pairs_3c4.push_back(std::make_pair(first, second));
                first = ScanInt(&success);
            }
        } else if (tag == "[monster card id]") {
            if (!script->monster_card_ids.empty()) {
                return 0;
            }
            while (true) {
                bool is_type = false;
                bool success = false;
                std::string close_or_next_tag;
                const int card_item_id = ScanTypeOrInt(
                    is_type, close_or_next_tag, success, false);
                if (!success) {
                    if (g_dnfLex.getLastToken() != DNF_TOK_EOF ||
                        script->monster_card_ids.size() != 1u) {
                        return 0;
                    }
                    break;
                }
                if (is_type) {
                    if (close_or_next_tag == "[/monster card id]") {
                        if (script->monster_card_ids.empty()) {
                            return 0;
                        }
                        break;
                    }
                    // Only the observed legacy single-id form may omit the
                    // close.  Multi-id random beads require an exact close so
                    // a malformed list cannot absorb the following field.
                    if (script->monster_card_ids.size() != 1u) {
                        return 0;
                    }
                    tag = close_or_next_tag;
                    has_pending_tag = true;
                    break;
                }
                if (card_item_id < 0) {
                    return 0;
                }
                script->monster_card_ids.push_back(card_item_id);
            }
            script->value_3d0 = script->monster_card_ids.front();
        } else if (tag == "[shop doll]") {
            bool success = false;
            script->values_44c[2] = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[unseal scroll level limit]") {
            bool success = false;
            script->values_44c[3] = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[monstercard bind]") {
            bool success = false;
            script->values_44c[4] = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[alchemist extraction]") {
            bool success = false;
            script->values_44c[5] = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[enchanter extraction]") {
            bool success = false;
            script->values_44c[6] = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[doll_controller extraction]") {
            bool success = false;
            script->values_44c[7] = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[unlimited waste]") {
            bool success = false;
            script->values_44c[10] = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[minimum itemmaking level]") {
            std::string equipment_type;
            if (ScanStr(&equipment_type) != 1) {
                return 0;
            }
            int type = -1;
            if (equipment_type == "weapon") type = 0;
            else if (equipment_type == "cloth") type = 1;
            else if (equipment_type == "leather") type = 2;
            else if (equipment_type == "larmor") type = 3;
            else if (equipment_type == "harmor") type = 4;
            else if (equipment_type == "plate") type = 5;
            else if (equipment_type == "amulet") type = 6;
            else if (equipment_type == "wrist") type = 7;
            else if (equipment_type == "ring") type = 8;
            else if (equipment_type == "support") type = 9;
            else if (equipment_type == "magic stone") type = 10;
            if (type == -1) {
                return 0;
            }
            script->value_448 = type;
            if (ScanInt(&script->values_44c[0]) != 1) {
                return 0;
            }
        } else if (tag == "[type]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (!success) {
                return 0;
            }
            script->value_410 = static_cast<unsigned char>(value);
        } else if (tag == "[evolution creature]") {
            bool success = false;
            script->evolution_creature_id = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[onemore check]") {
            bool success = false;
            ScanInt(&success);
            if (success) {
                script->value_418 = 1;
                ScanStr(&script->string_414);
            }
        } else if (tag == "[usable game server type]") {
            bool success = false;
            script->values_44c[8] = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[levelup range]") {
            bool success = false;
            script->values_44c[9] = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[lottery use cost]") {
            bool success = false;
            script->values_44c[11] = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[chat notice gold]") {
            bool success = false;
            ScanInt(&success);
            if (!success) {
                return 0;
            }
            script->value_47c = ScanInt(&success);
            if (!success) {
                return 0;
            }
            if (!ReadRequiredStackableClosingTag(
                    "[/chat notice gold]")) {
                return 0;
            }
        } else if (tag == "[random option unseal]") {
            script->value_4bc = 0;
            script->value_4bc = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[stat desc]") {
            if (ScanStr(&script->string_4b8) != 1) {
                return 0;
            }
        } else if (tag == "[success rate]") {
            script->values_4f0[1] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[broadcast type]") {
            script->values_4f0[2] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[maintain ability]") {
            script->values_4f0[3] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[fail output]") {
            script->values_500.clear();
            bool success = false;
            int value = ScanInt(&success);
            while (success) {
                script->values_500.push_back(value);
                value = ScanInt(&success);
            }
        } else if (tag == "[trade limit max]") {
            bool success = false;
            const int value = ScanInt(&success);
            if (success) {
                script->value_50c = value;
            }
        } else if (tag == "[target item id]") {
            bool success = false;
            int item_index = ScanInt(&success);
            while (success) {
                script->set_4d8.insert(item_index);
                item_index = ScanInt(&success);
            }
        } else if (tag == "[3choro enchant]") {
            std::string section;
            if (ScanType(section, true) != 1 || section != "[probability]") {
                return 0;
            }
            bool success = false;
            script->value_411 =
                static_cast<uint8_t>(ScanInt(&success));
            if (!success) {
                return 0;
            }
            script->value_412 =
                static_cast<uint8_t>(ScanInt(&success));
            if (!success) {
                return 0;
            }

            while (true) {
                if (ScanType(section, true) != 1) {
                    return 0;
                }
                if (section == "[/3choro enchant]") {
                    break;
                }
                if (section != "[check]") {
                    return 0;
                }

                STEnchantSystemMapKey key;
                STEnchantSystemMapData data;
                key.value_00 = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                key.value_04 = static_cast<uint8_t>(ScanInt(&success));
                if (!success) {
                    return 0;
                }
                std::string equipment_type;
                if (ScanStr(&equipment_type) != 1) {
                    return 0;
                }
                key.value_08 = getEquipmentTypeToEnumValue(equipment_type);

                // CLIENT_EA: ImportStackableScript @ 0x156D9CC. The client
                // consumes these IDs into a check-local container only.
                std::vector<int> hidden_skill_indices;
                while (true) {
                    if (ScanType(section, true) != 1) {
                        return 0;
                    }
                    if (section == "[hide skill]") {
                        hidden_skill_indices.clear();
                        bool hide_success = false;
                        int hidden_skill = ScanInt(&hide_success);
                        while (hide_success) {
                            hidden_skill_indices.push_back(hidden_skill);
                            hidden_skill = ScanInt(&hide_success);
                        }
                        continue;
                    }
                    if (section == "[/hide skill]") {
                        continue;
                    }
                    if (section != "[skill]") {
                        break;
                    }
                    key.job = static_cast<uint8_t>(ScanInt(&success));
                    if (!success) {
                        return 0;
                    }
                    data.skill_data.clear();
                    importSkillDataUp(data.skill_data);
                    if (ScanType(section, true) != 1) {
                        return 0;
                    }
                    if (section == "[skill explain]") {
                        ScanStr(&data.skill_explain);
                    }
                    script->enchant_map_3f8.insert(
                        std::make_pair(key, data));
                }
                if (section != "[/check]") {
                    return 0;
                }
            }
        } else if (tag == "[enchant table]") {
            // CLIENT_EA: ImportStackableScript handler @0x0205A901.
            // A repeated table resets only its expected index; the existing
            // module sequences are updated/extended in place.
            if (!ReadStackableEnchantTable(&script->enchant_table, filename)) {
                return 0;
            }
        } else if (tag == "[enchant]") {
            // The old parser opens module 19 first, and switches to module
            // 18 only after the nested [pvp] delimiter.  Both records use
            // the same EquipmentParameterInfo grammar as equipment scripts.
            EquipmentParameterInfo* active_parameter = 0;
            std::map<int, EquipmentParameterInfo*>::iterator parameter_it =
                script->module_parameters_4c0.find(19);
            if (parameter_it == script->module_parameters_4c0.end()) {
                active_parameter = new EquipmentParameterInfo();
                script->module_parameters_4c0.insert(
                    std::make_pair(19, active_parameter));
            } else {
                active_parameter = parameter_it->second;
            }
            active_parameter->values_280[101].integer = 2;
            int parameter_first = 0;
            int parameter_second = 0;

            std::string section;
            while (true) {
                // In the original ImportStackableScript [enchant] loop, the
                // return value of ScanType is intentionally ignored.
                // ScanType advances past scalar values and leaves the next
                // type tag in section.  In particular, [cool time] 10000
                // must be followed by processing [if], not by terminating
                // this block when ScanType reports the intervening scalar.
                ScanType(section, true);
                if (section == "[/enchant]") {
                    break;
                }
                if (section == "[pvp]") {
                    parameter_it = script->module_parameters_4c0.find(18);
                    if (parameter_it == script->module_parameters_4c0.end()) {
                        active_parameter = new EquipmentParameterInfo();
                        script->module_parameters_4c0.insert(
                            std::make_pair(18, active_parameter));
                    } else {
                        active_parameter = parameter_it->second;
                    }
                    active_parameter->values_280[101].integer = 2;
                    parameter_first = 0;
                    parameter_second = 0;
                    continue;
                }
                // IDA deliberately ignores this return value: unhandled
                // parameter tags remain owned by the enclosing enchant block.
                importEquipmentParameterInfo(active_parameter,
                                             section,
                                             filename,
                                             parameter_first,
                                             parameter_second);
            }
        } else if (tag == "[portable disjoint]") {
            bool success = false;
            script->values_44c[1] = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[equipment upgrade]") {
            bool success = false;
            const int enabled = ScanInt(&success);
            if (success) {
                script->booster_select_420.enabled =
                    static_cast<uint8_t>(enabled);
            }
        } else if (tag == "[booster category name]") {
            std::string filename;
            while (ScanStr(&filename) == 1) {
                script->booster_select_420.filenames.push_back(filename);
            }
        } else if (tag == "[booster selection num]") {
            bool success = false;
            const int count = ScanInt(&success);
            if (success) {
                script->booster_select_420.value_08 = count;
            }
        } else if (tag == "[booster category num]") {
            bool success = false;
            const int count = ScanInt(&success);
            if (success && count <= 2) {
                if (count <= 0) {
                    script->booster_select_420.value_00 = 0;
                    script->booster_select_420.value_04 = 0;
                } else {
                    const int first = ScanInt(&success);
                    if (success) {
                        if (count == 1) {
                            script->booster_select_420.value_00 = first;
                            script->booster_select_420.value_04 = 0;
                        } else {
                            const int second = ScanInt(&success);
                            if (success) {
                                script->booster_select_420.value_00 = first;
                                script->booster_select_420.value_04 = second;
                            }
                        }
                    }
                }
            }
        } else if (tag == "[avatar package preview info]") {
            ScanStr(&script->string_36c);
            script->value_370 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[creature preview info]") {
            script->value_374 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[consume item]") {
            bool success = false;
            int item_index = ScanInt(&success);
            while (success) {
                const int count = ScanInt(&success);
                if (!success) {
                    break;
                }
                script->pairs_378.push_back(
                    std::make_pair(item_index, count));
                item_index = ScanInt(&success);
            }
        } else if (tag == "[avatar emblem target type]") {
            std::string emblem;
            while (ScanStr(&emblem) == 1) {
                const int type = getAvatarEmblemType(emblem.c_str());
                if (type == 0) {
                    return 0;
                }
                script->value_384 |= static_cast<uint16_t>(type);
            }
        } else if (tag == "[stat change]") {
            std::string sign;
            while (ScanStr(&sign) == 1) {
                STStatChange change;
                change.enabled = sign == "+" ? 0 : 1;
                bool success = false;
                change.value = ScanInt(&success);
                std::string status;
                ScanStr(&status);
                change.stat_type = getChangeStatusType(status);
                if (change.stat_type == 77) {
                    change.stat_type = getActivePropertyTypeToEnumValue(status);
                    change.duration = 1;
                }
                script->stat_changes_350.values.push_back(change);
            }
        } else if (tag == "[stat change duration]") {
            script->stat_changes_350.value_0c =
                ScanInt(static_cast<bool*>(0));
            std::string target;
            ScanStr(&target);
            script->stat_changes_350.value_10 = target == "myself" ? 0 : 1;
            script->stat_changes_350.enabled = 1;
        } else if (tag == "[avatar select ability change]") {
            std::string job_name;
            if (ScanStr(&job_name) != 1) {
                return 0;
            }
            const int job = ::getCharacterJob(job_name.c_str());
            if (job == oldsrv::config::kCharacterJobCommon &&
                job_name != "[all]") {
                return 0;
            }
            std::string equipment_name;
            if (ScanStr(&equipment_name) != 1) {
                return 0;
            }
            const int equipment_type = GetEquipmentType(equipment_name.c_str());
            if (equipment_type == oldsrv::config::kEquipmentTypeInvalid &&
                equipment_name != "[all]") {
                return 0;
            }
            bool success = false;
            const int option = ScanInt(&success);
            if (!success || option >= 4) {
                return 0;
            }
            script->avatar_option_change_480.option_0 =
                static_cast<int8_t>(job);
            script->avatar_option_change_480.option_1 =
                static_cast<int8_t>(equipment_type);
            script->avatar_option_change_480.option_2 =
                static_cast<int8_t>(option);
            script->value_4b4 = 1;
        } else if (tag == "[usable avatar index]") {
            bool success = false;
            int avatar_index = ScanInt(&success);
            while (success) {
                if (avatar_index <= 0 ||
                    !script->set_484.insert(avatar_index).second) {
                    return 0;
                }
                avatar_index = ScanInt(&success);
            }
            script->value_4b4 = 1;
        } else if (tag == "[avatar select ability except]") {
            bool success = false;
            int avatar_index = ScanInt(&success);
            while (success) {
                if (avatar_index < 0 ||
                    !script->set_49c.insert(avatar_index).second) {
                    return 0;
                }
                avatar_index = ScanInt(&success);
            }
        } else if (tag == "[action type]") {
            std::string type;
            if (ScanStr(&type) != 1) {
                return 0;
            }
            script->value_1ec = getStackableActionType(type);
            if (script->value_1ec == 0) {
                const bool client_unmapped = ContainsStackableTag(
                    kClientUnmappedStackableActionTags, type);
                if (!client_unmapped) {
                    std::fprintf(
                        stderr,
                        "[PVF][Stackable] action tag rejected file=%s "
                        "tag=%s reason=unknown-action-tag\n",
                        filename,
                        type.c_str());
                    return 0;
                }
                script->client_unmapped_action_name = type;
            }
            bool success = false;
            int value = ScanInt(&success);
            while (success) {
                script->values_1f0.push_back(value);
                value = ScanInt(&success);
            }
        } else if (tag == "[creature item list]") {
            // CLIENT_EA: ImportStackableScript_ParseCreatureItemListPairs
            // @ 0x0154E4C0. Values are source/destination creature item IDs.
            if (script->value_1ec != kChangeCreatureActionType) {
                continue;
            }
            bool success = false;
            int source_item_id = ScanInt(&success);
            while (success) {
                const int destination_item_id = ScanInt(&success);
                if (!success) {
                    break;
                }
                script->values_1f0.push_back(source_item_id);
                script->values_1f0.push_back(destination_item_id);
                source_item_id = ScanInt(&success);
            }
        } else if (tag == "[action usable place]") {
            std::string place;
            while (ScanStr(&place) == 1) {
                script->usable_places_1fc.push_back(
                    static_cast<StackableAction::UsablePlace>(
                        getStackableActionUsablePlace(place)));
            }
        } else if (tag == "[action usable server type]") {
            std::string server_type;
            while (ScanStr(&server_type) == 1) {
                script->usable_server_types_218.push_back(
                static_cast<StackableAction::UsableServerType>(
                        getStackableActionUsableServerType(server_type)));
            }
        } else if (tag == "[premium]") {
            script->value_190 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[appendage group]") {
            script->values_1ac[2] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[linking quest index]") {
            script->values_1ac[0] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[sub type]") {
            script->value_1e8 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[move wav]") {
            ScanStr(&script->item.name);
        } else if (tag == "[disable icon]") {
            ScanStr(&script->string_1dc);
            script->value_1e0 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[applying range]") {
            script->value_1d8 = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[additional item]") {
            script->rabbit_boxes_1a0.clear();
            CRabbitBox item;
            item.setItemIndex(ScanInt(static_cast<bool*>(0)));
            item.SetItemCount(ScanInt(static_cast<bool*>(0)));
            item.SetDropRate(ScanInt(static_cast<bool*>(0)));
            script->rabbit_boxes_1a0.push_back(item);
        } else if (tag == "[booster info]") {
            std::string section;
            while (true) {
                if (ScanType(section, true) != 1) {
                    return 0;
                }
                if (section == "[/booster info]") {
                    break;
                }

                stStackableBoosterElement_t element;
                element.category = script->booster_284.tag2Type(section.c_str());
                if (element.category == STACKABLE_BOOSTER_INVALID) {
                    return 0;
                }

                bool success = false;
                if (element.category == STACKABLE_BOOSTER_CHARACTER) {
                    std::string character_job_name;
                    if (ScanStr(&character_job_name) != 1) {
                        return 0;
                    }
                    element.character_job =
                        ::getCharacterJob(character_job_name.c_str());
                    if (!oldsrv::config::IsPlayableCharacterJob(
                            element.character_job)) {
                        return 0;
                    }

                    const int minimum_character_level = ScanInt(&success);
                    if (!success || minimum_character_level < 0 ||
                        minimum_character_level > 0xffff) {
                        return 0;
                    }
                    const int maximum_character_level = ScanInt(&success);
                    if (!success ||
                        maximum_character_level < minimum_character_level ||
                        maximum_character_level > 0xffff) {
                        return 0;
                    }
                    element.minimum_character_level =
                        static_cast<unsigned short>(minimum_character_level);
                    element.maximum_character_level =
                        static_cast<unsigned short>(maximum_character_level);
                }

                element.item_count = ScanInt(&success);
                if (!success || element.item_count < 0) {
                    return 0;
                }

                int accumulated_rate = 0;
                std::string closing_tag;
                while (true) {
                    bool is_type = false;
                    bool scan_success = false;
                    const int item_index = ScanTypeOrInt(
                        is_type, closing_tag, scan_success, true);
                    if (!scan_success) {
                        return 0;
                    }
                    if (is_type) {
                        break;
                    }

                    stStackableBoosterItemInfo_t item;
                    item.item_index = item_index;
                    const int rate = ScanInt(&success);
                    if (!success || rate < 0 ||
                        accumulated_rate > INT_MAX - rate) {
                        return 0;
                    }
                    accumulated_rate += rate;
                    item.accumulated_rate = accumulated_rate;
                    const int item_count = ScanInt(&success);
                    if (!success || item_count < 0 || item_count > 0xffff) {
                        return 0;
                    }
                    item.item_count = static_cast<unsigned short>(item_count);
                    if (element.category <= 1) {
                        item.category_data.selection.avatar_option_0d =
                            static_cast<unsigned char>(ScanInt(&success));
                        if (!success) {
                            return 0;
                        }
                        item.category_data.selection.avatar_option_0e =
                            static_cast<unsigned char>(ScanInt(&success));
                        if (!success) {
                            return 0;
                        }
                    }
                    if (element.category == STACKABLE_BOOSTER_BROADCAST) {
                        item.category_data.broadcast_policy = ScanInt(&success);
                        if (!success) {
                            return 0;
                        }
                    }
                    element.items.push_back(item);
                }

                if (element.category !=
                    script->booster_284.tag2EndType(closing_tag.c_str())) {
                    return 0;
                }
                element.total_rate = accumulated_rate;
                script->booster_284.elements.push_back(element);
            }
        } else if (tag == "[booster select category]") {
            int first_category = 0;
            int second_category = 0;
            ScanInt(&first_category);
            ScanInt(&second_category);

            std::vector<stStackableBoosterItemInfo_t> items;
            int equipment_upgrade = 0;
            int equipment_separate = 0;
            int equipment_grade = 0;
            std::vector<int> default_items;
            std::vector<int> recommended_items;
            std::vector<std::pair<int, int> > reinforcement_level_weights;
            std::vector<std::pair<int, int> > forced_avatar_options;
            std::string section;
            while (ScanType(section, true) == 1) {
                if (section == "[booster equipment upgrade]") {
                    if (ScanInt(&equipment_upgrade) != 1) {
                        return 0;
                    }
                } else if (section == "[booster equipment separate]") {
                    if (ScanInt(&equipment_separate) != 1) {
                        return 0;
                    }
                } else if (section == "[booster equipment grade]") {
                    if (ScanInt(&equipment_grade) != 1) {
                        return 0;
                    }
                } else if (section == "[random probability]") {
                    if (equipment_upgrade != 0xff) {
                        return 0;
                    }
                    reinforcement_level_weights.clear();
                    bool success = false;
                    int reinforcement_level = ScanInt(&success);
                    while (success) {
                        const int selection_weight = ScanInt(&success);
                        if (!success) {
                            break;
                        }
                        reinforcement_level_weights.push_back(
                            std::make_pair(reinforcement_level,
                                           selection_weight));
                        reinforcement_level = ScanInt(&success);
                    }
                } else if (section == "[force insert avatar option]") {
                    forced_avatar_options.clear();
                    bool success = false;
                    int first_value = ScanInt(&success);
                    while (success) {
                        const int second_value = ScanInt(&success);
                        if (!success) {
                            break;
                        }
                        forced_avatar_options.push_back(
                            std::make_pair(first_value, second_value));
                        first_value = ScanInt(&success);
                    }
                } else if (section == "[/random probability]" ||
                           section == "[/force insert avatar option]") {
                    continue;
                } else if (section == "[default select]") {
                    int count = 0;
                    if (ScanInt(&count) != 1) {
                        return 0;
                    }
                    for (int index = 0; index < count; ++index) {
                        default_items.push_back(
                            ScanInt(static_cast<bool*>(0)));
                    }
                } else if (section == "[recommend]") {
                    int count = 0;
                    if (ScanInt(&count) != 1) {
                        return 0;
                    }
                    for (int index = 0; index < count; ++index) {
                        recommended_items.push_back(
                            ScanInt(static_cast<bool*>(0)));
                    }
                } else {
                    if (section == "[/booster select category]") {
                        break;
                    }

                    stStackableBoosterElement_t element;
                    element.category =
                        script->booster_284.tag2Type(section.c_str());
                    int total_rate = 0;
                    while (true) {
                        bool success = false;
                        stStackableBoosterItemInfo_t item;
                        item.item_index = ScanInt(&success);
                        if (!success) {
                            break;
                        }
                        item.item_count = static_cast<unsigned short>(
                            ScanInt(&success));
                        if (element.category <= 1) {
                            item.category_data.selection.avatar_option_0d =
                                static_cast<unsigned char>(ScanInt(&success));
                            item.category_data.selection.avatar_option_0e =
                                static_cast<unsigned char>(ScanInt(&success));
                        }
                        item.equipment_upgrade =
                            static_cast<unsigned char>(
                                element.category == 4 ? equipment_upgrade : 0);
                        item.equipment_separate =
                            static_cast<unsigned char>(
                                element.category == 4
                                    ? equipment_separate
                                    : 0);
                        item.equipment_grade =
                            static_cast<unsigned char>(
                                element.category == 4 ? equipment_grade : 0);
                        item.default_selected = static_cast<unsigned char>(
                            std::find(default_items.begin(),
                                      default_items.end(),
                                      item.item_index) != default_items.end());
                        item.category_data.selection.recommended =
                            static_cast<unsigned char>(
                                std::find(recommended_items.begin(),
                                          recommended_items.end(),
                                          item.item_index) !=
                                recommended_items.end());
                        item.reinforcement_level_weights =
                            reinforcement_level_weights;
                        item.forced_avatar_options = forced_avatar_options;
                        items.push_back(item);
                    }
                    element.total_rate = total_rate;
                }
            }

            script->booster_284.category_items[
                std::make_pair(static_cast<char>(first_category),
                               static_cast<char>(second_category))] = items;
            allow_extra_booster_select_category_closer = true;
        } else if (tag == "[/booster select category]") {
            // One registered target script places one additional close after
            // two independently complete category blocks.  The target outer
            // dispatcher accepts that immediate no-op token.  Keep the
            // exception positional and one-shot; a detached or second extra
            // closer remains a hard schema error.
            if (!immediately_follows_booster_select_category ||
                extra_booster_select_category_closer_seen) {
                return 0;
            }
            extra_booster_select_category_closer_seen = true;
        } else if (tag == "[RANDOMBOX]") {
            // The target client registers only the uppercase spelling and
            // stores this hierarchy in STStackableScript's random-box owner.
            // Keep the raw 3+4*N blocks intact for the formal lifecycle
            // projection instead of collapsing them into generic int_data.
            if (random_box_seen || script->metadata.random_box.configured ||
                !ReadClosedRandomBox(&script->metadata.random_box,
                                     "[/RANDOMBOX]")) {
                return 0;
            }
            random_box_seen = true;
            allow_extra_random_box_closer = true;
        } else if (tag == "[/RANDOMBOX]") {
            // Two registered CN scripts contain exactly one consecutive
            // duplicate close after a complete RANDOMBOX.  Accept only that
            // observed one-shot form; a detached or repeated closer remains
            // a hard parse error.
            if (!immediately_follows_random_box ||
                extra_random_box_closer_seen) {
                return 0;
            }
            extra_random_box_closer_seen = true;
        } else if (tag == "[RANDOMBOX_GOBLIN]") {
            if (script->metadata.goblin_random_box.configured ||
                !ReadClosedRandomBox(&script->metadata.goblin_random_box,
                                     "[/RANDOMBOX_GOBLIN]")) {
                return 0;
            }
        } else if (tag == "[RANDOMBOX_SAMSUNG]") {
            if (script->metadata.samsung_random_box.configured ||
                !ReadClosedRandomBox(&script->metadata.samsung_random_box,
                                     "[/RANDOMBOX_SAMSUNG]")) {
                return 0;
            }
        } else if (tag == "[randombox]") {
            if (random_box_seen || script->metadata.random_box.configured ||
                !ReadClosedRandomBox(&script->metadata.random_box,
                                     "[/randombox]")) {
                return 0;
            }
            random_box_seen = true;
        } else if (tag == "[randombox_goblin]") {
            if (!ReadClosedRandomBox(&script->metadata.goblin_random_box,
                                     "[/randombox_goblin]")) {
                return 0;
            }
        } else if (tag == "[randombox_samsung]") {
            if (!ReadClosedRandomBox(&script->metadata.samsung_random_box,
                                     "[/randombox_samsung]")) {
                return 0;
            }
        } else if (tag == "[booster category autoget from item]") {
            if (!ReadClosedBoosterCategoryAutoget(
                    &script->metadata.booster_category_autoget_item_ids)) {
                return 0;
            }
        } else if (tag == "[random]") {
            script->values_248.clear();
            script->monthly_item_metadata.clear();
            std::string section;
            while (ScanType(section, true) == 1 && section != "[/random]") {
                if (section == "[random list]") {
                    std::vector<int> values;
                    bool success = false;
                    int value = ScanInt(&success);
                    while (success) {
                        values.push_back(value);
                        value = ScanInt(&success);
                    }
                    script->values_248.push_back(values);
                } else if (section == "[sealing removal item]") {
                    script->values_254.clear();
                    bool success = false;
                    int value = ScanInt(&success);
                    while (success) {
                        script->values_254.push_back(value);
                        value = ScanInt(&success);
                    }
                } else if (section == "[default list]") {
                    bool success = false;
                    int value = ScanInt(&success);
                    while (success) {
                        script->values_260.push_back(value);
                        value = ScanInt(&success);
                    }
                } else if (section == "[monthly item]") {
                    std::vector<int> monthly_values;
                    std::string closing_tag;
                    while (true) {
                        bool is_type = false;
                        bool scan_success = false;
                        const int value = ScanTypeOrInt(
                            is_type, closing_tag, scan_success, true);
                        if (!scan_success) {
                            return 0;
                        }
                        if (is_type) {
                            break;
                        }
                        monthly_values.push_back(value);
                    }
                    if (closing_tag != "[/monthly item]" ||
                        monthly_values.empty() ||
                        (monthly_values.size() % 7u) != 0u) {
                        return 0;
                    }
                    for (size_t index = 0u;
                         index < monthly_values.size(); index += 7u) {
                        StackableMonthlyItemMetadata metadata;
                        metadata.field_0 = monthly_values[index];
                        metadata.item_id = monthly_values[index + 1u];
                        metadata.count = monthly_values[index + 2u];
                        metadata.field_3 = monthly_values[index + 3u];
                        metadata.field_4 = monthly_values[index + 4u];
                        metadata.start_epoch = monthly_values[index + 5u];
                        metadata.end_epoch = monthly_values[index + 6u];
                        script->monthly_item_metadata.push_back(metadata);
                    }
                } else if (section == "[not enough item msg]") {
                    if (!script->metadata.random_not_enough_item_message.empty() ||
                        ScanStr(&script->metadata.random_not_enough_item_message) !=
                            1) {
                        return 0;
                    }
                    int token_type = -1;
                    int value = 0;
                    std::string closing_tag;
                    if (!ScanAnyData(token_type, closing_tag, value, true) ||
                        token_type != STACKABLE_PARSED_TAG ||
                        closing_tag != "[/random]") {
                        return 0;
                    }
                    section = "[/random]";
                    break;
                }
            }
        } else if (tag == "[stackable type]") {
            std::string type;
            if (ScanStr(&type) != 1) {
                return 0;
            }
            script->item.strings_b0[4] = type;
            script->value_1e4 = FindStackableType(
                kStackableItemTypes,
                sizeof(kStackableItemTypes) / sizeof(kStackableItemTypes[0]),
                type);
            if (script->value_1e4 < 0) {
                std::fprintf(
                    stderr,
                    "[PVF][Stackable] item type rejected file=%s tag=%s "
                    "reason=unknown-stackable-type\n",
                    filename,
                    type.c_str());
                return 0;
            }
            if (script->value_1e4 == STACKABLE_SERVER_ITEM_TYPE_COUPON) {
                int32_t coupon_category = 0;
                int32_t common_payload = 0;
                if (!ReadRequiredStackableInteger(&coupon_category) ||
                    !ReadRequiredStackableInteger(&common_payload) ||
                    coupon_category <= 0 || common_payload != 0) {
                    return 0;
                }
                script->coupon_category = coupon_category;
                script->item.values_a8[0] = common_payload;
            } else {
                if (!ReadRequiredStackableInteger(
                        &script->item.values_a8[0])) {
                    return 0;
                }
            }
        } else if (tag == "[creature minimum level]") {
            script->values_240[0] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[set item master]") {
            script->values_240[1] = ScanInt(static_cast<bool*>(0));
        } else if (tag == "[use wav]") {
            if (ScanStr(&script->strings_234[2]) != 1) {
                return 0;
            }
        } else if (tag == "[item category]") {
            if (ReadItemCategoryList(&script->item.item_categories) != 1) {
                return 0;
            }
        } else if (tag == "[routing priority]") {
            script->item.value_113 = 1;
            std::string job_name;
            while (ScanStr(&job_name) == 1) {
                if (job_name == "[/routing priority]") {
                    break;
                }
                const int job = getCharacterJobToEnumValue(job_name);
                if (job == -1) {
                    break;
                }
                bool success = false;
                const int priority = ScanInt(&success);
                if (!success) {
                    break;
                }
                if (priority <= 0 || priority > 4) {
                    return 0;
                }
                script->item.special_drop_items.push_back(
                    std::make_pair(job, priority));
            }
        } else if (tag == "[special monster drop]" ||
                   tag == "[difficulty for extra drop]" ||
                   tag == "[dungeon type for extra drop]") {
            if (StackableScriptSpecialMonsterDrop(script, tag, filename) != 1) {
                return 0;
            }
        } else if (tag == "[usable world]") {
            script->item.usable_worlds.clear();
            for (int world = scanWorldType(); world != 2;
                 world = scanWorldType()) {
                script->item.usable_worlds.insert(world);
            }
        } else if (tag == "[expertjob only]") {
            std::vector<STItemScript::SEXPERTJOB::SUSABLE>& usable =
                script->item.expert_job.usable;
            usable.clear();
            std::string expert_job_name;
            while (ScanStr(&expert_job_name) == 1) {
                int expert_job_type = 0;
                if (expert_job_name == "enchanter") {
                    expert_job_type = 1;
                } else if (expert_job_name == "alchemist") {
                    expert_job_type = 2;
                } else if (expert_job_name == "disjointer") {
                    expert_job_type = 3;
                } else if (expert_job_name == "doll_controller") {
                    expert_job_type = 4;
                } else if (expert_job_name == "all") {
                    expert_job_type = 5;
                } else {
                    return 0;
                }
                bool success = false;
                const int expert_job_value = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                STItemScript::SEXPERTJOB::SUSABLE entry;
                entry.type = expert_job_type;
                entry.value = expert_job_value;
                usable.push_back(entry);
            }
            if (usable.empty()) {
                return 0;
            }
        } else if (tag == "[prof material variation]") {
            bool success = true;
            script->item.expert_job.material_variation =
                ScanFloat(&success);
            if (!success ||
                script->item.expert_job.material_variation <= -100.0f) {
                return 0;
            }
        } else if (tag == "[prof compound rate]") {
            bool success = true;
            script->item.expert_job.compound_rate = ScanFloat(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[dye type]") {
            bool success = false;
            const int dye_type = ScanInt(&success);
            if (success) {
                script->item.dye_info.type = dye_type;
            }
        } else if (tag == "[dye info]") {
            bool success = false;
            int first = ScanInt(&success);
            while (success) {
                const int second = ScanInt(&success);
                if (!success) {
                    break;
                }
                script->item.dye_info.colors.push_back(
                    std::make_pair(first, second));
                first = ScanInt(&success);
            }
        } else if (tag == "[emancipate ticket]") {
            script->item.value_112 = 1;
            script->value_398 =
                static_cast<unsigned short>(ScanInt(static_cast<bool*>(0)));
        } else if (tag == "[equipment reinforcement ticket]") {
            bool success = false;
            script->value_39a = 1;
            script->value_39c =
                static_cast<unsigned short>(ScanInt(&success));
            if (!success) {
                return 0;
            }
            script->value_39e = static_cast<unsigned char>(ScanInt(&success));
            if (!success) {
                return 0;
            }
        } else if (tag == "[equipment amplify reinforcement ticket]") {
            bool success = false;
            script->value_39f = 1;
            script->value_3a0 = ScanInt(&success);
            if (!success) {
                return 0;
            }
            script->values_3a4[0] = static_cast<unsigned char>(ScanInt(&success));
            if (!success) {
                return 0;
            }
        } else if (tag == "[check usable itemlevel]") {
            bool success = false;
            script->pair_440.first = ScanInt(&success);
            if (!success) {
                return 0;
            }
            script->pair_440.second = ScanInt(&success);
            if (!success) {
                return 0;
            }
            script->value_43c = 1;
        } else if (tag == "[amplification random value]") {
            // IDA preserves earlier entries and std::map::insert keeps the
            // first value for a duplicate source key.
            script->values_3a4[1] = 1;
            bool success = false;
            int source = ScanInt(&success);
            while (success) {
                const int target = ScanInt(&success);
                if (!success) {
                    break;
                }
                script->map_3a8.insert(std::make_pair(source, target));
                source = ScanInt(&success);
            }
        } else if (tag == "[upgrade limit cube info]") {
            std::string section;
            while (ScanType(section, true) == 1 &&
                   section != "[/upgrade limit cube info]") {
                if (section == "[A condition item]") {
                    bool success = false;
                    int index = ScanInt(&success);
                    while (success) {
                        const int count = ScanInt(&success);
                        if (!success) {
                            return 0;
                        }
                        script->limit_cube_3d8.condition_items.push_back(
                            std::make_pair(index, count));
                        index = ScanInt(&success);
                    }
                } else if (section == "[B condition item]") {
                    bool success = false;
                    script->limit_cube_3d8.value_0c = ScanInt(&success);
                    if (!success) {
                        return 0;
                    }
                    script->limit_cube_3d8.value_10 = ScanInt(&success);
                    if (!success) {
                        return 0;
                    }
                } else if (section == "[result item]") {
                    bool success = false;
                    int index = ScanInt(&success);
                    while (success) {
                        const int count = ScanInt(&success);
                        if (!success) {
                            return 0;
                        }
                        const int value = ScanInt(&success);
                        if (!success) {
                            return 0;
                        }
                        stLimitCubeResult result;
                        result.item_index = index;
                        result.item_count = count;
                        result.probability = value;
                        script->limit_cube_3d8.results.push_back(result);
                        index = ScanInt(&success);
                    }
                }
            }
        } else {
            std::fprintf(
                stderr,
                "[PVF][Stackable] top-level tag rejected file=%s tag=%s "
                "reason=unknown-or-unimplemented-top-level-tag\n",
                filename,
                tag.c_str());
            return 0;
        }
    }

    for (std::set<int>::const_iterator job = impossible_jobs.begin();
         job != impossible_jobs.end(); ++job) {
        script->item.usable_job_flags[*job] = 0;
        script->item.usable_jobs.erase(*job);
    }

    if (script->item.value_24 == -1) {
        script->item.value_24 = script->item.values_08[3];
    }
    if (script->value_1e4 == STACKABLE_SERVER_ITEM_TYPE_AVATAR_GIFT &&
        !IsAvatarGiftType(script->metadata.avatar_gift_type)) {
        return 0;
    }
    if (script->value_1e4 == STACKABLE_SERVER_ITEM_TYPE_EQUIPMENT_EFFECT &&
        (script->item.int_data.size() != 1u ||
         (script->item.int_data[0] != 0 &&
          script->item.int_data[0] != 1))) {
        return 0;
    }
    if (script->value_1e4 == STACKABLE_SERVER_ITEM_TYPE_GOLD_KALEIDO &&
        (script->item.values_a8[0] != 0 ||
         script->metadata.usable_equipment_types_configured == 0 ||
         script->metadata.usable_equipment_types.empty())) {
        return 0;
    }
    if (script->value_1e4 == STACKABLE_SERVER_ITEM_TYPE_QUIZ &&
        (script->item.values_a8[0] != 0 ||
         script->metadata.correct_answer_item_index <= 0 ||
         script->metadata.incorrect_answer_item_index <= 0 ||
         script->metadata.correct_answer_item_index ==
             script->metadata.incorrect_answer_item_index)) {
        return 0;
    }
    if (script->value_1e4 == STACKABLE_SERVER_ITEM_TYPE_RANDOM_DISGUISE &&
        (script->item.values_a8[0] != 0 ||
         script->item.string_data.empty() ||
         script->item.int_data.size() !=
             script->item.string_data.size() * 2u ||
         script->item.value_28 <= 0 || script->item.value_2c <= 0)) {
        return 0;
    }
    if (script->value_1e4 == STACKABLE_SERVER_ITEM_TYPE_COUPLE_ROOM &&
        (script->item.values_a8[0] != 0 ||
         script->item.value_28 <= 0 || script->item.value_2c <= 0)) {
        return 0;
    }
    if (script->value_1e4 == STACKABLE_SERVER_ITEM_TYPE_SCALE_EFFECT &&
        (script->item.values_a8[0] != 0 ||
         script->item.int_data.size() != 2u ||
         script->item.int_data[0] <= 0 || script->item.int_data[1] <= 0)) {
        return 0;
    }
    if (script->value_1e4 == STACKABLE_SERVER_ITEM_TYPE_ROULETTE_BUFF &&
        (script->item.values_a8[0] != 0 ||
         !script->item.int_data.empty() ||
         !script->item.string_data.empty() ||
         script->value_1ec != 0 || !script->values_1f0.empty())) {
        return 0;
    }
    if (script->value_1e4 ==
            STACKABLE_SERVER_ITEM_TYPE_USUAL_UPGRADE_BUFF ||
        script->value_1e4 ==
            STACKABLE_SERVER_ITEM_TYPE_AMPLIFY_UPGRADE_BUFF) {
        const int32_t bonus = script->item.values_a8[0];
        if (bonus <= 0 || bonus > 100000 ||
            !script->item.int_data.empty() ||
            !script->item.string_data.empty() ||
            script->value_1ec != 0 || !script->values_1f0.empty()) {
            return 0;
        }
        script->upgrade_success_bonus_100000 = bonus;
    }
    if (script->value_1e4 == STACKABLE_SERVER_ITEM_TYPE_APC_LEGACY) {
        if (script->item.values_a8[0] != 1 || script->value_1e8 != 2 ||
            script->item.int_data.size() != 48u ||
            !script->item.string_data.empty() ||
            script->value_1ec != 0 || !script->values_1f0.empty()) {
            return 0;
        }

        std::set<int32_t> unique_ai_characters;
        int64_t total_weight = 0;
        std::vector<StackableApcLegacyCandidate> candidates;
        candidates.reserve(script->item.int_data.size() / 3u);
        for (size_t index = 0u;
             index < script->item.int_data.size(); index += 3u) {
            StackableApcLegacyCandidate candidate;
            candidate.ai_character_id = script->item.int_data[index];
            candidate.selection_weight_100000 =
                script->item.int_data[index + 1u];
            candidate.level = script->item.int_data[index + 2u];
            if (candidate.ai_character_id <= 0 ||
                candidate.selection_weight_100000 <= 0 ||
                candidate.level < oldsrv::config::kCharacterLevelMinimum ||
                candidate.level > oldsrv::config::kCharacterLevelMaximum ||
                !unique_ai_characters.insert(
                    candidate.ai_character_id).second) {
                return 0;
            }
            total_weight += candidate.selection_weight_100000;
            if (total_weight > 100000) {
                return 0;
            }
            candidates.push_back(candidate);
        }
        if (total_weight != 100000 || candidates.size() != 16u) {
            return 0;
        }
        script->apc_legacy_candidates.swap(candidates);
    }
    if (script->item.strings_b0[4] == "[stackable]" &&
        (script->value_1e4 != 7 || script->item.values_a8[0] != 1 ||
         script->value_1ec != 107 || !script->values_1f0.empty() ||
         !script->item.int_data.empty())) {
        return 0;
    }
    if (!ValidateClientUnmappedAction(*script)) {
        return 0;
    }
    script->item.index = item_id == -1
        ? g_stStackableScriptFileList.FindIndexByFullScan(filename)
        : item_id;
    return 1;
}
