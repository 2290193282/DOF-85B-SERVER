#ifndef OLDSRV_OLD_DATA_PVF_STACKABLE_SCALE_EFFECT_STACKABLE_REGISTRY_H_
#define OLDSRV_OLD_DATA_PVF_STACKABLE_SCALE_EFFECT_STACKABLE_REGISTRY_H_

#include <stdint.h>

struct STStackableScript;

namespace scale_effect_pvf {

struct ScaleEffectStackableRule {
    int32_t scale_percent;
    int32_t duration_seconds;
};

void ResetScaleEffectStackableRegistry();
bool RegisterScaleEffectStackable(const STStackableScript& script);
bool FindScaleEffectStackable(uint32_t item_id,
                              ScaleEffectStackableRule& rule);

}  // namespace scale_effect_pvf

#endif  // OLDSRV_OLD_DATA_PVF_STACKABLE_SCALE_EFFECT_STACKABLE_REGISTRY_H_
