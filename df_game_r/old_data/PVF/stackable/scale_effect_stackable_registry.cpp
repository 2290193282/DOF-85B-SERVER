#include "old_data/PVF/stackable/scale_effect_stackable_registry.h"

#include <map>
#include <utility>

#include "common/types/stackable_value_types.h"
#include "old_data/PVF/stackable/stackable_script.h"

namespace scale_effect_pvf {
namespace {

typedef std::map<uint32_t, ScaleEffectStackableRule> RuleMap;

RuleMap& Rules() {
    static RuleMap rules;
    return rules;
}

}  // namespace

void ResetScaleEffectStackableRegistry() {
    Rules().clear();
}

bool RegisterScaleEffectStackable(const STStackableScript& script) {
    if (script.value_1e4 != STACKABLE_SERVER_ITEM_TYPE_SCALE_EFFECT) {
        return true;
    }
    if (script.item.index <= 0 || script.item.values_a8[0] != 0 ||
        script.item.int_data.size() != 2u ||
        script.item.int_data[0] <= 0 || script.item.int_data[1] <= 0) {
        return false;
    }
    ScaleEffectStackableRule rule;
    rule.scale_percent = script.item.int_data[0];
    rule.duration_seconds = script.item.int_data[1];
    const std::pair<RuleMap::iterator, bool> inserted = Rules().insert(
        std::make_pair(static_cast<uint32_t>(script.item.index), rule));
    return inserted.second ||
           (inserted.first->second.scale_percent == rule.scale_percent &&
            inserted.first->second.duration_seconds == rule.duration_seconds);
}

bool FindScaleEffectStackable(uint32_t item_id,
                              ScaleEffectStackableRule& rule) {
    const RuleMap::const_iterator found = Rules().find(item_id);
    if (found == Rules().end()) return false;
    rule = found->second;
    return true;
}

}  // namespace scale_effect_pvf
