#include "common/types/compiler_symbol.h"
#include "old_game/progression/career/disjoint_abi.h"

#include "common/config.h"
#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/common/strict_rdar_reader.h"
#include "common/manager/global_tools.h"

#include <stdio.h>
#include <stdint.h>
#include <set>
#include <string>
#include <vector>

// IDA_EA: 0x89BAB64
// IDA_NAME: _Z17createLotteryInfoP11LotteryInfoPSt6vectorIiSaIiEE
// DEMANGLED: createLotteryInfo(LotteryInfo *,std::vector<int,std::allocator<int>> *)
extern bool createLotteryInfo(LotteryInfo* info, std::vector<int>* values)
    __asm__(DNF_COMPILER_SYMBOL("_Z17createLotteryInfoP11LotteryInfoPSt6vectorIiSaIiEE"));

namespace {

const int kDisjointCubeIndexValueCount = 10;
const int kDisjointLegacyValueCount = 13;
const int kDisjointAdditionalRarityCount =
    oldsrv::config::kEquipmentRarityCount;

int RejectDisjointScript(const char* filename,
                         const std::string& tag,
                         const char* reason) {
    std::fprintf(stderr,
                 "[PVF][Disjoint] import rejected file=%s tag=%s reason=%s "
                 "line=%d token-kind=%d token=%s\n",
                 filename ? filename : "<null>",
                 tag.empty() ? "<none>" : tag.c_str(),
                 reason ? reason : "invalid-script",
                 g_dnfLex.getLastLineNo(),
                 static_cast<int>(g_dnfLex.getLastToken()),
                 g_dnfLex.getLastTokenDataAsString().c_str());
    std::fflush(stderr);
    return 0;
}

bool IsExpectedClosingTag(const strict_rdar::Token& token,
                          const std::string& opening_tag) {
    return token.type == DNF_TOK_TYPE &&
           token.text == "[/" + opening_tag.substr(1);
}

}  // namespace

// IDA_EA: 0x88E4D88
// IDA_NAME: _Z20importDisjointScriptP14DisjointScriptPKc
// DEMANGLED: importDisjointScript(DisjointScript *,char const*)
int importDisjointScript(DisjointScript* script, const char* filename) {
    if (!script || !filename || !loadRDARScriptFile("", filename)) {
        return 0;
    }
    script->clear();
    std::set<int> cube_elements;
    std::set<int> legacy_indexes;
    std::set<int> avatar_jobs;
    bool saw_skill_info = false;
    bool saw_skill_prob = false;
    bool saw_cube_creation = false;
    bool saw_additional_result = false;
    bool saw_additional_result_const = false;
    bool saw_avatar_disjoint = false;
    bool saw_avatar_parts = false;

    while (true) {
        const strict_rdar::Token token = strict_rdar::ReadToken();
        if (token.type == DNF_TOK_EOF) {
            break;
        }
        if (token.type != DNF_TOK_TYPE ||
            (token.text.size() > 2u && token.text[1] == '/')) {
            return RejectDisjointScript(filename, token.text,
                                        "expected-top-level-tag");
        }
        const std::string& tag = token.text;
        if (tag == "[cube index]") {
            std::string element_name;
            if (!strict_rdar::ReadString(&element_name)) {
                return RejectDisjointScript(filename, tag,
                                            "missing-element-name");
            }
            const int element = getElement(element_name.c_str());
            if (element < 0 || element >= 5 ||
                !cube_elements.insert(element).second) {
                return RejectDisjointScript(filename, element_name,
                                            "invalid-or-duplicate-element");
            }
            script->cube_indexes[element].clear();
            while (true) {
                const strict_rdar::Token value = strict_rdar::ReadToken();
                if (value.type == DNF_TOK_TYPE) {
                    if (value.text != "[/cube index]") {
                        return RejectDisjointScript(filename, value.text,
                                                    "invalid-cube-index-close");
                    }
                    break;
                }
                if (!strict_rdar::IsInteger(value)) {
                    return RejectDisjointScript(filename, tag,
                                                "cube-index-needs-integer");
                }
                script->cube_indexes[element].push_back(value.integer_value);
            }
            if (script->cube_indexes[element].size() !=
                static_cast<std::size_t>(kDisjointCubeIndexValueCount)) {
                return RejectDisjointScript(filename, tag,
                                            "cube-index-value-count");
            }
        } else if (tag == "[legacy info]") {
            int legacy_index = 0;
            if (!strict_rdar::ReadInteger(&legacy_index) || legacy_index < 1 ||
                legacy_index > 5 ||
                !legacy_indexes.insert(legacy_index).second) {
                return RejectDisjointScript(filename, tag,
                                            "invalid-or-duplicate-legacy-index");
            }
            std::vector<int> lottery_values;
            while (true) {
                const strict_rdar::Token value = strict_rdar::ReadToken();
                if (value.type == DNF_TOK_TYPE) {
                    if (value.text != "[/legacy info]") {
                        return RejectDisjointScript(filename, value.text,
                                                    "invalid-legacy-close");
                    }
                    break;
                }
                if (!strict_rdar::IsInteger(value)) {
                    return RejectDisjointScript(filename, tag,
                                                "legacy-info-needs-integer");
                }
                lottery_values.push_back(value.integer_value);
            }
            if (lottery_values.size() !=
                static_cast<std::size_t>(kDisjointLegacyValueCount)) {
                return RejectDisjointScript(filename, tag,
                                            "legacy-info-value-count");
            }
            // The official server ABI has four consumed legacy tables. Both
            // 0828 and the target register row 5; consume it strictly but do
            // not invent a fifth server consumer.
            // createLotteryInfo returns true only when it encounters a
            // dangling value; a complete first-value + pair list returns
            // false in the official helper.
            if (legacy_index <= 4 &&
                createLotteryInfo(&script->legacy_infos[legacy_index - 1],
                                  &lottery_values)) {
                return RejectDisjointScript(filename, tag,
                                            "legacy-lottery-invalid");
            }
        } else if (tag == "[skill info]") {
            if (saw_skill_info ||
                !strict_rdar::ReadInteger(&script->skill_info_count) ||
                script->skill_info_count < 0) {
                return RejectDisjointScript(filename, tag,
                                            "invalid-skill-info-header");
            }
            saw_skill_info = true;
            script->skill_infos.clear();
            while (true) {
                const strict_rdar::Token job = strict_rdar::ReadToken();
                if (job.type == DNF_TOK_TYPE &&
                    job.text == "[/skill info]") {
                    break;
                }
                if (job.type != DNF_TOK_STRING) {
                    return RejectDisjointScript(filename, job.text,
                                                "invalid-skill-job");
                }
                DisjointSkillScript skill;
                skill.character_job = getCharacterJob(job.text.c_str());
                std::string element_name;
                if (skill.character_job < 0 ||
                    skill.character_job >= oldsrv::config::kCharacterJobCount ||
                    !strict_rdar::ReadInteger(&skill.skill_index) ||
                    !strict_rdar::ReadInteger(&skill.skill_level) ||
                    !strict_rdar::ReadString(&element_name)) {
                    return RejectDisjointScript(filename, job.text,
                                                "invalid-skill-row");
                }
                skill.element = getElement(element_name.c_str());
                if (skill.element < 0 || skill.element >= 5) {
                    return RejectDisjointScript(filename, element_name,
                                                "invalid-skill-element");
                }
                script->skill_infos.push_back(skill);
            }
        } else if (tag == "[skill prob]") {
            if (saw_skill_prob ||
                !strict_rdar::ReadNumber(&script->skill_prob[0]) ||
                !strict_rdar::ReadNumber(&script->skill_prob[1])) {
                return RejectDisjointScript(filename, tag,
                                            "invalid-skill-probability");
            }
            saw_skill_prob = true;
        } else if (tag == "[cube creation const]") {
            if (saw_cube_creation ||
                !strict_rdar::ReadInteger(&script->cube_creation_const) ||
                script->cube_creation_const <= 0) {
                return RejectDisjointScript(filename, tag,
                                            "invalid-cube-creation-base");
            }
            saw_cube_creation = true;
            for (int rarity = oldsrv::config::kEquipmentRarityFirst;
                 rarity < oldsrv::config::kEquipmentRarityCount; ++rarity) {
                if (!strict_rdar::ReadNumber(
                        &script->cube_creation_rates[rarity])) {
                    return RejectDisjointScript(filename, tag,
                                                "missing-rarity-multiplier");
                }
            }
        } else if (tag == "[additional result]") {
            if (saw_additional_result) {
                return RejectDisjointScript(filename, tag,
                                            "duplicate-additional-result");
            }
            saw_additional_result = true;
            for (int rarity = 0; rarity < kDisjointAdditionalRarityCount;
                 ++rarity) {
                if (!strict_rdar::ReadInteger(
                        &script->additional_results[rarity].count) ||
                    script->additional_results[rarity].count < 0) {
                    return RejectDisjointScript(filename, tag,
                                                "invalid-additional-count");
                }
                script->additional_results[rarity].items.clear();
                script->additional_results[rarity].items.reserve(
                    script->additional_results[rarity].count);
                for (int index = 0;
                     script->additional_results[rarity].count > index; ++index) {
                    int value = 0;
                    if (!strict_rdar::ReadInteger(&value) || value <= 0) {
                        return RejectDisjointScript(filename, tag,
                                                    "invalid-additional-item");
                    }
                    script->additional_results[rarity].items.push_back(value);
                }
            }
        } else if (tag == "[additional result const]") {
            if (saw_additional_result_const) {
                return RejectDisjointScript(filename, tag,
                                            "duplicate-additional-const");
            }
            saw_additional_result_const = true;
            for (int rarity = 0; rarity < kDisjointAdditionalRarityCount;
                 ++rarity) {
                if (!strict_rdar::ReadNumber(
                        &script->additional_result_grade_a[rarity])) {
                    return RejectDisjointScript(filename, tag,
                                                "invalid-additional-const");
                }
                if (script->additional_result_grade_a[rarity] == 0.0f) {
                    script->additional_result_grade_b[rarity] = 0.0f;
                    script->additional_result_const[3 * rarity] = 0;
                    script->additional_result_const[3 * rarity + 1] = 0;
                } else {
                    if (!strict_rdar::ReadNumber(
                            &script->additional_result_grade_b[rarity]) ||
                        !strict_rdar::ReadInteger(
                            &script->additional_result_const[3 * rarity]) ||
                        !strict_rdar::ReadInteger(
                            &script->additional_result_const[3 * rarity + 1])) {
                        return RejectDisjointScript(filename, tag,
                                                    "truncated-additional-const");
                    }
                }
            }
        } else if (tag == "[avatar disjoint info]") {
            if (saw_avatar_disjoint) {
                return RejectDisjointScript(filename, tag,
                                            "duplicate-avatar-disjoint");
            }
            saw_avatar_disjoint = true;
            while (true) {
                const strict_rdar::Token job = strict_rdar::ReadToken();
                if (job.type == DNF_TOK_TYPE &&
                    job.text == "[/avatar disjoint info]") {
                    break;
                }
                const int character_job =
                    job.type == DNF_TOK_TYPE
                        ? getCharacterJob(job.text.c_str())
                        : -1;
                if (character_job < 0 ||
                    character_job >= oldsrv::config::kCharacterJobCount ||
                    !avatar_jobs.insert(character_job).second) {
                    return RejectDisjointScript(filename, job.text,
                                                "invalid-or-duplicate-avatar-job");
                }
                for (int grade = 1; grade <= 3; ++grade) {
                    for (int element = 0; element <= 4; ++element) {
                        if (!strict_rdar::ReadInteger(
                                &script->avatar_disjoint_info
                                    [character_job][grade][element])) {
                            return RejectDisjointScript(filename, job.text,
                                                        "truncated-avatar-job-row");
                        }
                    }
                }
                if (!IsExpectedClosingTag(strict_rdar::ReadToken(), job.text)) {
                    return RejectDisjointScript(filename, job.text,
                                                "avatar-job-close-mismatch");
                }
            }
        } else if (tag == "[avatar disjoint for parts info]") {
            if (saw_avatar_parts) {
                return RejectDisjointScript(filename, tag,
                                            "duplicate-avatar-parts");
            }
            saw_avatar_parts = true;
            for (int grade = 1; grade <= 3; ++grade) {
                for (int part = 0;
                     part < oldsrv::config::kAvatarEquipmentTypeCount; ++part) {
                    if (!strict_rdar::ReadInteger(
                            &script->avatar_parts_disjoint_info[grade][part])) {
                        return RejectDisjointScript(filename, tag,
                                                    "truncated-avatar-parts");
                    }
                }
            }
            if (!strict_rdar::ReadType("[/avatar disjoint for parts info]")) {
                return RejectDisjointScript(filename, tag,
                                            "avatar-parts-close-mismatch");
            }
        } else {
            return RejectDisjointScript(filename, tag, "unknown-top-level-tag");
        }
    }

    if (cube_elements.size() != 5u || legacy_indexes.size() != 5u ||
        avatar_jobs.size() !=
            static_cast<std::size_t>(oldsrv::config::kCharacterJobCount) ||
        !saw_skill_info || !saw_skill_prob || !saw_cube_creation ||
        !saw_additional_result || !saw_additional_result_const ||
        !saw_avatar_disjoint || !saw_avatar_parts) {
        return RejectDisjointScript(filename, "<eof>",
                                    "missing-required-section");
    }
    return 1;
}
