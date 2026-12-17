#ifndef CN12_GM_WEB_NATIVE_STATE_PROJECTION_H_
#define CN12_GM_WEB_NATIVE_STATE_PROJECTION_H_

#include "old_game/progression/quest/gm_reward_owner/reward_owner.h"

class CUser;

namespace gm_web_job {

// A normal loader is not a projection: no loadData/set_quest/SetSkill call,
// quest synchronization, automatic reward, SQL, history or packet is emitted.
// Read/prepare compares actual selected native storage against OLD or NEW;
// an entire projection is preflighted before the first primitive write.
gm_reward_owner::Result ReadNativeDomain(CUser*,
                                         uint16_t domain,
                                         const std::vector<gm_reward_owner::Cell>& baseline,
                                         std::vector<gm_reward_owner::Cell>&);
gm_reward_owner::Result ValidateNativeProjection(CUser*, const gm_reward_owner::Intent&);
gm_reward_owner::Result ApplyNativeProjection(CUser*, const gm_reward_owner::Intent&);

// This evicts only the exact selected character's exchange cache and marks
// its old login-cache publication invalid. A future normal cache export uses
// the projected selected vector, inventory/skill and UserQuest storage.
bool InvalidateNativeCharacterCache(CUser*, const gm_reward_owner::Identity&);

} // namespace gm_web_job
#endif
