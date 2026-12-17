#ifndef CN12_GM_EXP_GAGE_CONSUMER_H_
#define CN12_GM_EXP_GAGE_CONSUMER_H_

#include "old_game/progression/quest/gm_reward_owner/exp_projector.h"

namespace gm_exp_gage_consumer {
using namespace gm_reward_owner;

// FEATURE_DB_Q only. The trusted ingress still authenticates accounts.UID and
// owns the live session proof; these functions bind that authority to the exact
// immutable GM effect, native membership and permanent gage source receipt.
Result Preflight(const Intent&, const EffectIntent&);
Result Confirmed(const Identity& authority, const EffectIntent&);

}  // namespace gm_exp_gage_consumer
#endif
