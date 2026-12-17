#include "old_data/db/avatar_aura/avatar_emblem_outbox_state.h"

namespace avatar_emblem_outbox_state {

ApplyDecision DecideApply(bool operation_exists,
                          bool existing_operation_matches,
                          unsigned int durable_state,
                          PersistedImageRelation inventory_relation,
                          bool avatar_matches_expected,
                          bool avatar_matches_desired) {
    if (operation_exists && !existing_operation_matches) {
        return kRejectApply;
    }
    if (operation_exists) {
        if (durable_state == 0u &&
            (inventory_relation == kImageMatchesExpected ||
             inventory_relation == kImageMatchesDesired) &&
            (avatar_matches_expected || avatar_matches_desired)) {
            // A process/SQL failure may leave either projection at its pre-
            // or post-image.  The state-0 row owns the desired image and the
            // DB worker may idempotently finish both writes.
            return kResumeDurableIntent;
        }
        if ((durable_state == 1u || durable_state == 2u) &&
            inventory_relation == kImageMatchesDesired &&
            avatar_matches_desired) {
            return kAcceptAlreadyApplied;
        }
        return kRejectApply;
    }
    if (inventory_relation != kImageMatchesExpected ||
        !avatar_matches_expected) {
        return kRejectApply;
    }
    return kApplyDesiredImage;
}

bool ShouldReplayOnLogin(unsigned int durable_state) {
    return durable_state == 0u || durable_state == 1u;
}

bool ShouldIgnoreDuplicateAck(bool pending_operation_exists,
                              bool token_matches_pending) {
    return !pending_operation_exists || !token_matches_pending;
}

}  // namespace avatar_emblem_outbox_state
