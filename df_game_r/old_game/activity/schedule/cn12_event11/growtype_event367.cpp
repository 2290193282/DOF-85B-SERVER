#include "growtype_event367.h"

namespace event11_growtype367 {

Decision MakeClaimIntent(const Campaign& campaign, int64_t now,
                         const Session& session, const Snapshot& state,
                         ClaimIntent* result) {
    // Freeze the audited packed-PVF contract for this candidate. A future
    // changed rule needs an explicit contract update, not silent broadening.
    if (!result || !campaign.id || campaign.begins_at >= campaign.ends_at_exclusive ||
        campaign.rule.job != 4 || campaign.rule.minimum_level != 40 ||
        campaign.rule.reward_item_id != 10003839u ||
        (campaign.scope != kAccountScope && campaign.scope != kCharacterScope)) return kBadConfiguration;
    if (!campaign.enabled || now < campaign.begins_at || now >= campaign.ends_at_exclusive)
        return kOutsideSchedule;
    if (!session.account_id || !session.character_id || !session.inventory_ready)
        return kSessionNotReady;
    if (session.job != campaign.rule.job) return kWrongJob;
    if (session.level < campaign.rule.minimum_level) return kLevelTooLow;
    if (session.special_channel || session.integrated_channel) return kChannelRestricted;
    if (!state.loaded) return kStateNotLoaded;
    const uint32_t claim_character_id = campaign.scope == kAccountScope ? 0u : session.character_id;
    if (state.account_id != session.account_id || state.campaign_id != campaign.id ||
        state.scope != campaign.scope || state.claim_character_id != claim_character_id)
        return kStateIdentityMismatch;
    if (state.state == kReserved) return kClaimInFlight;
    if (state.state == kCommitted) return kAlreadyClaimed;
    if (state.state != kUnclaimed) return kStateNotLoaded;
    if (state.version > UINT64_MAX - 2u) return kStateNotLoaded;
    ClaimIntent candidate = {campaign.id, session.account_id, session.character_id,
                             state.version, campaign.rule.reward_item_id, 1u,
                             campaign.scope, claim_character_id, 0u, 0u};
    *result = candidate;
    return kEligible;
}

bool BindReservation(const ClaimIntent& intent, const ReserveProof& proof,
                     ClaimIntent* output) {
    if (!output || !intent.campaign_id || !intent.account_id || !intent.character_id ||
        intent.reservation_token || intent.reserved_version ||
        intent.expected_version > UINT64_MAX - 2u ||
        (intent.scope != kAccountScope && intent.scope != kCharacterScope) ||
        intent.claim_character_id != (intent.scope == kAccountScope ? 0u : intent.character_id) ||
        !proof.reservation_commit_ack || !proof.reservation_token ||
        proof.campaign_id != intent.campaign_id || proof.account_id != intent.account_id ||
        proof.character_id != intent.character_id || proof.scope != intent.scope ||
        proof.claim_character_id != intent.claim_character_id ||
        proof.expected_version != intent.expected_version ||
        proof.reserved_version != intent.expected_version + 1u) return false;
    ClaimIntent candidate = intent;
    candidate.reservation_token = proof.reservation_token;
    candidate.reserved_version = proof.reserved_version;
    *output = candidate;
    return true;
}

bool VerifyCommitProof(const ClaimIntent& intent, const CommitProof& proof) {
    return intent.campaign_id && intent.account_id && intent.character_id &&
           (intent.scope == kAccountScope || intent.scope == kCharacterScope) &&
           intent.claim_character_id == (intent.scope == kAccountScope ? 0u : intent.character_id) &&
           intent.expected_version <= UINT64_MAX - 2u && intent.reservation_token &&
           intent.reserved_version == intent.expected_version + 1u &&
           intent.reward_item_id == 10003839u && intent.reward_count == 1u &&
           proof.claim_token == intent.reservation_token &&
           proof.scope == intent.scope && proof.claim_character_id == intent.claim_character_id &&
           proof.reserved_version == intent.reserved_version &&
           proof.committed_version == intent.reserved_version + 1u &&
           proof.item_persistence_ack && proof.claimed_state_commit_ack &&
           proof.campaign_id == intent.campaign_id && proof.account_id == intent.account_id &&
           proof.character_id == intent.character_id &&
           proof.reward_item_id == intent.reward_item_id &&
           proof.reward_count == intent.reward_count;
}

bool BuildFailureBody(uint8_t error, Body* output) {
    // Error meanings are not guessed; the target handler recognizes only this
    // set. Until localized meanings are recovered, the owner may use generic1.
    if (!output || (error != 1u && error != 14u && error != 18u && error != 19u && error != 23u))
        return false;
    Body candidate = {1u, kCommand, {0u, error}, 2u};
    *output = candidate;
    return true;
}

bool BuildClaimedBody(bool claimed, Body* output) {
    if (!output) return false;
    // 1 = already received, NOT enabled. The UI permits claiming only at0.
    Body candidate = {0u, kNotification, {static_cast<uint8_t>(claimed ? 1u : 0u), 0u}, 1u};
    *output = candidate;
    return true;
}

bool BuildCommittedSuccess(const ClaimIntent& intent, const CommitProof& proof,
                           SuccessBundle* output) {
    if (!output || !VerifyCommitProof(intent, proof)) return false;
    SuccessBundle candidate = {{0u, kNotification, {1u, 0u}, 1u},
                               {1u, kCommand, {1u, 0u}, 1u}};
    *output = candidate;
    return true;
}

} // namespace event11_growtype367
