#ifndef CN12_GM_WEB_NATIVE_ACCOUNT_STEP_H_
#define CN12_GM_WEB_NATIVE_ACCOUNT_STEP_H_

#include "old_game/progression/quest/gm_web_job/job_request.h"
#include "old_game/progression/quest/gm_reward_owner/account_quest_projector.h"

namespace gm_web_job {

struct NativeAccountDraft {
  gm_reward_owner::Intent intent;
  uint64_t overflow_gold;
  NativeAccountDraft();
};

// Detached Main-thread calculation using a native QuoteAccountQuest rule and
// fenced canonical SQL snapshots. This is not a prepared or executed job.
gm_reward_owner::Result DraftNativeAccountStep(
    const Identity&, const Request&, uint64_t character_owner_revision,
    const gm_reward_owner::AccountQuestImage&,
    const gm_reward_owner::AccountQuestRule&,
    const std::vector<gm_reward_owner::Cell>& wallet,
    const std::vector<gm_reward_owner::Cell>& shop,
    uint32_t wallet_limit, NativeAccountDraft&);

// Caller may attach a native EXP projection and its frozen typed companions
// to the draft first. Equipment mails must already contain ACK-confirmed
// native snapshots; this function never generates an item or calls old tails.
// Full normal reward equality is checked by SealAccountQuest, not inferred.
gm_reward_owner::Result SealNativeAccountStep(
    const NativeAccountDraft&, const std::vector<gm_reward_owner::MailIntent>& item_mails,
    gm_reward_owner::Intent&, Digest&);

} // namespace gm_web_job
#endif
