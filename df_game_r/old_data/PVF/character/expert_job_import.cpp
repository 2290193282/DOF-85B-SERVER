#include "common/types/compiler_symbol.h"
#include "old_data/PVF/character/expert_job_script_list.h"

#include <cstdio>
#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "old_data/PVF/common/rdar_script.h"
#include "old_data/PVF/character/expert_job_helpers.h"
#include "old_data/PVF/character/expert_job_modern_rules.h"

// A-owned 99_misc_global values consumed by the original [potion info] tag.
// Their definitions remain outside B; see type_requests_B.md.
extern int g_alchemistInfo;
extern int g_alchemistInfo_0;

extern char g_expertJobScriptBaseDirectory[0x100];

namespace expert_job_script {
namespace {
typedef std::map<const STExpertJobScript*, ModernRules> ModernRuleStore;
ModernRuleStore& ModernStore() {
    // Script owners may be destroyed by another translation unit's static
    // teardown. Keep the tiny index alive until process exit; each script's
    // payload is still explicitly freed by Clear()/the script destructor.
    static ModernRuleStore* const store = new ModernRuleStore;
    return *store;
}
}
ModernRules& MutableModernRules(STExpertJobScript* script) {
    return ModernStore()[script];
}
const ModernRules* FindModernRules(const STExpertJobScript* script) {
    ModernRuleStore::const_iterator found = ModernStore().find(script);
    return found == ModernStore().end() ? 0 : &found->second;
}
void ClearModernRules(const STExpertJobScript* script) {
    ModernStore().erase(script);
}
}  // namespace expert_job_script

namespace {

bool ImportExperienceRanges(std::map<int, std::pair<int, int> >& destination) {
    destination.clear();
    bool success = false;
    int item = ScanInt(&success);
    while (success) {
        const int minimum = ScanInt(&success);
        if (!success || minimum < 0) return false;
        const int maximum = ScanInt(&success);
        if (!success || item <= 0 || maximum < minimum ||
            !destination.insert(std::make_pair(
                item, std::make_pair(minimum, maximum))).second) return false;
        item = ScanInt(&success);
    }
    return !destination.empty();
}

bool ImportExtractionResults(
    expert_job_script::ModernRules& rules,
    std::multimap<int, stItemSelectRate>& additional,
    std::multimap<int, stItemSelectRate>& big_win) {
    rules.extraction_results.clear();
    bool success = false;
    int extractor = ScanInt(&success);
    while (success) {
        expert_job_script::ExtractionKey key = {extractor, 0, 0};
        key.rarity = ScanInt(&success);
        if (!success || key.rarity < 0 || key.rarity > 6) return false;
        key.unidentified = ScanInt(&success);
        if (!success || key.unidentified < 0 || key.unidentified > 1)
            return false;
        stDisjointResult result;
        result.result_item_index = ScanInt(&success);
        if (!success || result.result_item_index <= 0) return false;
        result.base_cost_rate = ScanFloat(&success);
        if (!success || !std::isfinite(result.base_cost_rate) ||
            result.base_cost_rate < 0.0f) return false;
        int group = ScanInt(&success);
        if (!success || group < 0 ||
            (group && !expert_job::get_disjoint_additional_items(
                additional, group, result.additional_items))) return false;
        group = ScanInt(&success);
        if (!success || group < 0 ||
            (group && !expert_job::get_disjoint_additional_items(
                big_win, group, result.big_win_items))) return false;
        result.big_win_rate = ScanInt(&success);
        if (!success || result.big_win_rate < 0 ||
            result.big_win_rate > 100 || extractor <= 0 ||
            !rules.extraction_results.insert(std::make_pair(key,result)).second)
            return false;
        extractor = ScanInt(&success);
    }
    return !rules.extraction_results.empty();
}

bool ImportRarityRecipes(STExpertJobScript& script, const char* filename) {
    STExpertJobScript::stSupplementalData& supplemental =
        script.GetSupplementalData();
    std::string section;
    bool imported_any = false;
    while (ScanType(section, true) == 1) {
        if (section == "[/rarity recipe]") {
            return imported_any;
        }
        if (section != "[rarity]") {
            std::printf("SCRIPT ERROR invalid rarity section [%s] %s\n",
                        filename, section.c_str());
            return false;
        }

        bool success = false;
        const int rarity = ScanInt(&success);
        if (!success || rarity < 0 || rarity > 255 ||
            supplemental.rarity_recipes.find(rarity) !=
                supplemental.rarity_recipes.end()) {
            return false;
        }

        STExpertJobScript::stRarityRecipeInfo recipe = {};
        bool closed = false;
        std::string field;
        while (ScanType(field, true) == 1) {
            if (field == "[/rarity]") {
                closed = true;
                break;
            }
            if (field == "[/base result]") {
                continue;
            }
            if (field == "[recipe]") {
                recipe.recipe_item_index = ScanInt(&success);
                if (!success || recipe.recipe_item_index <= 0) {
                    return false;
                }
            } else if (field == "[expert job level]") {
                recipe.required_level = ScanInt(&success);
                if (!success || recipe.required_level <= 0 ||
                    recipe.required_level > 255) {
                    return false;
                }
            } else if (field == "[base result]") {
                int card_item = ScanInt(&success);
                while (success) {
                    const int bead_item = ScanInt(&success);
                    if (!success || card_item <= 0 || bead_item <= 0 ||
                        !recipe.bead_item_by_card_item
                             .insert(std::make_pair(card_item, bead_item))
                             .second) {
                        return false;
                    }
                    card_item = ScanInt(&success);
                }
            } else {
                std::printf("SCRIPT ERROR invalid rarity field [%s] %s\n",
                            filename, field.c_str());
                return false;
            }
        }
        if (!closed || recipe.recipe_item_index <= 0 ||
            recipe.required_level <= 0 ||
            recipe.bead_item_by_card_item.empty() ||
            !supplemental.rarity_recipes.insert(
                std::make_pair(rarity, recipe)).second) {
            return false;
        }
        imported_any = true;
    }
    return false;
}

bool ImportMonsterCardExperienceRules(STExpertJobScript& script) {
    STExpertJobScript::stSupplementalData& supplemental =
        script.GetSupplementalData();
    bool success = false;
    int level = ScanInt(&success);
    while (success) {
        STExpertJobScript::stMonsterCardExperienceRule rule = {};
        for (int index = 0; index < 5; ++index) {
            rule.success_rates[index] = ScanInt(&success);
            if (!success || rule.success_rates[index] < 0 ||
                rule.success_rates[index] > 100) {
                return false;
            }
        }
        rule.extra_rate = ScanInt(&success);
        if (!success || rule.extra_rate < 0 || rule.extra_rate > 100) {
            return false;
        }
        rule.minimum_exp = ScanInt(&success);
        if (!success || rule.minimum_exp < 0) {
            return false;
        }
        rule.maximum_exp = ScanInt(&success);
        if (!success || rule.maximum_exp < rule.minimum_exp || level <= 0 ||
            level > 255 ||
            !supplemental.monster_card_exp_rules.insert(
                std::make_pair(level, rule)).second) {
            return false;
        }
        level = ScanInt(&success);
    }
    return !supplemental.monster_card_exp_rules.empty();
}

bool ImportPositiveValues(std::vector<int>& destination) {
    bool success = false;
    int value = ScanInt(&success);
    while (success) {
        if (value <= 0 || destination.size() >= 255u) {
            return false;
        }
        destination.push_back(value);
        value = ScanInt(&success);
    }
    return !destination.empty();
}

bool ImportAutoLearnRecipes(STExpertJobScript& script) {
    STExpertJobScript::stSupplementalData& supplemental =
        script.GetSupplementalData();
    bool success = false;
    int level = ScanInt(&success);
    while (success) {
        const int recipe_item = ScanInt(&success);
        if (!success || level <= 0 || level > 255 || recipe_item <= 0 ||
            !supplemental.auto_learn_recipes
                 .insert(std::make_pair(level, recipe_item)).second) {
            return false;
        }
        level = ScanInt(&success);
    }
    return !supplemental.auto_learn_recipes.empty();
}

}  // namespace

// IDA_EA: 0x896AE21
// IDA_NAME: _Z24ImportExpertJobEtcScriptR20STExpertJobEtcScriptPKc
// DEMANGLED: ImportExpertJobEtcScript(STExpertJobEtcScript &,char const*)
int ImportExpertJobEtcScript(STExpertJobEtcScript& script,
                             const char* filename)
    __asm__(DNF_COMPILER_SYMBOL("_Z24ImportExpertJobEtcScriptR20STExpertJobEtcScriptPKc"));
int ImportExpertJobEtcScript(STExpertJobEtcScript& script,
                             const char* filename) {
    if (!loadRDARScriptFile(g_expertJobScriptBaseDirectory,
                                    filename)) {
        return 0;
    }

    script.Clear();
    std::string tag;
    bool success = false;
    while (ScanType(tag, true) == 1) {
        if (tag == "[expertjob level limit]") {
            while (true) {
                const int index = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int level = ScanInt(&success);
                if (!success ||
                    !script.expert_job_limit_levels
                         .insert(std::make_pair(
                             static_cast<unsigned char>(index),
                             static_cast<short>(level)))
                         .second) {
                    return 0;
                }
            }
        } else if (tag == "[disjointer big win rate]") {
            while (true) {
                const int index = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int value = ScanInt(&success);
                if (!success ||
                    !script.expert_job_unknown_flags
                         .insert(std::make_pair(
                             static_cast<unsigned char>(index),
                             static_cast<unsigned char>(value)))
                         .second) {
                    return 0;
                }
            }
        }
    }
    return 1;
}
// IDA_EA: 0x896B0E4
// IDA_NAME: _Z21ImportExpertJobScriptP17STExpertJobScriptPKc
// DEMANGLED: ImportExpertJobScript(STExpertJobScript *,char const*)
int ImportExpertJobScript(STExpertJobScript* script,
                          const char* filename)
    __asm__(DNF_COMPILER_SYMBOL("_Z21ImportExpertJobScriptP17STExpertJobScriptPKc"));
int ImportExpertJobScript(STExpertJobScript* script,
                          const char* filename) {
    if (!loadRDARScriptFile(g_expertJobScriptBaseDirectory,
                                    filename)) {
        return 0;
    }

    script->Clear();
    std::multimap<int, stItemSelectRate> additional_results;
    std::multimap<int, stItemSelectRate> big_win_results;
    std::string tag;
    bool success = false;

    while (ScanType(tag, true) == 1) {
        if (tag == "[expertness exp]") {
            while (true) {
                ExpertJobExp value;
                value.exp = static_cast<unsigned int>(ScanInt(&success));
                if (!success) {
                    break;
                }
                value.level = static_cast<unsigned char>(ScanInt(&success));
                if (!success || ScanStr(&value.text) != 1) {
                    return 0;
                }
                script->expert_job_exp.push_back(value);
            }
        } else if (tag == "[extract exp]" || tag == "[product exp]") {
            expert_job_script::ModernRules& modern =
                expert_job_script::MutableModernRules(script);
            if (!ImportExperienceRanges(tag == "[extract exp]"
                    ? modern.extract_experience : modern.product_experience))
                return 0;
        } else if (tag == "[extraction result]") {
            if (!ImportExtractionResults(
                    expert_job_script::MutableModernRules(script),
                    additional_results, big_win_results)) return 0;
        } else if (tag == "[expensive line]") {
            const int value = ScanInt(&success);
            if (!success || value < 0) return 0;
            expert_job_script::MutableModernRules(script).expensive_line = value;
        } else if (tag == "[monstercard bind big win]") {
            expert_job_script::ModernRules& modern =
                expert_job_script::MutableModernRules(script);
            for (int i = 0; i < 3; ++i) {
                modern.bind_big_win[i] = ScanInt(&success);
                if (!success || modern.bind_big_win[i] < 0) return 0;
            }
        } else if (tag == "[monstercard exp]") {
            script->GetSupplementalData().monster_card_exp_rules.clear();
            if (!ImportMonsterCardExperienceRules(*script)) {
                return 0;
            }
        } else if (tag == "[monster card upgrade calculate const]") {
            script->GetSupplementalData()
                .monster_card_upgrade_calculate_const = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[card upgrade cost]") {
            script->GetSupplementalData().card_upgrade_cost =
                ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[card bind cost]") {
            script->GetSupplementalData().card_bind_cost =
                ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[skill]") {
            script->unknown_exp_pairs.clear();
            while (true) {
                const int first = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int second = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                script->unknown_exp_pairs.push_back(std::make_pair(first, second));
            }
        } else if (tag == "[additional result]" ||
                   tag == "[big win result]") {
            std::multimap<int, stItemSelectRate>& destination =
                tag == "[additional result]" ? additional_results : big_win_results;
            destination.clear();
            while (true) {
                const int group = ScanInt(&success);
                if (!success) {
                    break;
                }
                stItemSelectRate value;
                value.min_grade = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                value.max_grade = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                value.item_index = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                value.select_rate = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                value.grade_divisor = ScanFloat(&success);
                if (!success) {
                    return 0;
                }
                destination.insert(std::make_pair(group, value));
            }
        } else if (tag == "[base const]") {
            script->dword_1D4 = static_cast<unsigned int>(ScanInt(&success));
            if (!success) {
                return 0;
            }
        } else if (tag == "[additional const]") {
            script->dword_1D8 = static_cast<unsigned int>(ScanInt(&success));
            if (!success) {
                return 0;
            }
        } else if (tag == "[disjoint result]") {
            script->disjoint_results.clear();
            while (true) {
                DisjointMachineGrade grade;
                stDisjointResult result;
                grade.disjoint_machine_grade =
                    static_cast<unsigned char>(ScanInt(&success));
                if (!success) {
                    break;
                }
                grade.rarity = static_cast<unsigned char>(ScanInt(&success));
                if (!success) {
                    return 0;
                }
                grade.unidentified =
                    static_cast<unsigned char>(ScanInt(&success));
                if (!success) {
                    return 0;
                }
                result.result_item_index = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                result.base_cost_rate = ScanFloat(&success);
                if (!success) {
                    return 0;
                }
                int group = ScanInt(&success);
                if (!success ||
                    (group != 0 &&
                     expert_job::get_disjoint_additional_items(
                         additional_results, group, result.additional_items) != 1)) {
                    return 0;
                }
                group = ScanInt(&success);
                if (!success ||
                    (group != 0 &&
                     expert_job::get_disjoint_additional_items(
                         big_win_results, group, result.big_win_items) != 1)) {
                    return 0;
                }
                result.big_win_rate = ScanInt(&success);
                if (!success ||
                    !script->disjoint_results.insert(std::make_pair(grade, result)).second) {
                    return 0;
                }
            }
        } else if (tag == "[clear quests]") {
            script->dword_vector_1DC.clear();
            while (true) {
                const int value = ScanInt(&success);
                if (!success) {
                    break;
                }
                script->dword_vector_1DC.push_back(value);
            }
        } else if (tag == "[giveup cost]") {
            script->dword_vector_1E8.clear();
            while (true) {
                const int value = ScanInt(&success);
                if (!success) {
                    break;
                }
                script->dword_vector_1E8.push_back(value);
                if (script->dword_vector_1E8.size() > 9u) {
                    std::printf("SCRIPT ERROR over count [%s] %s\n",
                                filename, tag.c_str());
                    return 0;
                }
            }
        } else if (tag == "[compound rate]") {
            script->compound_rates.clear();
            while (true) {
                stCompoundRate value;
                value.boundary = ScanInt(&success);
                if (!success) {
                    break;
                }
                value.rates[0] = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                value.rates[1] = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                value.rates[2] = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                script->compound_rates.push_back(value);
            }
        } else if (tag == "[items]") {
            script->recipe_infos.clear();
            script->recipe_info_indices.clear();
            script->int_map_230.clear();
            script->ulong_map_248.clear();
            while (true) {
                const int index = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int recipe_item = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                const int result_item = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                const int required_level = ScanInt(&success);
                if (!success || index > 239) {
                    std::printf("SCRIPT ERROR over count [%s] %s\n",
                                filename, tag.c_str());
                    return 0;
                }
                stRecipeInfo info;
                info.recipe_item_index = static_cast<unsigned int>(recipe_item);
                info.result_item_index = static_cast<unsigned int>(result_item);
                info.required_level = static_cast<unsigned int>(required_level);
                script->recipe_infos.insert(std::make_pair(index, info));
                script->recipe_info_indices.insert(
                    std::make_pair(static_cast<unsigned long>(recipe_item), index));
                script->int_map_230.insert(
                    std::make_pair(recipe_item, required_level));
                script->ulong_map_248.insert(std::make_pair(
                    static_cast<unsigned long>(result_item),
                    static_cast<unsigned long>(recipe_item)));
            }
        } else if (tag == "[rarity recipe]") {
            script->GetSupplementalData().rarity_recipes.clear();
            if (!ImportRarityRecipes(*script, filename)) {
                return 0;
            }
        } else if (tag == "[endurance repair cost]") {
            script->endurance_repair_costs.clear();
            while (true) {
                stEnduranceRepairCost value;
                value.full_repair_cost = ScanInt(&success);
                if (!success) {
                    break;
                }
                value.max_endurance = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                script->endurance_repair_costs.push_back(value);
            }
        } else if (tag == "[endurance reduce]") {
            script->dword_26C = static_cast<unsigned int>(ScanInt(&success));
            if (!success) {
                return 0;
            }
            script->dword_270 = static_cast<unsigned int>(ScanInt(&success));
            if (!success) {
                return 0;
            }
        } else if (tag == "[endurance initial value]") {
            script->dword_274 = static_cast<unsigned int>(ScanInt(&success));
            if (!success) {
                return 0;
            }
        } else if (tag == "[auto learn recipe]") {
            script->GetSupplementalData().auto_learn_recipes.clear();
            if (!ImportAutoLearnRecipes(*script)) {
                return 0;
            }
        } else if (tag == "[connect quest list]") {
            std::vector<int>& connect_quests =
                script->GetSupplementalData().connect_quests;
            connect_quests.clear();
            if (!ImportPositiveValues(connect_quests)) {
                return 0;
            }
        } else if (tag == "[giveup delete item]") {
            std::vector<int>& giveup_delete_items =
                script->GetSupplementalData().giveup_delete_items;
            giveup_delete_items.clear();
            if (!ImportPositiveValues(giveup_delete_items)) {
                return 0;
            }
        } else if (tag == "[upgrade cost]") {
            script->upgrade_costs.clear();
            while (true) {
                const int index = ScanInt(&success);
                if (!success) {
                    break;
                }
                if (index - 1 != static_cast<int>(script->upgrade_costs.size())) {
                    return 0;
                }
                const int value = ScanInt(&success);
                if (!success) {
                    return 0;
                }
                script->upgrade_costs.push_back(value);
            }
        } else if (tag == "[potion info]") {
            while (true) {
                const int scanned_item_index = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int value = ScanInt(&success);
                if (!success || scanned_item_index <= 0 || value < 0) {
                    return 0;
                }
                const unsigned int item_index =
                    static_cast<unsigned int>(scanned_item_index);
                if (item_index == 2600025u) {
                    g_alchemistInfo = value;
                } else if (item_index == 10000410u ||
                           item_index == 10000525u ||
                           item_index == 690000190u ||
                           item_index == 10000517u ||
                           item_index == 2600018u || item_index == 8078u) {
                    g_alchemistInfo_0 = value;
                }
                // CN12 adds potion IDs (for example 2683806) to this table.
                // Only the legacy entries above own these two legacy globals;
                // an unrelated, well-formed entry must not abort loading the
                // entire profession list before alchemist/disjointer/doll
                // scripts can be installed. Its item-specific effect remains
                // owned by the item runtime, not either shared legacy global.
            }
        } else if (tag == "[gain exp]") {
            script->dword_284 = static_cast<unsigned int>(ScanInt(&success));
            if (!success) {
                return 0;
            }
            script->dword_288 = static_cast<unsigned int>(ScanInt(&success));
            if (!success) {
                return 0;
            }
        } else if (tag == "[limit disjoint gold]" ||
                   tag == "[limit store charge]") {
            const int value = ScanInt(&success);
            if (!success || value < 0) {
                return 0;
            }
            script->max_disjoint_machine_cost = static_cast<unsigned int>(value);
        } else if (tag == "[portable disjoint info]") {
            while (true) {
                const int index = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int level = ScanInt(&success);
                if (!success ||
                    !script->portable_disjoint_possible_levels
                         .insert(std::make_pair(
                             index, static_cast<unsigned short>(level)))
                         .second) {
                    return 0;
                }
            }
        } else if (tag == "[disjoint self service]") {
            script->self_disjoin_material_info.item_index = ScanInt(&success);
            if (!success) {
                return 0;
            }
            script->self_disjoin_material_info.item_count = ScanInt(&success);
            if (!success) {
                return 0;
            }
            script->self_disjoin_material_info.gold = ScanInt(&success);
            if (!success) {
                return 0;
            }
        } else if (tag == "[shop doll info]") {
            while (true) {
                const int index = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int slot = ScanInt(&success);
                if (!success ||
                    !script->shop_doll_slots
                         .insert(std::make_pair(
                             index, static_cast<unsigned char>(slot)))
                         .second) {
                    return 0;
                }
            }
        } else if (tag == "[unseal scroll level limit info]") {
            while (true) {
                const int index = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int level = ScanInt(&success);
                if (!success ||
                    !script->unseal_scroll_possible_levels
                         .insert(std::make_pair(
                             index, static_cast<unsigned short>(level)))
                         .second) {
                    return 0;
                }
            }
        } else if (tag == "[monstercard bind info]") {
            while (true) {
                const int index = ScanInt(&success);
                if (!success) {
                    break;
                }
                STExpertJobScript::stMonsterCardBindRate value;
                value.common_rate =
                    static_cast<unsigned short>(ScanInt(&success));
                if (!success) {
                    return 0;
                }
                value.special_rate =
                    static_cast<unsigned short>(ScanInt(&success));
                if (!success ||
                    !script->monster_card_bind_rates
                         .insert(std::make_pair(index, value))
                         .second) {
                    return 0;
                }
            }
        } else if (tag == "[monstercard bind only]" ||
                   tag == "[monstercard bind list]") {
            STExpertJobScript::stMonsterCardBindInfo& info =
                tag == "[monstercard bind only]" ? script->special_bind_info
                                                 : script->common_bind_info;
            int counts[4] = {0, 0, 0, 0};
            while (true) {
                STExpertJobScript::stMonsterCardBindResult value;
                value.item_index =
                    static_cast<unsigned int>(ScanInt(&success));
                if (!success) {
                    break;
                }
                const int group = ScanInt(&success);
                if (!success || group < 0 || group > 4) {
                    return 0;
                }
                const int probability = ScanInt(&success);
                if (!success || probability < 0 || probability > 65535) {
                    return 0;
                }
                value.probability = static_cast<unsigned short>(probability);
                if (group == 4) {
                    // CN12 includes epic cards; the restored bind roulette
                    // owns four groups only. Never write results[4] or coerce
                    // epic cards into the unique-card pool. Other professions
                    // must still load; this unsupported bind group is explicit.
                    std::printf("EXPERT_JOB unsupported legacy bind rarity 4 "
                                "[%s] item=%u skipped\n", filename,
                                value.item_index);
                    continue;
                }
                info.results[group].push_back(value);
                counts[group] += value.probability;
            }
            for (int index = 0; index <= 3; ++index) {
                info.group_counts[index] = counts[index];
            }
        } else if (tag == "[alchemist extraction info]" ||
                   tag == "[enchanter extraction info]" ||
                   tag == "[doll_controller extraction info]") {
            std::map<int, unsigned short>* destination = 0;
            if (tag == "[alchemist extraction info]") {
                destination = &script->alchemist_extraction_possible_levels;
            } else if (tag == "[enchanter extraction info]") {
                destination = &script->enchanter_extraction_possible_levels;
            } else {
                destination = &script->doll_controller_extraction_possible_levels;
            }
            while (true) {
                const int index = ScanInt(&success);
                if (!success) {
                    break;
                }
                const int level = ScanInt(&success);
                if (!success ||
                    !destination
                         ->insert(std::make_pair(
                             index, static_cast<unsigned short>(level)))
                         .second) {
                    return 0;
                }
            }
        } else if (tag == "[alchemist extraction result item]") {
            int counts[3] = {0, 0, 0};
            while (true) {
                STExpertJobScript::stMonsterCardBindResult value;
                value.item_index =
                    static_cast<unsigned int>(ScanInt(&success));
                if (!success) {
                    break;
                }
                std::string result_type;
                if (ScanStr(&result_type) != 1) {
                    return 0;
                }
                value.probability =
                    static_cast<unsigned short>(ScanInt(&success));
                if (!success) {
                    return 0;
                }
                int group = -1;
                if (result_type == "food") {
                    group = 0;
                } else if (result_type == "life") {
                    group = 1;
                } else if (result_type == "jewel") {
                    group = 2;
                } else {
                    return 0;
                }
                script->alchemist_extraction_result_info.results[group].push_back(value);
                counts[group] += value.probability;
            }
            for (int index = 0; index <= 2; ++index) {
                script->alchemist_extraction_result_info.group_counts[index] =
                    counts[index];
            }
        } else if (tag == "[enchanter extraction result item]") {
            int count = 0;
            while (true) {
                STExpertJobScript::stMonsterCardBindResult value;
                value.item_index =
                    static_cast<unsigned int>(ScanInt(&success));
                if (!success) {
                    break;
                }
                value.probability =
                    static_cast<unsigned short>(ScanInt(&success));
                if (!success) {
                    return 0;
                }
                count += value.probability;
                script->enchanter_extraction_result_info.results.push_back(value);
            }
            script->enchanter_extraction_result_info.group_count = count;
        } else if (tag == "[doll_controller extraction result item]") {
            int counts[3] = {0, 0, 0};
            while (true) {
                STExpertJobScript::stDollControllerResult value;
                value.item_index =
                    static_cast<unsigned int>(ScanInt(&success));
                if (!success) {
                    break;
                }
                value.grade =
                    static_cast<unsigned short>(ScanInt(&success));
                if (!success) {
                    return 0;
                }
                value.rate =
                    static_cast<unsigned short>(ScanInt(&success));
                if (!success) {
                    return 0;
                }
                value.count =
                    static_cast<unsigned short>(ScanInt(&success));
                if (!success) {
                    return 0;
                }
                int group = -1;
                if (value.grade != 0 && value.rate <= 30u) {
                    group = 0;
                } else if (value.grade > 30u && value.rate <= 50u) {
                    group = 1;
                } else if (value.grade > 50u && value.rate <= 80u) {
                    group = 2;
                } else {
                    return 0;
                }
                script->doll_controller_extraction_result_info.results[group]
                    .push_back(value);
                counts[group] += value.count;
            }
            for (int index = 0; index <= 2; ++index) {
                script->doll_controller_extraction_result_info.group_counts[index] =
                    counts[index];
            }
        } else if (tag.size() > 1u && tag[1] != '/') {
            // ScanType returns 0 after skipping an unconsumed numeric value.
            // Silently ignoring an unknown opening tag therefore reports a
            // partially loaded script as success and drops every later table.
            std::printf("EXPERT_JOB unsupported section [%s] %s\n",
                        filename, tag.c_str());
            return 0;
        }
    }
    return 1;
}
