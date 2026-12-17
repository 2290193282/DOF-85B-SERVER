#ifndef CN12_GM_ACHIEVEMENT_MAIL_CONSUMER_H_
#define CN12_GM_ACHIEVEMENT_MAIL_CONSUMER_H_

#include "old_game/progression/quest/gm_reward_owner/achievement_projector.h"

class CUser;

namespace gm_reward_owner {

class AchievementMailAuthority {
public:
    virtual ~AchievementMailAuthority();
    // Trusted native owner, not a browser-settable bool. Requires exact
    // immutable step+business-asset readback, both domain receipts, held save
    // fences and current live UID/inc/unique/epoch before enqueueing.
    virtual bool Authorize(CUser*, const Identity& current, const Intent&,
                           const Digest& step_hash, uint32_t effect_ordinal) const = 0;
};

bool PreflightNativeAchievementMail(const Identity&, const EffectIntent&);
// Queue success is transport ONLY. Confirmation is gm_achievement_db's
// permanent native consumer11 barrier, never this return value or ACK.
int SubmitAchievementMail(CUser*, const Identity& current, const Intent&,
                           const Digest& step_hash, uint32_t effect_ordinal,
                           const AchievementMailAuthority&);

}  // namespace gm_reward_owner
#endif
