#ifndef CN12_GM_NATIVE_COMPLETION_STEP_H_
#define CN12_GM_NATIVE_COMPLETION_STEP_H_

#include "old_game/progression/quest/gm_web_job/job_request.h"
#include "old_game/progression/quest/gm_reward_owner/completion_projector.h"

namespace gm_web_job {

// Detached state-only builder. Main retains full strong identity, applicability,
// initial drain, owner revision, immutable publication and terminal drain gates.
// This helper accepts only the configured completion policy and never converts
// a previously accepted reward intent. No native packet ABI fields are added.
Result BuildNativeCompletionStep(const Identity&,
                                 const Request&,
                                 uint64_t character_revision,
                                 const gm_reward_owner::CompletionRule&,
                                 const std::vector<gm_reward_owner::Cell>& expected,
                                 Intent&,
                                 Digest& payload_hash);

} // namespace gm_web_job
#endif
