#include "old_data/PVF/stackable/disguise_stackable_registry.h"

#include <limits.h>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "old_data/PVF/stackable/stackable_script.h"

namespace disguise_pvf {
namespace {

typedef std::map<uint32_t, DisguiseStackableRule> RuleMap;
typedef std::map<uint32_t, RandomDisguiseStackableRule> RandomRuleMap;

RuleMap& Rules() {
    static RuleMap rules;
    return rules;
}

RandomRuleMap& RandomRules() {
    static RandomRuleMap rules;
    return rules;
}

bool DecodeKind(const std::string& type, uint8_t& kind) {
    // CLIENT_EA: random-disguise sender kind mapper @0x0133C25C..0x0133C2E0
    // maps npc/monster/creature to 1/2/3 and leaves character/APC at zero.
    // Reject arbitrary strings even though the final client branch is zero.
    if (type == "character" || type == "apc") {
        kind = 0;
        return true;
    }
    if (type == "npc") {
        kind = 1;
        return true;
    }
    if (type == "monster") {
        kind = 2;
        return true;
    }
    if (type == "creature") {
        kind = 3;
        return true;
    }
    return false;
}

}  // namespace

void ResetDisguiseStackableRegistry() {
    Rules().clear();
    RandomRules().clear();
}

bool RegisterDisguiseStackable(const STStackableScript& script) {
    const int kDisguiseStackableType = 22;
    if (script.value_1e4 != kDisguiseStackableType &&
        script.value_1e4 != STACKABLE_SERVER_ITEM_TYPE_RANDOM_DISGUISE) {
        return true;
    }

    const std::vector<std::string>& strings = script.item.string_data;
    const std::vector<int>& integers = script.item.int_data;
    if (script.item.index <= 0) {
        return false;
    }

    const uint32_t item_id = static_cast<uint32_t>(script.item.index);
    if (script.value_1e4 == STACKABLE_SERVER_ITEM_TYPE_RANDOM_DISGUISE) {
        if (strings.empty() || integers.size() != strings.size() * 2u ||
            script.item.value_28 <= 0 || script.item.value_2c <= 0) {
            return false;
        }
        RandomDisguiseStackableRule random_rule;
        random_rule.exchange_material_item_id = script.item.value_28;
        random_rule.exchange_material_item_count = script.item.value_2c;
        for (size_t index = 0; index < strings.size(); ++index) {
            uint8_t kind = 0;
            const int disguise_id = integers[index * 2u];
            const int duration_seconds = integers[index * 2u + 1u];
            if (!DecodeKind(strings[index], kind) || disguise_id <= 0 ||
                disguise_id > USHRT_MAX || duration_seconds <= 0) {
                return false;
            }
            DisguiseStackableRule candidate;
            candidate.kind = kind;
            candidate.disguise_id = static_cast<uint16_t>(disguise_id);
            candidate.duration_seconds = duration_seconds;
            for (std::vector<DisguiseStackableRule>::const_iterator existing =
                     random_rule.candidates.begin();
                 existing != random_rule.candidates.end(); ++existing) {
                if (existing->kind == candidate.kind &&
                    existing->disguise_id == candidate.disguise_id) {
                    return false;
                }
            }
            random_rule.candidates.push_back(candidate);
        }
        const std::pair<RandomRuleMap::iterator, bool> inserted =
            RandomRules().insert(std::make_pair(item_id, random_rule));
        if (inserted.second) return true;
        const RandomDisguiseStackableRule& existing = inserted.first->second;
        if (existing.exchange_material_item_id !=
                random_rule.exchange_material_item_id ||
            existing.exchange_material_item_count !=
                random_rule.exchange_material_item_count ||
            existing.candidates.size() != random_rule.candidates.size()) {
            return false;
        }
        for (size_t index = 0; index < existing.candidates.size(); ++index) {
            if (existing.candidates[index].kind !=
                    random_rule.candidates[index].kind ||
                existing.candidates[index].disguise_id !=
                    random_rule.candidates[index].disguise_id ||
                existing.candidates[index].duration_seconds !=
                    random_rule.candidates[index].duration_seconds) {
                return false;
            }
        }
        return true;
    }

    if (strings.empty() || integers.size() < 2u) return false;

    uint8_t kind = 0;
    if (!DecodeKind(strings[0], kind) || integers[0] < 0 ||
        integers[0] > USHRT_MAX || integers[1] < 0) {
        return false;
    }

    DisguiseStackableRule rule;
    rule.kind = kind;
    rule.disguise_id = static_cast<uint16_t>(integers[0]);
    rule.duration_seconds = integers[1];

    const std::pair<RuleMap::iterator, bool> inserted =
        Rules().insert(std::make_pair(item_id, rule));
    if (inserted.second) {
        return true;
    }

    // Stackable.lst should have a unique exact key.  Treat a byte-identical
    // duplicate as harmless, but reject conflicting definitions.
    const DisguiseStackableRule& existing = inserted.first->second;
    return existing.kind == rule.kind &&
           existing.disguise_id == rule.disguise_id &&
           existing.duration_seconds == rule.duration_seconds;
}

bool FindDisguiseStackable(uint32_t item_id, DisguiseStackableRule& rule) {
    const RuleMap::const_iterator found = Rules().find(item_id);
    if (found == Rules().end()) {
        return false;
    }
    rule = found->second;
    return true;
}

bool FindRandomDisguiseStackable(uint32_t item_id,
                                 RandomDisguiseStackableRule& rule) {
    const RandomRuleMap::const_iterator found = RandomRules().find(item_id);
    if (found == RandomRules().end()) return false;
    rule = found->second;
    return true;
}

bool IsRegisteredDisguiseChoice(uint8_t kind, uint16_t disguise_id) {
    for (RuleMap::const_iterator rule = Rules().begin();
         rule != Rules().end(); ++rule) {
        if (rule->second.kind == kind &&
            rule->second.disguise_id == disguise_id) {
            return true;
        }
    }
    for (RandomRuleMap::const_iterator rule = RandomRules().begin();
         rule != RandomRules().end(); ++rule) {
        for (std::vector<DisguiseStackableRule>::const_iterator candidate =
                 rule->second.candidates.begin();
             candidate != rule->second.candidates.end(); ++candidate) {
            if (candidate->kind == kind &&
                candidate->disguise_id == disguise_id) {
                return true;
            }
        }
    }
    return false;
}

bool IsRegisteredDisguiseChoiceForItem(uint32_t item_id,
                                       uint8_t kind,
                                       uint16_t disguise_id) {
    const RuleMap::const_iterator direct = Rules().find(item_id);
    if (direct != Rules().end()) {
        return direct->second.kind == kind &&
               direct->second.disguise_id == disguise_id;
    }
    const RandomRuleMap::const_iterator random = RandomRules().find(item_id);
    if (random == RandomRules().end()) return false;
    for (std::vector<DisguiseStackableRule>::const_iterator candidate =
             random->second.candidates.begin();
         candidate != random->second.candidates.end(); ++candidate) {
        if (candidate->kind == kind && candidate->disguise_id == disguise_id) {
            return true;
        }
    }
    return false;
}

}  // namespace disguise_pvf
