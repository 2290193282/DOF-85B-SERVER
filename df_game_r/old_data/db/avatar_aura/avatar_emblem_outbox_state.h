#ifndef OLDSRV_OLD_DATA_DB_AVATAR_AURA_AVATAR_EMBLEM_OUTBOX_STATE_H_
#define OLDSRV_OLD_DATA_DB_AVATAR_AURA_AVATAR_EMBLEM_OUTBOX_STATE_H_

namespace avatar_emblem_outbox_state {

enum PersistedImageRelation {
    kImageConflict = 0,
    kImageMatchesExpected,
    kImageMatchesDesired,
};

enum ApplyDecision {
    kRejectApply = 0,
    kApplyDesiredImage,
    kResumeDurableIntent,
    kAcceptAlreadyApplied,
};

// Pure decision surface shared by the DB owner and the fault-injection
// harness.  An existing operation token is idempotent only when its stored
// identity/post-image matches the request; callers perform that comparison
// before passing existing_operation_matches=true.
ApplyDecision DecideApply(bool operation_exists,
                          bool existing_operation_matches,
                          unsigned int durable_state,
                          PersistedImageRelation inventory_relation,
                          bool avatar_matches_expected,
                          bool avatar_matches_desired);

bool ShouldReplayOnLogin(unsigned int durable_state);
bool ShouldIgnoreDuplicateAck(bool pending_operation_exists,
                              bool token_matches_pending);

}  // namespace avatar_emblem_outbox_state

#endif
