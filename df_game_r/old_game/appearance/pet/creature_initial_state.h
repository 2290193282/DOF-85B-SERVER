#ifndef OLDSRV_OLD_GAME_APPEARANCE_PET_CREATURE_INITIAL_STATE_H_
#define OLDSRV_OLD_GAME_APPEARANCE_PET_CREATURE_INITIAL_STATE_H_

#include "old_data/db/creature/creature_item_detail_payload.h"

namespace user_creature {
namespace initial_state {

enum {
    kExperience = 0,
    kStomach = 100,
    // DB_UpdateCreatureItem::GetField: 0x2 = stomach, 0x8 = experience.
    kPersistenceMask = 0x2 | 0x8,
};

// Only for a newly issued egg/pet or the egg-to-pet hatch transition.
// Never call from inventory loading, saving, trading or evolution: those
// paths must retain the existing pet's experience and consumed satiety.
inline void Initialize(SIG_CREATURE_ITEM_DETAIL_INFO& detail) {
    detail.experience = kExperience;
    detail.stomach = kStomach;
}

}  // namespace initial_state
}  // namespace user_creature

#endif  // OLDSRV_OLD_GAME_APPEARANCE_PET_CREATURE_INITIAL_STATE_H_
