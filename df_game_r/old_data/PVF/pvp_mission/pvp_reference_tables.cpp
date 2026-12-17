#include "old_data/PVF/pvp_mission/pvp_reference_tables.h"

#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "common/manager/global_tools.h"
#include "old_game/pvp/battlefield/pvp_reference_public_abi.h"

#include <cstdio>
#include <set>
#include <string>

namespace {

const int kPvpReferenceArchiveOpenFailure = 6166;
const int kPvpReferenceSchemaFailure = 6175;

bool LastPvpReferenceTokenIs(const char* expected) {
    return g_dnfLex.getLastToken() == DNF_TOK_TYPE &&
           g_dnfLex.getLastTokenDataAsString() == expected;
}

bool ScanPvpReferenceType(const char* expected) {
    std::string tag;
    return ScanType(tag, true) == 1 && tag == expected;
}

bool ScanPvpReferenceInt(int* output) {
    bool success = false;
    const int value = ScanInt(&success);
    if (!success || output == 0) {
        return false;
    }
    *output = value;
    return true;
}

int PvpReferenceSchemaError(const char* expected) {
    const std::string actual = g_dnfLex.getLastTokenDataAsString();
    std::printf("[PVF] pvp_ref schema invalid: expected %s, got %s\n",
                expected ? expected : "valid DNF12 value",
                actual.empty() ? "<eof>" : actual.c_str());
    return kPvpReferenceSchemaFailure;
}

}  // namespace

// IDA_EA: 0x837F544
// IDA_NAME: _ZN17stSpPerLevelTableC2Ev
// DEMANGLED: stSpPerLevelTable::stSpPerLevelTable(void)
stSpPerLevelTable::stSpPerLevelTable() {}

// IDA_EA: 0x837F558
// IDA_NAME: _ZN17stSpPerLevelTableD2Ev
// DEMANGLED: stSpPerLevelTable::~stSpPerLevelTable()
stSpPerLevelTable::~stSpPerLevelTable() {}

// IDA_EA: 0x890857B
// IDA_NAME: _Z23importPvPReferenceTablePKcR15stPvpRefTable_t
// DEMANGLED: importPvPReferenceTable(char const*,stPvpRefTable_t &)
int importPvPReferenceTable(const char* filename, stPvpRefTable_t& table) {
    if (loadRDARScriptFile("", filename) != 1) {
        return kPvpReferenceArchiveOpenFailure;
    }

    int configured_max_grade = 0;
    if (!ScanPvpReferenceType("[pvp experience max grade]") ||
        !ScanPvpReferenceInt(&configured_max_grade) ||
        configured_max_grade <= 0 || configured_max_grade > 127) {
        return PvpReferenceSchemaError("[pvp experience max grade] integer");
    }
    table.max_grade_plus_one = configured_max_grade + 1;
    table.grade_exp_table.assign(
        table.max_grade_plus_one,
        stPvpRefTable_t::stPvPGradeExp_t());

    if (!ScanPvpReferenceType("[pvp experience]")) {
        return PvpReferenceSchemaError("[pvp experience]");
    }
    std::set<int> experience_grades;
    while (1) {
        bool success = false;
        const int grade = ScanInt(&success);
        if (!success) {
            break;
        }
        int experience = 0;
        if (!ScanPvpReferenceInt(&experience) || grade <= 0 ||
            grade >= table.max_grade_plus_one || experience <= 0 ||
            !experience_grades.insert(grade).second) {
            return PvpReferenceSchemaError(
                "unique pvp experience grade/experience pair");
        }
        table.grade_exp_table[grade] =
            stPvpRefTable_t::stPvPGradeExp_t(
                grade, static_cast<unsigned int>(experience));
    }
    if (!LastPvpReferenceTokenIs("[/pvp experience]") ||
        experience_grades.size() !=
            static_cast<size_t>(configured_max_grade)) {
        return PvpReferenceSchemaError("[/pvp experience]");
    }

    if (!ScanPvpReferenceType("[pvp grade point]")) {
        return PvpReferenceSchemaError("[pvp grade point]");
    }
    std::set<int> grade_point_grades;
    while (1) {
        bool success = false;
        const int grade = ScanInt(&success);
        if (!success) {
            break;
        }
        stPvpRefTable_t::PvPGradePointRule rule;
        rule.grade = grade;
        if (!ScanPvpReferenceInt(&rule.point_gain_basis) ||
            !ScanPvpReferenceInt(&rule.point_loss_adjustment) ||
            grade < 0 || grade >= configured_max_grade ||
            rule.point_gain_basis <= 0 ||
            !grade_point_grades.insert(grade).second) {
            return PvpReferenceSchemaError(
                "unique pvp grade point triple");
        }
        table.grade_point_rules.push_back(rule);
    }
    if (!LastPvpReferenceTokenIs("[/pvp grade point]") ||
        grade_point_grades.size() !=
            static_cast<size_t>(configured_max_grade)) {
        return PvpReferenceSchemaError("[/pvp grade point]");
    }

    if (!ScanPvpReferenceType("[last season pvp reward]") ||
        !ScanPvpReferenceType("[reward enable]")) {
        return PvpReferenceSchemaError(
            "[last season pvp reward]/[reward enable]");
    }
    table.last_season_reward_enabled = 1;
    if (!ScanPvpReferenceType("[reward npc index]") ||
        !ScanPvpReferenceInt(&table.last_season_reward_npc_index) ||
        table.last_season_reward_npc_index <= 0) {
        return PvpReferenceSchemaError("[reward npc index] integer");
    }
    std::set<int> season_reward_grades;
    while (1) {
        std::string tag;
        if (ScanType(tag, true) != 1) {
            return PvpReferenceSchemaError(
                "[pvp grade] or [/last season pvp reward]");
        }
        if (tag == "[/last season pvp reward]") {
            break;
        }
        if (tag != "[pvp grade]") {
            return PvpReferenceSchemaError("[pvp grade]");
        }
        stPvpRefTable_t::LastSeasonPvpReward reward;
        int item_id = 0;
        if (!ScanPvpReferenceInt(&reward.grade) ||
            !ScanPvpReferenceInt(&reward.reward_tier) ||
            !ScanPvpReferenceType("[item]") ||
            !ScanPvpReferenceInt(&item_id) ||
            !ScanPvpReferenceInt(&reward.item_count) ||
            !ScanPvpReferenceType("[/item]") ||
            !ScanPvpReferenceType("[/pvp grade]") ||
            reward.grade < 0 || reward.reward_tier < 0 || item_id <= 0 ||
            reward.item_count <= 0 ||
            !season_reward_grades.insert(reward.grade).second) {
            return PvpReferenceSchemaError(
                "complete unique last-season pvp grade reward");
        }
        reward.item_id = static_cast<uint32_t>(item_id);
        table.last_season_rewards.push_back(reward);
    }
    if (table.last_season_rewards.empty()) {
        return PvpReferenceSchemaError("last-season pvp reward rows");
    }

    if (!ScanPvpReferenceType("[pvp experience loss]") ||
        !ScanPvpReferenceInt(&table.pvp_exp_loss_grade) ||
        !ScanPvpReferenceInt(&table.pvp_exp_loss_exp) ||
        table.pvp_exp_loss_grade < 0 || table.pvp_exp_loss_exp < 0) {
        return PvpReferenceSchemaError("[pvp experience loss] pair");
    }
    if (!ScanPvpReferenceType("[pvp rank rate grade]") ||
        !ScanPvpReferenceInt(&table.pvp_rank_rate_grade) ||
        table.pvp_rank_rate_grade < 0) {
        return PvpReferenceSchemaError("[pvp rank rate grade] integer");
    }
    if (!ScanPvpReferenceType("[pvp rank total cnt]") ||
        !ScanPvpReferenceInt(&table.pvp_rank_total_count) ||
        table.pvp_rank_total_count <= 0) {
        return PvpReferenceSchemaError("[pvp rank total cnt] integer");
    }

    if (!ScanPvpReferenceType("[pvp rank rate]")) {
        return PvpReferenceSchemaError("[pvp rank rate]");
    }
    while (1) {
        bool success = false;
        const int rate = ScanInt(&success);
        if (!success) {
            break;
        }
        if (rate <= 0) {
            return PvpReferenceSchemaError("positive pvp rank rate");
        }
        table.pvp_rank_rate.push_back(rate);
    }
    if (!LastPvpReferenceTokenIs("[/pvp rank rate]") ||
        table.pvp_rank_rate.empty()) {
        return PvpReferenceSchemaError("[/pvp rank rate]");
    }

    int normal_battle_time = 0;
    int relay_battle_time = 0;
    int tournament_normal_battle_time = 0;
    int tournament_relay_battle_time = 0;
    if (!ScanPvpReferenceType("[pvp normal battle time]") ||
        !ScanPvpReferenceInt(&normal_battle_time) ||
        normal_battle_time <= 0 ||
        !ScanPvpReferenceType("[pvp relay battle time]") ||
        !ScanPvpReferenceInt(&relay_battle_time) || relay_battle_time <= 0 ||
        !ScanPvpReferenceType("[pvp normal battle time for tournament]") ||
        !ScanPvpReferenceInt(&tournament_normal_battle_time) ||
        tournament_normal_battle_time <= 0 ||
        !ScanPvpReferenceType("[pvp relay battle time for tournament]") ||
        !ScanPvpReferenceInt(&tournament_relay_battle_time) ||
        tournament_relay_battle_time <= 0) {
        return PvpReferenceSchemaError("DNF12 pvp battle-time fields");
    }

    if (!ScanPvpReferenceType("[pvp direct wait]") ||
        !ScanPvpReferenceInt(&table.pvp_direct_wait_seconds) ||
        table.pvp_direct_wait_seconds < 0 ||
        !ScanPvpReferenceType("[pvp timeout]") ||
        !ScanPvpReferenceInt(&table.pvp_timeout_seconds) ||
        table.pvp_timeout_seconds < 0 ||
        !ScanPvpReferenceType("[pvp rematch]") ||
        !ScanPvpReferenceInt(&table.pvp_rematch_count) ||
        table.pvp_rematch_count < 0) {
        return PvpReferenceSchemaError("pvp wait/timeout/rematch fields");
    }

    int reward_item_id = 0;
    if (!ScanPvpReferenceType("[pvp reward item index]") ||
        !ScanPvpReferenceInt(&reward_item_id) || reward_item_id <= 0 ||
        !ScanPvpReferenceType("[pvp reward item count]") ||
        !ScanPvpReferenceInt(&table.pvp_reward_item_count) ||
        table.pvp_reward_item_count <= 0 ||
        !ScanPvpReferenceType("[pvp reward item limit per day]") ||
        !ScanPvpReferenceInt(&table.pvp_reward_item_limit_per_day) ||
        table.pvp_reward_item_limit_per_day <= 0) {
        return PvpReferenceSchemaError("pvp reward item fields");
    }
    table.pvp_reward_item_id = static_cast<uint32_t>(reward_item_id);

    if (!ScanPvpReferenceType("[pvp record order]")) {
        return PvpReferenceSchemaError("[pvp record order]");
    }
    std::string job_name;
    while (ScanStr(&job_name) == 1) {
        table.pvp_record_order_jobs.push_back(
            ::getCharacterJobToEnumValue(job_name));
    }
    if (!LastPvpReferenceTokenIs("[/pvp record order]") ||
        table.pvp_record_order_jobs.empty()) {
        return PvpReferenceSchemaError("[/pvp record order]");
    }

    if (!ScanPvpReferenceType("[pvp match exp set]")) {
        return PvpReferenceSchemaError("[pvp match exp set]");
    }
    for (int rule = 0; rule < stPvpRefTable_t::kMatchRuleCount; ++rule) {
        for (int result = 0; result < stPvpRefTable_t::kMatchResultCount;
             ++result) {
            if (!ScanPvpReferenceInt(
                    &table.match_exp_rules[rule]
                         .result_exp_percent[result])) {
                return PvpReferenceSchemaError(
                    "six pvp match experience percentages");
            }
        }
    }
    if (!ScanPvpReferenceType("[/pvp match exp set]")) {
        return PvpReferenceSchemaError("[/pvp match exp set]");
    }

    if (!ScanPvpReferenceType("[pvp manual match etc set]")) {
        return PvpReferenceSchemaError("[pvp manual match etc set]");
    }
    for (int rule = 0; rule < stPvpRefTable_t::kManualMatchRuleCount;
         ++rule) {
        stPvpRefTable_t::ManualMatchRule& manual =
            table.manual_match_rules[rule];
        if (!ScanPvpReferenceInt(&manual.minimum_level) ||
            !ScanPvpReferenceInt(&manual.grade_limit) ||
            !ScanPvpReferenceInt(&manual.enabled) ||
            manual.minimum_level <= 0 || manual.grade_limit < -1 ||
            (manual.enabled != 0 && manual.enabled != 1)) {
            return PvpReferenceSchemaError(
                "two manual-match level/grade/enabled rows");
        }
    }
    if (!ScanPvpReferenceType("[/pvp manual match etc set]")) {
        return PvpReferenceSchemaError("[/pvp manual match etc set]");
    }

    if (!ScanPvpReferenceType("[pvp warmup reward]")) {
        return PvpReferenceSchemaError("[pvp warmup reward]");
    }
    std::set<int> warmup_rank_points;
    while (1) {
        std::string tag;
        if (ScanType(tag, true) != 1) {
            return PvpReferenceSchemaError("[rp] or [/pvp warmup reward]");
        }
        if (tag == "[/pvp warmup reward]") {
            break;
        }
        if (tag != "[rp]") {
            return PvpReferenceSchemaError("[rp]");
        }
        stPvpRefTable_t::WarmupRankPointReward reward;
        int item_id = 0;
        if (!ScanPvpReferenceInt(&reward.required_rank_point) ||
            !ScanPvpReferenceType("[item index]") ||
            !ScanPvpReferenceInt(&item_id) ||
            !ScanPvpReferenceType("[/rp]") ||
            reward.required_rank_point <= 0 || item_id <= 0 ||
            !warmup_rank_points.insert(reward.required_rank_point).second) {
            return PvpReferenceSchemaError("unique warmup RP/item reward");
        }
        reward.item_id = static_cast<uint32_t>(item_id);
        table.warmup_rank_point_rewards.push_back(reward);
    }
    if (table.warmup_rank_point_rewards.empty()) {
        return PvpReferenceSchemaError("warmup RP reward rows");
    }

    if (!ScanPvpReferenceType("[reward item by warm up step]")) {
        return PvpReferenceSchemaError("[reward item by warm up step]");
    }
    std::set<int> warmup_steps;
    while (1) {
        bool success = false;
        const int step = ScanInt(&success);
        if (!success) {
            break;
        }
        stPvpRefTable_t::WarmupStepReward reward;
        int item_id = 0;
        reward.step = step;
        if (!ScanPvpReferenceInt(&item_id) ||
            !ScanPvpReferenceInt(&reward.item_count) || step <= 0 ||
            item_id <= 0 || reward.item_count <= 0 ||
            !warmup_steps.insert(step).second) {
            return PvpReferenceSchemaError(
                "unique warmup step/item/count triple");
        }
        reward.item_id = static_cast<uint32_t>(item_id);
        table.warmup_step_rewards.push_back(reward);
    }
    if (!LastPvpReferenceTokenIs("[/reward item by warm up step]") ||
        table.warmup_step_rewards.empty()) {
        return PvpReferenceSchemaError("[/reward item by warm up step]");
    }

    std::string trailing_tag;
    if (ScanType(trailing_tag, true) == 1 ||
        g_dnfLex.getLastToken() != DNF_TOK_EOF) {
        return PvpReferenceSchemaError("physical EOF");
    }

    // Commit shared battle timers only after the full script validates.
    PVP_NORMAL_BATTLE_TIME[0] = normal_battle_time;
    PVP_RELAY_BATTLE_TIME = relay_battle_time;
    dword_93F4EE4 = tournament_normal_battle_time;
    dword_93F4EF4 = tournament_relay_battle_time;
    return 0;
}

// IDA_EA: 0x8910505
// IDA_NAME: _Z30importSpPerLevelReferenceTablePKcR17stSpPerLevelTable
// DEMANGLED: importSpPerLevelReferenceTable(char const*,stSpPerLevelTable &)
int importSpPerLevelReferenceTable(const char* filename,
                                   stSpPerLevelTable& table) {
    bool success = false;
    std::string tag;
    if (loadRDARScriptFile("", filename) != 1) {
        return 10568;
    }

    while (ScanType(tag, true) == 1) {
        if (tag == "[sp table]") {
            table.values.reserve(200);
            table.values.push_back(0);
            while (1) {
                ScanInt(&success);
                if (!success) {
                    break;
                }
                const unsigned int value =
                    static_cast<unsigned int>(ScanInt(&success));
                if (!success) {
                    break;
                }
                table.values.push_back(value);
            }
        }
    }
    return 0;
}
