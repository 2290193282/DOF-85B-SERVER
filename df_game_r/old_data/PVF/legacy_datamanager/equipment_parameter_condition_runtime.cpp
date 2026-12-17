#include "old_data/PVF/equipment/datamanager/equipment_script.h"
#include "common/config.h"
#include "common/manager/global_tools.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/common/script_value.h"
#include "common/manager/change_status_data.h"
#include "common/manager/striker_public_abi.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

int ReportEquipmentConditionParseFailure(const char* stage,
                                         const std::string& condition_tag) {
    std::fprintf(stderr,
                 "[equipment-condition-parser] failed stage=%s tag=%s "
                 "line=%d token-kind=%d token=%s\n",
                 stage ? stage : "<unknown>",
                 condition_tag.empty() ? "<none>" : condition_tag.c_str(),
                 g_dnfLex.getLastLineNo(),
                 static_cast<int>(g_dnfLex.getLastToken()),
                 g_dnfLex.getLastTokenDataAsString().c_str());
    std::fflush(stderr);
    return 0;
}

int GetSpecifiedSkillCooltimeTargetCase(const std::string& text) {
    if (text == "longest cool time skill") return 0;
    if (text == "shortest cool time skill") return 1;
    if (text == "last used skill") return 2;
    if (text == "random skill") return 3;
    if (text == "all skill") return 4;
    return -1;
}

// CLIENT_EA: PVF_ComparisonOperatorFromStringW @0x01FA2900.
int GetEquipmentComparisonOperatorFromString(const std::string& text) {
    if (text == "=" || text == "==" || text == "[=]") return 1000;
    if (text == ">" || text == "[>]") return 1001;
    if (text == "<" || text == "[<]") return 1002;
    if (text == ">=" || text == "[>=]" || text == "=>" ||
        text == "[=>]") {
        return 1003;
    }
    if (text == "<=" || text == "[<=]" || text == "=<" ||
        text == "[=<]") {
        return 1004;
    }
    if (text == "<>" || text == "[<>]" || text == "!=" ||
        text == "[!=]" || text == "=!" || text == "[=!]" ||
        text == "><" || text == "[><]") {
        return 1005;
    }
    return 1006;
}

// CLIENT_EA: EquipmentTargetType_FromScriptNameW @0x01FA1490.
int GetEquipmentTargetTypeFromString(const std::string& text) {
    if (text == "myself") return 0;
    if (text == "enemy") return 1;
    if (text == "party") return 2;
    if (text == "random party") return 3;
    if (text == "all enemy") return 4;
    if (text == "enemy hp max") return 5;
    if (text == "enemy hp min") return 6;
    if (text == "enemy near") return 7;
    if (text == "enemy far") return 8;
    if (text == "random enemy") return 9;
    if (text == "all enemy by enemy pos") return 10;
    if (text == "all enemy by near enemy pos") return 11;
    if (text == "striker") return 12;
    return 13;
}

// CLIENT_EA: EquipmentCondition_ParseIsStat @0x01FFBA60.  Opcode 52 uses
// this compact comparison vocabulary rather than the generic 1000-series
// operators used by several other equipment conditions.
int GetEquipmentCompactComparisonOperatorFromString(
    const std::string& text) {
    if (text == "<") return 1;
    if (text == "<=" || text == "=<") return 2;
    if (text == "=") return 3;
    if (text == ">=" || text == "=>") return 4;
    if (text == ">") return 5;
    return 0;
}

// CLIENT_EA: EquipmentCondition_StatSelectorFromStringW @0x02000B20.
int GetEquipmentStatSelectorFromString(const std::string& text) {
    if (text == "hp") return 0;
    if (text == "mp") return 1;
    if (text == "vp") return 2;
    if (text == "pvprank") return 3;
    if (text == "pvpwinpoint") return 4;
    return 5;
}

int GetEquipmentTargetCheckSelectorFromString(const std::string& text) {
    if (text == "passiveobject") return 1;
    if (text == "monster") return 2;
    if (text == "apc") return 3;
    return -1;
}

int ParseSpecifiedRemainSkillCooltimeChange(std::vector<float>* values) {
    if (!values) return 0;

    // CLIENT_EA: EquipmentAction_ParseSpecifiedRemainSkillCooltimeChange
    // @0x0200A650.  The client owns this evaluator action and emits the same
    // eight-float program even when optional fields retain their defaults.
    // The server validates the complete grammar here without creating a
    // second action owner or a dead runtime state machine.
    float action[8] = {
        52.0f, 5.0f, 1006.0f, -1.0f,
        1006.0f, -1.0f, 0.0f, -1.0f,
    };
    std::string child;
    std::string text;
    bool success = false;
    while (ScanType(child, true) == 1) {
        if (child == "[/specified remain skill cooltime change]") {
            values->insert(values->end(), action, action + 8);
            return 1;
        }
        if (child == "[target case]") {
            if (ScanStr(&text) != 1) return 0;
            const int target_case =
                GetSpecifiedSkillCooltimeTargetCase(text);
            if (target_case < 0) return 0;
            action[1] = static_cast<float>(target_case);
            continue;
        }
        if (child == "[level condition]" ||
            child == "[cooltime condition]") {
            if (ScanStr(&text) != 1) return 0;
            const int comparator =
                GetEquipmentComparisonOperatorFromString(text);
            const int threshold = ScanInt(&success);
            if (!success) return 0;
            const int comparator_slot =
                child == "[level condition]" ? 2 : 4;
            action[comparator_slot] = static_cast<float>(comparator);
            action[comparator_slot + 1] = static_cast<float>(threshold);
            continue;
        }
        if (child == "[change value]") {
            if (ScanStr(&text) != 1) return 0;
            if (text == "+") {
                action[6] = 0.0f;
            } else if (text == "%") {
                action[6] = 1.0f;
            } else {
                return 0;
            }
            float change_value = 0.0f;
            // CLIENT_EA: PVF_TryReadNumericAsFloat32 @0x01F9A8E0 keeps
            // integer tokens signed before converting them to float.
            if (ScanFloat(&change_value) != 1) return 0;
            action[7] = change_value;
            continue;
        }
        return 0;
    }
    return 0;
}

int ReadActionWithScriptData(const std::string& filename,
                             EquipmentParameterInfo* info,
                             EquipmentParameterScriptData* script_data,
                             std::string& tag,
                             std::vector<float>& values,
                             int unused);

bool IsProvenConditionSequence(const std::string& tag) {
    return tag == "[dungeon check]";
}

bool IsProvenActionSequence(const std::string& tag) {
    return tag == "[passive object]" ||
           tag == "[add absolute defense percent]";
}

bool IsConditionComparator(const std::string& text) {
    return text == "=" || text == "==" || text == "!=" || text == "<" ||
           text == ">" || text == "<=" || text == ">=";
}

int ReadEquipmentIndexPredicate(const std::string& end_tag,
                                std::vector<int>& values,
                                std::vector<std::string>& string_values) {
    bool target_seen = false;
    bool indexes_seen = false;
    bool closed = false;
    std::string child;
    while (ScanType(child, true) == 1) {
        if (child == end_tag) {
            closed = true;
            break;
        }
        if (child == "[target]") {
            std::string target;
            // Every registered DNF12 any-body/not-equipped predicate targets
            // self.  Do not broaden this grammar to an unproven target mode.
            if (target_seen || ScanStr(&target) != 1 ||
                target != "self") {
                return 0;
            }
            target_seen = true;
            string_values.push_back(target);
            continue;
        }
        if (child == "[indexes]") {
            if (indexes_seen) return 0;
            bool is_type = false;
            bool success = false;
            std::string token;
            size_t count = 0u;
            while (1) {
                const int item_index =
                    ScanTypeOrInt(is_type, token, success, true);
                if (is_type) {
                    if (token != "[/indexes]") return 0;
                    break;
                }
                if (!success || item_index <= 0) return 0;
                values.push_back(item_index);
                ++count;
            }
            if (count == 0u) return 0;
            indexes_seen = true;
            continue;
        }
        return 0;
    }
    return closed && target_seen && indexes_seen ? 1 : 0;
}

bool IsLegacyConditionTag(const std::string& tag) {
    // This is the exact vocabulary handled by readCondtion below.  Keeping an
    // explicit admission set makes scanIf fail closed when a new TYPE token is
    // encountered instead of calling the historical void parser and silently
    // dropping the condition.
    return tag == "[target active status on]" ||
           tag == "[target active status]" ||
           tag == "[my active status on]" ||
           tag == "[my active status]" || tag == "[target state]" ||
           tag == "[my state]" || tag == "[target prev state]" ||
           tag == "[my prev state]" || tag == "[attack success]" ||
           tag == "[after attack]" || tag == "[use command]" ||
           tag == "[event hit]" || tag == "[event attack success]" ||
           tag == "[cooltime group]" || tag == "[cooltime]" ||
           tag == "[start cooltime]" || tag == "[my appendage]" ||
           tag == "[combo]" || tag == "[set my state]" ||
           tag == "[target cooltime]" || tag == "[skill cooltime]" ||
           tag == "[casting]" || tag == "[hit]" || tag == "[revive]" ||
           tag == "[aerial]" || tag == "[party death]" ||
           tag == "[overkill]" || tag == "[disable pvp]" ||
           tag == "[target death]" || tag == "[character]" ||
           tag == "[element]" || tag == "[attack condition]" ||
           tag == "[attack type]" || tag == "[target type]" ||
           tag == "[target grade]" || tag == "[distance]" ||
           tag == "[time]" || tag == "[attacker]" ||
           tag == "[event use skill]" || tag == "[skill]" ||
           tag == "[use skill]" || tag == "[skill frame trigger]" ||
           tag == "[skill frame state]" ||
           tag == "[change status in range]" ||
           tag == "[change status]" || tag == "[stat change]" ||
           tag == "[target stat]" || tag == "[check damage]" ||
           tag == "[party count]" || tag == "[target check]" ||
           tag == "[module]" || tag == "[dungeon check]" ||
           tag == "[attack success effect animation]" ||
           tag == "[slot option]" || tag == "[keep my state]" ||
           tag == "[is stat]" || tag == "[equipment upgrade]" ||
           tag == "[remove equip]" || tag == "[is awakening state]" ||
           tag == "[timing]";
}

// Returns 1 when the DNF12 condition was consumed, 0 when it is not one of
// these productions, and -1 for a malformed instance.  These shapes come from
// the registered DNF12 .equ files and the condition dispatcher rooted at
// CLIENT_EA EquipmentParameter_ParseConditionTag @0x020143F0.  Numeric opcode
// IDs were not recovered authoritatively, so none are manufactured here.
int ReadRegisteredCondition(std::string& tag,
                            std::vector<int>& values,
                            std::vector<std::string>& string_values) {
    std::string comparator;
    int first = 0;
    int second = 0;
    if (tag == "[avatar count in my pocket]") {
        if (ScanStr(&comparator) != 1 ||
            !IsConditionComparator(comparator) || ScanInt(&first) != 1 ||
            first < 0) {
            return -1;
        }
        values.push_back(first);
        string_values.push_back(comparator);
        return 1;
    }
    if (tag == "[enemy death]") {
        if (ScanInt(&first) != 1) return -1;
        values.push_back(first);
        return 1;
    }
    if (tag == "[not my appendage]") {
        if (ScanInt(&first) != 1 || first <= 0) return -1;
        values.push_back(first);
        return 1;
    }
    if (tag == "[passive object exists]") {
        if (ScanInt(&first) != 1 || first <= 0 ||
            ScanStr(&comparator) != 1 ||
            !IsConditionComparator(comparator) || ScanInt(&second) != 1 ||
            second < 0) {
            return -1;
        }
        values.push_back(first);
        values.push_back(second);
        string_values.push_back(comparator);
        return 1;
    }
    if (tag == "[my empty skill slot count]") {
        if (ScanInt(&first) != 1 || first < 0) return -1;
        values.push_back(first);
        return 1;
    }
    if (tag == "[passive object filter]") {
        bool closed = false;
        bool is_type = false;
        bool success = false;
        std::string token;
        while (1) {
            const int object_id =
                ScanTypeOrInt(is_type, token, success, true);
            if (is_type) {
                closed = token == "[/passive object filter]";
                break;
            }
            if (!success || object_id <= 0) return -1;
            values.push_back(object_id);
        }
        return closed && !values.empty() ? 1 : -1;
    }
    if (tag == "[damage check]") {
        std::string operation;
        if (ScanStr(&comparator) != 1 ||
            !IsConditionComparator(comparator) || ScanStr(&operation) != 1 ||
            (operation != "+" && operation != "%") ||
            ScanInt(&first) != 1) {
            return -1;
        }
        values.push_back(first);
        string_values.push_back(comparator);
        string_values.push_back(operation);
        return 1;
    }
    if (tag == "[my appendage count]") {
        if (ScanInt(&first) != 1 || first <= 0 || ScanInt(&second) != 1 ||
            second < 0) {
            return -1;
        }
        values.push_back(first);
        values.push_back(second);
        return 1;
    }
    if (tag == "[any body equipped]") {
        return ReadEquipmentIndexPredicate(
                   "[/any body equipped]", values, string_values)
                   ? 1
                   : -1;
    }
    if (tag == "[not equipped index]") {
        return ReadEquipmentIndexPredicate(
                   "[/not equipped index]", values, string_values)
                   ? 1
                   : -1;
    }
    if (tag == "[check equipment rarity]") {
        std::string slot;
        // CLIENT_EA: EquipmentCondition_ParseCheckEquipmentRarity
        // @0x01FFCF40 emits opcode 77 followed by slot, comparator and rarity.
        // Slot names retain bracketed spellings such as `[coat]`, but the
        // compiled PVF stores them as resolved STRING tokens.  ScanType would
        // skip the complete tuple and stop at the following sibling tag.
        if (ScanStr(&slot) != 1 ||
            GetEquipmentTypeStringToEnum(slot) ==
                oldsrv::config::kEquipmentTypeInvalid ||
            ScanStr(&comparator) != 1 ||
            !IsConditionComparator(comparator) || ScanInt(&first) != 1 ||
            first < 0) {
            return -1;
        }
        values.push_back(first);
        string_values.push_back(slot);
        string_values.push_back(comparator);
        return 1;
    }
    if (tag == "[enemy exists]") {
        if (ScanStr(&comparator) != 1 ||
            !IsConditionComparator(comparator) || ScanInt(&first) != 1 ||
            first < 0) {
            return -1;
        }
        values.push_back(first);
        string_values.push_back(comparator);
        return 1;
    }
    if (tag == "[not target appendage]") {
        if (ScanInt(&first) != 1 || first <= 0) return -1;
        values.push_back(first);
        return 1;
    }
    if (tag == "[target appendage]") {
        // CLIENT_EA: EquipmentCondition_ParseTargetAppendage @0x01FFCAD0
        // emits client IR [opcode 70, appendage_id]; evaluator @0x008B6990
        // belongs exclusively to the client equipment-condition engine.
        // Registered DNF12 equipment encodes one positive ID and no closer.
        // The official server has no corresponding trigger/evaluator, so the
        // outer importer validates it transiently and persists no program.
        if (ScanInt(&first) != 1 || first <= 0) return -1;
        values.push_back(first);
        return 1;
    }
    if (tag == "[gauge appendage state]") {
        if (ScanInt(&first) != 1 || first <= 0 ||
            ScanStr(&comparator) != 1 ||
            !IsConditionComparator(comparator) || ScanInt(&second) != 1) {
            return -1;
        }
        values.push_back(first);
        values.push_back(second);
        string_values.push_back(comparator);
        return 1;
    }
    if (tag == "[check module]") {
        std::string module;
        if (ScanStr(&module) != 1 ||
            (module != "raid dungeon" && module != "not raid dungeon")) {
            return -1;
        }
        string_values.push_back(module);
        return 1;
    }
    if (tag == "[attack by passive object]") {
        if (ScanInt(&first) != 1 || first <= 0) return -1;
        values.push_back(first);
        return 1;
    }
    if (tag == "[equiped creature]") {
        if (ScanInt(&first) != 1 || (first != 0 && first != 1)) return -1;
        values.push_back(first);
        return 1;
    }
    return 0;
}

}  // namespace

// IDA_EA: 0x8991229
// IDA_NAME: _Z21GetApplyStatusInRangePSt6vectorIfSaIfEE
// DEMANGLED: GetApplyStatusInRange(std::vector<float,std::allocator<float>> *)
int GetApplyStatusInRange(std::vector<float>* values) {
    if (!values) {
        return 0;
    }

    // CLIENT_EA: EquipmentAction_ParseApplyStatusInRange @0x01FF7F50.
    // The client emits an eight-float action program in this exact order:
    // opcode 38, source gauge, range start, range step, target status,
    // percent operator flag, per-step increment, and effect cap.
    std::string source_gauge;
    if (ScanStr(&source_gauge) != 1) {
        return 0;
    }

    float source_gauge_selector = 0.0f;
    if (source_gauge == "hp") {
        source_gauge_selector = 0.0f;
    } else if (source_gauge == "mp") {
        source_gauge_selector = 1.0f;
    } else if (source_gauge == "vp") {
        source_gauge_selector = 2.0f;
    } else {
        return 0;
    }

    bool success = false;
    const int range_start = ScanInt(&success);
    if (!success) {
        return 0;
    }
    const int range_step = ScanInt(&success);
    if (!success) {
        return 0;
    }

    std::string target_status;
    if (ScanStr(&target_status) != 1) {
        return 0;
    }
    const int target_status_type = getChangeStatusType(target_status);
    if (target_status_type == 77) {
        return 0;
    }

    std::string operation;
    if (ScanStr(&operation) != 1) {
        return 0;
    }
    float percent_operator = 0.0f;
    if (operation == "+") {
        percent_operator = 0.0f;
    } else if (operation == "%") {
        percent_operator = 1.0f;
    } else {
        return 0;
    }

    const int status_increment = ScanInt(&success);
    if (!success) {
        return 0;
    }
    const int status_cap = ScanInt(&success);
    if (!success) {
        return 0;
    }

    int opcode_bits = 1108869120;  // float 38.0f / 0x42180000
    float opcode = 0.0f;
    std::memcpy(&opcode, &opcode_bits, sizeof(opcode));
    values->push_back(opcode);
    values->push_back(source_gauge_selector);
    values->push_back(static_cast<float>(range_start));
    values->push_back(static_cast<float>(range_step));
    values->push_back(static_cast<float>(target_status_type));
    values->push_back(percent_operator);
    values->push_back(static_cast<float>(status_increment));
    values->push_back(static_cast<float>(status_cap));
    return 1;
}

// IDA_EA: 0x899CD6C
// IDA_NAME: _Z6scanIfP22EquipmentParameterInfoi
// DEMANGLED: scanIf(EquipmentParameterInfo *,int)
static int ReadLegacyCondition(EquipmentParameterInfo* info,
                               std::string& tag,
                               std::vector<int>& values);

static int ReadStatChangeConditionClause(const std::string& stat_name,
                                         std::vector<int>& values) {
    std::string comparator;
    std::string unit;
    if (ScanStr(&comparator) != 1 || ScanStr(&unit) != 1) {
        return 0;
    }

    const int stat_selector =
        GetEquipmentStatSelectorFromString(stat_name);
    const int comparison_operator =
        GetEquipmentComparisonOperatorFromString(comparator);
    if (stat_selector == 5 || comparison_operator == 1006 ||
        (unit != "+" && unit != "%")) {
        return 0;
    }

    bool success = false;
    const int threshold = ScanInt(&success);
    if (!success) {
        return 0;
    }
    values.push_back(22);
    values.push_back(stat_selector);
    values.push_back(comparison_operator);
    values.push_back(unit == "%" ? 1 : 0);
    values.push_back(threshold);
    return 1;
}

void scanIf(EquipmentParameterInfo* info, int unused) {
    (void)scanIfWithScriptData(info, 0, unused);
}

int scanIfWithScriptData(EquipmentParameterInfo* info,
                         EquipmentParameterScriptData* script_data,
                         int unused) {
    (void)unused;
    std::string tag;
    std::string optional_condition_close;
    std::string buffered_tag;
    bool has_buffered_tag = false;
    std::vector<int> values;
    std::vector<std::string> string_values;
    while (1) {
        if (has_buffered_tag) {
            tag = buffered_tag;
            has_buffered_tag = false;
        } else if (ScanType(tag, true) != 1) {
            break;
        }
        values.clear();
        string_values.clear();
        if (tag == "[/if]") {
            return 1;
        }
        // Some equipment conditions have both a paired-block spelling and a
        // legacy flat tuple.  A close is optional only as the immediately
        // following TYPE token.  A delayed, mismatched, or otherwise
        // free-standing close remains fail-closed.
        if (!optional_condition_close.empty()) {
            if (tag == optional_condition_close) {
                optional_condition_close.clear();
                continue;
            }
            optional_condition_close.clear();
        }
        const int registered_result =
            ReadRegisteredCondition(tag, values, string_values);
        if (registered_result < 0) {
            return ReportEquipmentConditionParseFailure(
                "registered-condition", tag);
        }
        if (registered_result == 0) {
            if (!IsLegacyConditionTag(tag)) {
                return ReportEquipmentConditionParseFailure(
                    "unknown-condition", tag);
            }
            if (ReadLegacyCondition(info, tag, values) != 1) {
                return ReportEquipmentConditionParseFailure(
                    "legacy-condition", tag);
            }
            if (tag == "[stat change]") {
                // CLIENT_EA: EquipmentCondition_ParseStatChange
                // @0x0200C880.  Registered DNF12 scripts use four exact tail
                // forms after the first clause: a sibling/[/if] TYPE, the
                // literal `end`, [/stat change], or one second clause followed
                // by `end`.  TypeOrString lookahead preserves a sibling tag
                // instead of making ScanType consume a string tail and report
                // failure after it reaches the valid [/if].
                bool tail_is_type = false;
                std::string tail;
                if (ScanTypeOrStr(tail_is_type, tail, false) != 1) {
                    return ReportEquipmentConditionParseFailure(
                        "stat-change-tail", tag);
                }
                if (tail_is_type) {
                    if (tail == "[/if]") {
                        return 1;
                    }
                    if (tail != "[/stat change]") {
                        buffered_tag = tail;
                        has_buffered_tag = true;
                    }
                } else if (tail == "end") {
                    optional_condition_close = "[/stat change]";
                } else {
                    std::vector<int> second_clause;
                    if (ReadStatChangeConditionClause(tail, second_clause) !=
                        1) {
                        return ReportEquipmentConditionParseFailure(
                            "stat-change-second-clause", tag);
                    }
                    // The client condition program has one leading opcode 22
                    // followed by four DWORDs per clause.  The shared clause
                    // reader emits its own leading opcode, so append only the
                    // second clause payload to the transient program.
                    if (second_clause.size() != 5u ||
                        second_clause.front() != 22) {
                        return ReportEquipmentConditionParseFailure(
                            "stat-change-second-program", tag);
                    }
                    values.insert(values.end(),
                                  second_clause.begin() + 1,
                                  second_clause.end());
                    std::string end_sentinel;
                    if (ScanStr(&end_sentinel) != 1 ||
                        end_sentinel != "end") {
                        return ReportEquipmentConditionParseFailure(
                            "stat-change-end", tag);
                    }
                    optional_condition_close = "[/stat change]";
                }
            } else if (tag == "[event use skill]") {
                optional_condition_close = "[/event use skill]";
            } else if (tag == "[use skill]") {
                optional_condition_close = "[/use skill]";
            }
        } else {
            // CLIENT_EA EquipmentParameter_ParseIfBlock @0x02021220 calls
            // EquipmentParameter_ParseConditionTag @0x020143F0 and stores the
            // resulting opcode/value program in the client-side
            // EquipmentParameterInfo evaluator.  The official server has no
            // matching trigger or packet producer: validate the complete tag
            // shape above, but do not manufacture a dead server-side program.
        }
        if (script_data && IsProvenConditionSequence(tag) && !values.empty()) {
            script_data->condition_sequences.push_back(values);
        }
    }
    return ReportEquipmentConditionParseFailure("if-stream", tag);
}

// IDA_EA: 0x899CE3B
// IDA_NAME: _Z12readCondtionP22EquipmentParameterInfoRSsRSt6vectorIiSaIiEE
// DEMANGLED: readCondtion(EquipmentParameterInfo *,std::string &,std::vector<int,std::allocator<int>> &)
static int ReadSkillConditionIndex(const std::string& job_name,
                                   std::vector<int>& values,
                                   bool allow_common_wildcard) {
    std::string resolved_job_name(job_name);
    const int job_type = getCharacterJobToEnumValue(resolved_job_name);
    const int job_limit = allow_common_wildcard
                              ? oldsrv::config::kCharacterJobWithCommonCount
                              : oldsrv::config::kCharacterJobCount;
    if (job_type < 0 || job_type >= job_limit) {
        return 0;
    }

    bool success = false;
    const int skill_index = ScanInt(&success);
    if (!success) {
        return 0;
    }
    const bool is_common_wildcard =
        allow_common_wildcard &&
        job_type == oldsrv::config::kCharacterJobCommon &&
        skill_index == -1;
    if (skill_index <= 0 && !is_common_wildcard) {
        return 0;
    }

    values.push_back(job_type);
    values.push_back(skill_index);
    return 1;
}

static int ReadLegacyCondition(EquipmentParameterInfo* info,
                               std::string& tag,
                               std::vector<int>& values) {
    std::string text;
    bool success = false;

    if (tag == "[target active status on]" ||
        tag == "[target active status]" ||
        tag == "[my active status on]" ||
        tag == "[my active status]" || tag == "[target state]" ||
        tag == "[my state]" || tag == "[target prev state]" ||
        tag == "[my prev state]") {
        if (ScanStr(&text) != 1) return 0;
        values.push_back(getChangeStatusType(text));
        return 1;
    }
    if (tag == "[attack success]" || tag == "[after attack]" ||
        tag == "[use command]" || tag == "[event hit]" ||
        tag == "[event attack success]" || tag == "[cooltime group]" ||
        tag == "[cooltime]" || tag == "[start cooltime]" ||
        tag == "[my appendage]" || tag == "[combo]" ||
        tag == "[set my state]" || tag == "[target cooltime]") {
        values.push_back(ScanInt(&success));
        return success ? 1 : 0;
    }
    if (tag == "[skill cooltime]") {
        if (ScanStr(&text) != 1) return 0;
        values.push_back(ScanInt(&success));
        return success ? 1 : 0;
    }
    if (tag == "[casting]" || tag == "[hit]" || tag == "[revive]" ||
        tag == "[aerial]" || tag == "[party death]" ||
        tag == "[overkill]" || tag == "[disable pvp]" ||
        tag == "[target death]") {
        values.push_back(ScanInt(&success));
        return success ? 1 : 0;
    }
    if (tag == "[character]") {
        // CLIENT_EA: EquipmentCondition_ParseCharacter @0x0200C060.
        // CLIENT_EA: EquipmentCondition_EvaluateCharacter @0x008B1BC0.
        // The formal condition is [opcode 2, job, variant filter, state
        // filter].  UINT32_MAX is read as signed -1 and disables each filter;
        // omitting either int leaves tokens behind and makes the owning
        // ScanType fail before the next sibling condition.
        if (ScanStr(&text) != 1) return 0;
        std::string job_name(text);
        const int job_type = getCharacterJobToEnumValue(job_name);
        const int character_variant_type = ScanInt(&success);
        if (!success) return 0;
        const int character_state = ScanInt(&success);
        if (!success) return 0;
        values.push_back(2);
        values.push_back(job_type);
        values.push_back(character_variant_type);
        values.push_back(character_state);
        return 1;
    }
    if (tag == "[element]" || tag == "[attack condition]" ||
        tag == "[attack type]" ||
        tag == "[target type]" || tag == "[target grade]" ||
        tag == "[distance]") {
        return ScanStr(&text) == 1 ? 1 : 0;
    }
    if (tag == "[time]") {
        for (int index = 0; index < 3; ++index) {
            values.push_back(ScanInt(&success));
            if (!success) return 0;
        }
        return 1;
    }
    if (tag == "[attacker]") {
        if (ScanStr(&text) != 1) return 0;
        values.push_back(ScanInt(&success));
        return success ? 1 : 0;
    }
    if (tag == "[event use skill]") {
        // CLIENT_EA: EquipmentCondition_ParseEventUseSkill @0x0200CD50.
        // Opcode 35 is followed by one mapped job scope and one skill index.
        // The target corpus also uses common/UINT32_MAX as the wildcard tuple;
        // ScanInt preserves that spelling as signed -1.
        if (ScanStr(&text) != 1) return 0;
        return ReadSkillConditionIndex(text, values, true);
    }
    if (tag == "[skill]") {
        size_t pair_count = 0u;
        while (1) {
            bool is_type = false;
            if (ScanTypeOrStr(is_type, text, true) != 1) {
                return 0;
            }
            if (is_type) {
                return text == "[/skill]" && pair_count > 0u ? 1 : 0;
            }
            if (ReadSkillConditionIndex(text, values, false) != 1) {
                return 0;
            }
            ++pair_count;
        }
    }
    if (tag == "[use skill]") {
        if (ScanStr(&text) != 1) return 0;
        return ReadSkillConditionIndex(text, values, false);
    }
    if (tag == "[skill frame trigger]") {
        if (ScanStr(&text) != 1) return 0;
        values.push_back(ScanInt(&success));
        if (!success || ScanStr(&text) != 1 || !info) return 0;
        values.push_back(info->addString(text));
        values.push_back(ScanInt(&success));
        return success ? 1 : 0;
    }
    if (tag == "[skill frame state]") {
        if (ScanStr(&text) != 1) return 0;
        values.push_back(ScanInt(&success));
        if (!success || ScanStr(&text) != 1 || !info) return 0;
        values.push_back(info->addString(text));
        values.push_back(ScanInt(&success));
        if (!success) return 0;
        values.push_back(ScanInt(&success));
        return success ? 1 : 0;
    }
    if (tag == "[change status in range]") {
        // IDA 0x899CE3B (opcode 48) consumes exactly one status selector
        // followed by two integers.  The 0828 scripts close the surrounding
        // [if] immediately after this tuple; probing for a second string
        // consumes that [/if] token and lets scanIf run into the following
        // [then] block.
        values.push_back(48);
        if (ScanStr(&text) != 1) return 0;
        int status_selector = 0;
        if (text == "mp") {
            status_selector = 1;
        } else if (text == "vp") {
            status_selector = 2;
        }
        values.push_back(status_selector);
        values.push_back(ScanInt(&success));
        if (!success) return 0;
        values.push_back(ScanInt(&success));
        return success ? 1 : 0;
    }
    if (tag == "[change status]") {
        while (ScanStr(&text) == 1 && text != "end") {
            if (ScanStr(&text) != 1 ||
                ScanStr(&text) != 1) {
                return 0;
            }
            values.push_back(ScanInt(&success));
            if (!success) return 0;
        }
        return text == "end" ? 1 : 0;
    }
    if (tag == "[stat change]") {
        // CLIENT_EA: EquipmentCondition_ParseStatChange @0x0200C880.
        // Token 5168 appends exactly the official five-DWORD condition
        // program: opcode 22, stat selector, comparison operator, percent
        // flag, and threshold.  ScanType in the owning [if] parser matches
        // the client scanner by advancing over legacy string tails such as
        // `end`; a directly adjacent [/stat change] is accepted above as a
        // container compatibility spelling so later sibling conditions stay
        // in the same formal EquipmentParameterInfo block.
        std::string stat_name;
        return ScanStr(&stat_name) == 1
                   ? ReadStatChangeConditionClause(stat_name, values)
                   : 0;
    }
    if (tag == "[target stat]") {
        if (ScanStr(&text) != 1 || ScanStr(&text) != 1 ||
            ScanStr(&text) != 1) return 0;
        values.push_back(ScanInt(&success));
        return success ? 1 : 0;
    }
    if (tag == "[check damage]") {
        if (ScanStr(&text) != 1) return 0;
        values.push_back(ScanInt(&success));
        return success ? 1 : 0;
    }
    if (tag == "[party count]") {
        if (ScanStr(&text) != 1) return 0;
        values.push_back(ScanInt(&success));
        return success ? 1 : 0;
    }
    if (tag == "[target check]") {
        // CLIENT_EA: EquipmentCondition_ParseTargetCheck @0x01FFA2D0.
        // CLIENT_EA: EquipmentCondition_EvaluateTargetCheck @0x008B2710.
        // The formal program is opcode 18 followed by selector/key pairs;
        // the evaluator ORs the pairs.  This vector remains temporary because
        // the restored server has no authoritative trigger consumer for it.
        // The official helper tests is_type immediately after every
        // TypeOrString read.  The historical while-condition tested the old
        // value first, entered the body once after reading the close TYPE,
        // and made ScanInt consume the following sibling condition.
        values.push_back(18);
        size_t pair_count = 0u;
        while (1) {
            bool is_type = false;
            if (ScanTypeOrStr(is_type, text, true) != 1) {
                return 0;
            }
            if (is_type) {
                return text == "[/target check]" && pair_count > 0u ? 1 : 0;
            }
            const int target_selector =
                GetEquipmentTargetCheckSelectorFromString(text);
            const int target_key = ScanInt(&success);
            if (target_selector < 0 || !success || target_key <= 0) return 0;
            values.push_back(target_selector);
            values.push_back(target_key);
            ++pair_count;
        }
    }
    if (tag == "[module]") {
        int module = scanModuleType();
        while (module != 17) {
            values.push_back(module);
            module = scanModuleType();
        }
        return 1;
    }
    if (tag == "[dungeon check]") {
        // CLIENT_EA: EquipmentCondition_ParseDungeonCheck @0x01FFB520.
        // Opcode 46 is followed by every dungeon id.  The first TYPE token
        // terminates and is consumed without an exact close comparison; the
        // target helper deliberately ignores the scanner success flag.
        values.push_back(46);
        bool is_type = false;
        while (!is_type) {
            const int dungeon_id =
                ScanTypeOrInt(is_type, text, success, true);
            // The target ignores the success flag for a valid TYPE
            // terminator.  The server must still stop on EOF/malformed input
            // so a truncated block cannot spin forever; the enclosing
            // enchant import subsequently fails because its required close
            // token is absent.
            if (!success) {
                return 0;
            }
            if (!is_type) {
                values.push_back(dungeon_id);
            }
        }
        return 1;
    }
    if (tag == "[attack success effect animation]") {
        const int count = ScanInt(&success);
        if (!success || count < 0) return 0;
        for (int index = 0; success && index < count; ++index) {
            if (ScanStr(&text) != 1) return 0;
            ScanInt(&success);
            if (!success) return 0;
            ScanInt(&success);
        }
        return success ? 1 : 0;
    }
    if (tag == "[slot option]") {
        ScanInt(&success);
        if (!success) return 0;
        ScanInt(&success);
        if (!success || ScanStr(&text) != 1) return 0;
        ScanInt(&success);
        return success ? 1 : 0;
    }
    if (tag == "[keep my state]") {
        if (ScanStr(&text) != 1) return 0;
        ScanInt(&success);
        return success ? 1 : 0;
    }
    if (tag == "[is stat]") {
        // CLIENT_EA: EquipmentCondition_ParseIsStat @0x01FFBA60 emits
        // [52, target, filter, stat, compact comparison, threshold].  DNF12
        // stores operators such as `=>` as STRING tokens.  The 0828 parser
        // also accepted an older tuple with the threshold directly after the
        // stat; preserve that input shape without inventing a missing opcode.
        std::string target_name;
        std::string stat_name;
        if (ScanStr(&target_name) != 1) return 0;
        const int target_type =
            GetEquipmentTargetTypeFromString(target_name);
        if (target_type == 13) return 0;
        const int target_filter = ScanInt(&success);
        if (!success || ScanStr(&stat_name) != 1) return 0;
        const int stat_type = getChangeStatusType(stat_name);
        if (stat_type == 77) return 0;

        bool next_is_string = false;
        std::string comparison_text;
        int threshold = ScanStrOrInt(
            next_is_string, comparison_text, success, false);
        if (!success) return 0;
        if (!next_is_string) {
            return 1;
        }

        const int comparison_operator =
            GetEquipmentCompactComparisonOperatorFromString(comparison_text);
        if (comparison_operator == 0) return 0;
        threshold = ScanInt(&success);
        if (!success) return 0;
        values.push_back(52);
        values.push_back(target_type);
        values.push_back(target_filter);
        values.push_back(stat_type);
        values.push_back(comparison_operator);
        values.push_back(threshold);
        return 1;
    }
    if (tag == "[equipment upgrade]") {
        while (ScanStr(&text) == 1) {
            if (ScanStr(&text) != 1) {
                return 0;
            }
            ScanInt(&success);
            if (!success) {
                return 0;
            }
            ScanInt(&success);
            if (!success) {
                return 0;
            }
        }
        return 1;
    }
    if (tag == "[remove equip]") {
        // CLIENT_EA: EquipmentCondition_ParseRemoveEquip @0x01FFBC70 reads
        // exactly one numeric token and discards its value before appending
        // client opcode 54.  The official server has no matching remove-equip
        // event evaluator, so consume and validate the grammar without
        // manufacturing an unusable condition program or runtime field.
        ScanInt(&success);
        return success ? 1 : 0;
    }
    if (tag == "[is awakening state]") {
        // CLIENT_EA: EquipmentCondition_ParseIsAwakeningState
        // @0x01FFBCB0 consumes exactly one numeric token through
        // PVF_TryReadNumericAsInt32(..., consumeMismatch=1), discards its
        // value, and appends the parameterless client condition opcode 55.
        // The official server has no matching awakening-state condition
        // evaluator/producer, so validate and consume the exact grammar
        // without inventing a persistent program or packet field.
        ScanInt(&success);
        return success ? 1 : 0;
    }
    if (tag == "[timing]") {
        return ScanStr(&text) == 1 ? 1 : 0;
    }
    return 0;
}

void readCondtion(EquipmentParameterInfo* info,
                  std::string& tag,
                  std::vector<int>& values) {
    (void)ReadLegacyCondition(info, tag, values);
}

// IDA_EA: 0x89A123C
// IDA_NAME: _Z8scanThenSsP22EquipmentParameterInfoi
// DEMANGLED: scanThen(std::string,EquipmentParameterInfo *,int)
int scanThen(std::string filename, EquipmentParameterInfo* info, int unused) {
    return scanThenWithScriptData(filename, info, 0, unused);
}

int scanThenWithScriptData(std::string filename,
                           EquipmentParameterInfo* info,
                           EquipmentParameterScriptData* script_data,
                           int unused) {
    std::vector<std::vector<float> > parsed_actions;
    std::string tag;
    while (ScanType(tag, true) == 1) {
        if (tag == "[/then]") {
            return 1;
        }
        std::vector<float> action;
        if (ReadActionWithScriptData(
                filename, info, script_data, tag, action, unused) != 1) {
            return 0;
        }
        // CLIENT_EA EquipmentParameter_ParseThenBlock @0x0201FCC0 dispatches
        // through EquipmentParameter_ParseActionTag @0x0201C2C0 into the
        // client evaluator.  Strictly consume and validate its operands here;
        // no authoritative server action state machine exists to own a copy.
        if (!action.empty()) {
            parsed_actions.push_back(action);
            if (script_data && IsProvenActionSequence(tag)) {
                script_data->action_sequences.push_back(action);
            }
        }
    }
    return 0;
}

// IDA_EA: 0x89A13E5
// IDA_NAME: _Z10readActionRKSsP22EquipmentParameterInfoRSsRSt6vectorIfSaIfEEi
// DEMANGLED: readAction(std::string const&,EquipmentParameterInfo *,std::string &,std::vector<float,std::allocator<float>> &,int)
namespace {

int ReadActionWithScriptData(const std::string& filename,
                             EquipmentParameterInfo* info,
                             EquipmentParameterScriptData* script_data,
                             std::string& tag,
                             std::vector<float>& values,
                             int unused) {
    (void)filename;
    (void)unused;
    (void)script_data;

    std::string text;
    bool success = false;
    int value = 0;
    float float_value = 0.0f;

    if (tag == "[remove appendage]") {
        // CLIENT_EA: EquipmentParameter_ParseActionTag @0x0201C2C0.
        // The registered action carries exactly one appendage script id.
        value = ScanInt(&success);
        if (!success || value <= 0) return 0;
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[move pos]") {
        const int x = ScanInt(&success);
        if (!success) return 0;
        const int y = ScanInt(&success);
        if (!success) return 0;
        values.push_back(static_cast<float>(x));
        values.push_back(static_cast<float>(y));
        return 1;
    }
    if (tag == "[remain skill cooltime change]") {
        // DNF12 uses the unsigned decimal spelling of a negative int32 in
        // several records (for example 4294967196 == -100).  ScanInt's bool
        // overload retains the target's two's-complement interpretation.
        const int skill = ScanInt(&success);
        if (!success || skill < 0 || ScanStr(&text) != 1 ||
            (text != "%" && text != "+")) {
            return 0;
        }
        const int delta = ScanInt(&success);
        if (!success) return 0;
        values.push_back(static_cast<float>(skill));
        values.push_back(text == "%" ? 1.0f : 0.0f);
        values.push_back(static_cast<float>(delta));
        return 1;
    }
    if (tag == "[specified remain skill cooltime change]") {
        return ParseSpecifiedRemainSkillCooltimeChange(&values);
    }
    if (tag == "[add absolute damage with item stack]") {
        bool target_seen = false;
        bool unit_seen = false;
        bool maximum_seen = false;
        bool parameters_seen = false;
        bool closed = false;
        std::string child;
        while (ScanType(child, true) == 1) {
            if (child == "[/add absolute damage with item stack]") {
                closed = true;
                break;
            }
            if (child == "[target item index]") {
                value = ScanInt(&success);
                if (target_seen || !success || value < 0) return 0;
                values.push_back(static_cast<float>(value));
                target_seen = true;
                continue;
            }
            if (child == "[unit of measure]") {
                value = ScanInt(&success);
                if (unit_seen || !success || value <= 0) return 0;
                values.push_back(static_cast<float>(value));
                unit_seen = true;
                continue;
            }
            if (child == "[maximum coverage levels]") {
                value = ScanInt(&success);
                if (maximum_seen || !success || value <= 0) return 0;
                values.push_back(static_cast<float>(value));
                maximum_seen = true;
                continue;
            }
            if (child == "[add absolute damage parameters]") {
                std::string target;
                std::string unit;
                if (parameters_seen || ScanStr(&target) != 1 ||
                    target != "all" || ScanStr(&unit) != 1 || unit != "%") {
                    return 0;
                }
                value = ScanInt(&success);
                if (!success) return 0;
                values.push_back(static_cast<float>(value));
                parameters_seen = true;
                continue;
            }
            return 0;
        }
        return closed && target_seen && unit_seen && maximum_seen &&
                       parameters_seen
                   ? 1
                   : 0;
    }

    if (tag == "[consume item]") {
        value = ScanInt(&success);
        if (!success) return 0;
        values.push_back(static_cast<float>(value));
        value = ScanInt(&success);
        if (!success) return 0;
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[target]") {
        if (ScanStr(&text) != 1) return 0;
        value = ScanInt(&success);
        if (!success) return 0;
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[duration]" || tag == "[equipment duration]") {
        return scanScriptValue(values);
    }
    if (tag == "[delay]" || tag == "[reduce probability at pvp module]" ||
        tag == "[reduce probability at pvp type module]" ||
        tag == "[reduce probability to human armor at pvp module]" ||
        tag == "[reduce probability to human armor at pvp type module]" ||
        tag == "[reduce duration at pvp module]" ||
        tag == "[reduce duration at pvp type module]" ||
        tag == "[reduce duration to human armor]" ||
        tag == "[reduce duration to human armor at pvp module]" ||
        tag == "[reduce duration to human armor at pvp type module]") {
        value = ScanInt(&success);
        if (!success) return 0;
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[probability]") {
        return ScanFloat(&float_value);
    }
    if (tag == "[skill duration]") {
        if (ScanInt(&value) != 1 || ScanStr(&text) != 1 ||
            ScanInt(&value) != 1) return 0;
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[reduce probability to human armor]" ||
        tag == "[appendage]" || tag == "[appendage unique]" ||
        tag == "[aura]" || tag == "[thorn]" || tag == "[disenchant]") {
        value = ScanInt(&success);
        if (!success) return 0;
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[weakness]") {
        // CLIENT_EA: EquipmentAction_ParseWeakness @0x01FF7BB0.
        // The client action is exactly [opcode=31, level threshold, rate].
        // Both signed int32 operands are required; treating this as a legacy
        // one-word action leaves the second value in the RDAR stream and
        // causes the enclosing [/then] to fail.
        const int level_threshold = ScanInt(&success);
        if (!success) return 0;
        const int hp_reduction_percent = ScanInt(&success);
        if (!success) return 0;
        values.push_back(31.0f);
        values.push_back(static_cast<float>(level_threshold));
        values.push_back(static_cast<float>(hp_reduction_percent));
        return 1;
    }
    if (tag == "[aura active]") {
        if (ScanStr(&text) != 1 || ScanStr(&text) != 1 ||
            ScanFloat(&float_value) != 1 ||
            ScanInt(&value) != 1) return 0;
        values.push_back(float_value);
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[active status]") {
        if (ScanStr(&text) != 1 || ScanInt(&value) != 1) {
            return 0;
        }
        if (text == "blind" || text == "slow" || text == "haste") {
            for (int index = 0; index < 2; ++index) {
                if (ScanFloat(&float_value) != 1) return 0;
                values.push_back(float_value);
            }
            return 1;
        }
        if (text == "burn" || text == "bless" || text == "curse") {
            for (int index = 0; index < 4; ++index) {
                if (ScanFloat(&float_value) != 1) return 0;
                values.push_back(float_value);
            }
            return 1;
        }
        if (text == "stone" || text == "confuse" || text == "weakness" ||
            text == "armor break" || text == "weapon break" ||
            text == "poison" || text == "lightning" || text == "bleeding") {
            if (ScanFloat(&float_value) != 1) return 0;
            values.push_back(float_value);
            return 1;
        }
        // IDA 0x89A13E5 accepts valid status names with no status-specific
        // tail (for example freeze) after consuming the common type/level
        // pair.  Only the status families above consume extra values.
        return 1;
    }
    if (tag == "[apply status in range]") {
        return GetApplyStatusInRange(&values);
    }
    if (tag == "[stat by condition]") {
        return GetStatByCondition(&values);
    }
    if (tag == "[stat]") {
        return GetStat(&values);
    }
    if (tag == "[stat level replace]") {
        if (ScanStr(&text) != 1 || ScanStr(&text) != 1 ||
            ScanInt(&value) != 1) return 0;
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[active status resistance]") {
        // CLIENT_EA: EquipmentAction_ParseActiveStatusResistance
        // @0x02008920.  The formal action program is
        // [opcode 14, property selector, immunity flag, resistance delta].
        // Both operands use the client's signed numeric-as-int32 reader; the
        // second operand is normalized to a boolean by the client.  Keep the
        // program in the existing action parser and do not create a parallel
        // DNF12 field or evaluator on the server.
        if (ScanStr(&text) != 1) return 0;
        const int property_type =
            getActivePropertyTypeToEnumValue(text);
        const int immunity_flag = ScanInt(&success);
        if (!success) return 0;
        const int resistance_delta = ScanInt(&success);
        if (!success) return 0;
        values.push_back(14.0f);
        values.push_back(static_cast<float>(property_type));
        values.push_back(immunity_flag > 0 ? 1.0f : 0.0f);
        values.push_back(static_cast<float>(resistance_delta));
        return 1;
    }
    if (tag == "[element resistance]" || tag == "[add absolute damage]" ||
        tag == "[add absolute defense]") {
        if (ScanStr(&text) != 1 || ScanStr(&text) != 1 ||
            ScanInt(&value) != 1) return 0;
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[add absolute defense percent]") {
        // CLIENT_EA: EquipmentAction_ParseAddAbsoluteDefensePercent
        // @0x01FF8350.  A complete server action always carries opcode,
        // selector, and percentage; accepting an unknown selector would
        // publish a malformed short action into the runtime table.
        if (ScanStr(&text) != 1) return 0;
        float selector = 0.0f;
        if (text == "physical") {
            selector = 0.0f;
        } else if (text == "magical") {
            selector = 1.0f;
        } else if (text == "all") {
            selector = 8.0f;
        } else {
            return 0;
        }
        if (ScanFloat(&float_value) != 1) return 0;
        values.push_back(41.0f);
        values.push_back(selector);
        values.push_back(float_value);
        return 1;
    }
    if (tag == "[buff]" || tag == "[elemental weapon]") {
        if (ScanStr(&text) != 1) return 0;
        return 1;
    }
    if (tag == "[reduction]") {
        if (ScanStr(&text) != 1 || ScanInt(&value) != 1) {
            return 0;
        }
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[knockback]") {
        return ScanInt(&success) != 0 ? 1 : 0;
    }
    if (tag == "[set hp]") {
        return ScanFloat(&float_value);
    }
    if (tag == "[damage rate]") {
        if (ScanStr(&text) != 1 || ScanInt(&value) != 1) return 0;
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[active status duration]" ||
        tag == "[active status buff event type]" ||
        tag == "[then probability]") {
        return ScanFloat(&float_value);
    }
    if (tag == "[passive object]") {
        // CLIENT_EA: EquipmentAction_ParsePassiveObject @0x02008B30.
        // The action is opcode 17, record count, then six numeric floats per
        // record.  Each parallel script string belongs to the formal
        // EquipmentParameterInfo string storage.
        values.push_back(17.0f);
        values.push_back(0.0f);
        std::vector<std::string> script_strings;
        int record_count = 0;
        bool is_type = false;
        while (1) {
            const long double first =
                ScanTypeOrFloat(is_type, text, success, true);
            if (is_type && text == "[/passive object]") {
                values[1] = static_cast<float>(record_count);
                if (info) {
                    info->strings_1f4.insert(info->strings_1f4.end(),
                                             script_strings.begin(),
                                             script_strings.end());
                }
                return 1;
            }
            if (is_type || !success) {
                return 0;
            }
            values.push_back(static_cast<float>(first));
            for (int index = 0; index < 5; ++index) {
                if (ScanFloat(&float_value) != 1) return 0;
                values.push_back(float_value);
            }
            if (ScanStr(&text) != 1) return 0;
            script_strings.push_back(text);
            ++record_count;
        }
    }
    if (tag == "[summon monster]" || tag == "[summon apc]") {
        for (int index = 0; index < 3; ++index) {
            if (ScanInt(&value) != 1) return 0;
            values.push_back(static_cast<float>(value));
        }
        return 1;
    }
    if (tag == "[event summon monster]") {
        for (int index = 0; index < 4; ++index) {
            if (ScanInt(&value) != 1) return 0;
            values.push_back(static_cast<float>(value));
        }
        return 1;
    }
    if (tag == "[restore]") {
        if (ScanStr(&text) != 1 || ScanStr(&text) != 1 ||
            ScanInt(&value) != 1) return 0;
        values.push_back(static_cast<float>(value));
        if (ScanInt(&value) != 1) return 0;
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[skill]") {
        if (ScanStr(&text) != 1 || ScanInt(&value) != 1) return 0;
        values.push_back(static_cast<float>(value));
        if (ScanInt(&value) != 1) return 0;
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[perform skill]") {
        if (ScanStr(&text) != 1) return 0;
        for (int index = 0; index < 3; ++index) {
            if (ScanInt(&value) != 1) return 0;
            values.push_back(static_cast<float>(value));
        }
        return 1;
    }
    if (tag == "[end skill]") {
        if (ScanStr(&text) != 1 || ScanInt(&value) != 1) return 0;
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[decrease critical damage]") {
        // CLIENT_EA: EquipmentAction_ParseDecreaseCriticalDamage
        // @0x01FF92A0; tag registration @0x0201D6FD and dispatch
        // @0x0201E1CE produce opcode 59.  The client executor is registered
        // at 0x008C6F98 and implemented at 0x008BD9A0.  All six registered
        // DNF12 equipment actions use the percent selector; keep this
        // conditional action in the action grammar and never fold it into
        // the unconditional EquipmentParameterInfo::value_20c/value_210.
        if (ScanStr(&text) != 1 || text != "%" ||
            ScanFloat(&float_value) != 1) {
            return 0;
        }
        values.push_back(59.0f);
        values.push_back(1.0f);
        values.push_back(float_value);
        return 1;
    }
    if (tag == "[increase damage]" || tag == "[increase critical damage]") {
        if (ScanStr(&text) != 1 || ScanInt(&value) != 1) return 0;
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[skill levelup]") {
        return GetSkillLevelUp(&values) ? 1 : 0;
    }
    if (tag == "[skill data up]") {
        if (!info) return 0;
        std::vector<std::vector<EquipmentSkillDataUp> >* data =
            &info->skill_data_up_1e8;
        data->resize(data->size() + 1);
        importSkillDataUp(data->back());
        values.push_back(static_cast<float>(data->size() - 1));
        return 1;
    }
    if (tag == "[speech on]") {
        if (ScanInt(&value) != 1 || ScanInt(&value) != 1 ||
            ScanStr(&text) != 1) return 0;
        if (info) {
            info->strings_1f4.push_back(text);
        }
        if (ScanType(text, true) != 1 || text != "[/speech on]") return 0;
        return 1;
    }
    if (tag == "[replace avatar ani]") {
        if (!info) return 0;
        std::vector<std::pair<int, int> >* animations =
            &info->conditional_values_468;
        bool is_type = false;
        while (ScanTypeOrStr(is_type, text, true) == 1) {
            if (is_type) {
                return text == "[/replace avatar ani]" ? 1 : 0;
            }
            if (ScanInt(&value) != 1) return 0;
            animations->push_back(
                std::make_pair(GetEquipmentTypeStringToEnum(text), value));
        }
        return 0;
    }
    if (tag == "[skill super armor]" || tag == "[skill unbreakable]") {
        if (ScanStr(&text) != 1 || ScanFloat(&float_value) != 1) {
            return 0;
        }
        values.push_back(float_value);
        return 1;
    }
    if (tag == "[stat change by stat]") {
        if (ScanStr(&text) != 1 || ScanInt(&value) != 1 ||
            ScanStr(&text) != 1 || ScanInt(&value) != 1 ||
            ScanStr(&text) != 1 || ScanStr(&text) != 1 ||
            ScanInt(&value) != 1 || ScanInt(&value) != 1) {
            return 0;
        }
        return 1;
    }
    if (tag == "[add stat at once]") {
        if (ScanStr(&text) != 1 || ScanStr(&text) != 1 ||
            ScanInt(&value) != 1) return 0;
        values.push_back(static_cast<float>(value));
        return 1;
    }
    if (tag == "[add skill summon]") {
        for (int index = 0; index < 3; ++index) {
            if (ScanInt(&value) != 1) return 0;
            values.push_back(static_cast<float>(value));
        }
        return ScanType(text, true);
    }
    if (tag == "[swap stat]") {
        if (ScanStr(&text) != 1 || ScanStr(&text) != 1 ||
            ScanInt(&value) != 1 || ScanStr(&text) != 1 ||
            ScanFloat(&float_value) != 1) return 0;
        values.push_back(static_cast<float>(value));
        values.push_back(float_value);
        return 1;
    }
    if (tag == "[skill cooltime reset]") {
        if (ScanFloat(&float_value) != 1 || ScanStr(&text) != 1 ||
            ScanFloat(&float_value) != 1) return 0;
        values.push_back(float_value);
        return 1;
    }

    return 0;
}

}  // namespace

int readAction(const std::string& filename,
               EquipmentParameterInfo* info,
               std::string& tag,
               std::vector<float>& values,
               int unused) {
    return ReadActionWithScriptData(
        filename, info, 0, tag, values, unused);
}
