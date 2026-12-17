#ifndef OLDSRV_OLD_GAME_ACTIVITY_MINORITY_MINORITY_EVENT_STATE_H_
#define OLDSRV_OLD_GAME_ACTIVITY_MINORITY_MINORITY_EVENT_STATE_H_

#include <stdint.h>

#include <map>
#include <vector>

#include "old_data/PVF/event/minority_event_script.h"

namespace activity {
namespace minority {

enum {
    MINORITY_EVENT_QUESTION_COUNT = 5,
    MINORITY_EVENT_OFFER_SELECTION_COUNT = 3,
};

enum EventPhase {
    EVENT_PHASE_PREPARE = 1,
    EVENT_PHASE_VOTING = 2,
    EVENT_PHASE_RESULT = 3,
};

enum OperationResult {
    OPERATION_OK = 0,
    OPERATION_NOT_READY = 1,
    OPERATION_INVALID_SEQUENCE = 2,
    OPERATION_INVALID_SELECTION = 3,
    OPERATION_CONFLICTING_RETRY = 4,
    OPERATION_QUESTIONS_COMPLETE = 5,
    OPERATION_NOT_QUALIFIED = 6,
    OPERATION_REWARD_ALREADY_CLAIMED = 7,
    OPERATION_REWARD_PENDING = 8,
};

struct UserKey {
    UserKey();
    UserKey(uint32_t account, uint32_t character);

    bool operator<(const UserKey& other) const;
    bool operator==(const UserKey& other) const;

    uint32_t account_id;
    uint32_t charac_no;
};

struct QuestionOffer {
    QuestionOffer();

    uint16_t question_sequence;
    uint16_t sub_question_id;
    uint16_t selection_ids[MINORITY_EVENT_OFFER_SELECTION_COUNT];
};

struct QuestionResultSnapshot {
    QuestionResultSnapshot();

    QuestionOffer offer;
    uint32_t vote_counts[MINORITY_EVENT_OFFER_SELECTION_COUNT];
    uint32_t raw_vote_ratios[MINORITY_EVENT_OFFER_SELECTION_COUNT];
};

struct UserStateSnapshot {
    UserStateSnapshot();

    uint8_t phase;
    uint8_t event_round;
    uint8_t result_code;
    uint8_t reward_progress;
    uint16_t answered_question_count;
    bool reward_claimed;
};

struct UserDetailSnapshot {
    UserDetailSnapshot();

    std::vector<QuestionResultSnapshot> questions;
    uint8_t player_selection_ordinals[MINORITY_EVENT_QUESTION_COUNT];
    uint8_t minority_selection_ordinals[MINORITY_EVENT_QUESTION_COUNT];
};

class MinorityEventState {
public:
    MinorityEventState();

    // Builds all five shared offers before publishing a new round.  A bad PVF
    // leaves the previous state untouched.
    bool BeginRound(const pvf::minority::MinorityEventScript& script,
                    uint8_t event_round,
                    uint32_t random_seed);

    // Only PREPARE -> VOTING -> RESULT is accepted.  Entering RESULT freezes
    // the vote set and computes every user's reward progress exactly once.
    bool SetPhase(uint8_t phase);

    OperationResult RequestQuestion(const UserKey& user,
                                    QuestionOffer* offer);
    OperationResult SubmitAnswer(const UserKey& user,
                                 uint16_t question_sequence,
                                 uint16_t selected_choice,
                                 bool* duplicate_retry);

    bool GetState(const UserKey& user, UserStateSnapshot* state) const;
    bool GetDetail(const UserKey& user, UserDetailSnapshot* detail) const;

    // Reward delivery is a prepare/commit saga.  The caller must durably own
    // the token before granting the item; failure may cancel the same token.
    OperationResult PrepareRewardClaim(const UserKey& user,
                                       uint32_t* claim_token);
    bool CommitRewardClaim(const UserKey& user, uint32_t claim_token);
    bool CancelRewardClaim(const UserKey& user, uint32_t claim_token);

    uint8_t phase() const { return phase_; }
    uint8_t event_round() const { return event_round_; }
    uint32_t reward_item_id() const { return reward_item_id_; }
    uint32_t reward_item_count() const { return reward_item_count_; }
    uint32_t reward_stipulation() const { return reward_stipulation_; }
    const std::vector<QuestionOffer>& offers() const { return offers_; }

private:
    struct UserProgress {
        UserProgress();

        uint16_t selected_choices[MINORITY_EVENT_QUESTION_COUNT];
        uint16_t answered_question_count;
        uint8_t reward_progress;
        bool score_finalized;
        bool reward_claimed;
        uint32_t pending_claim_token;
        uint32_t committed_claim_token;
    };

    typedef std::map<UserKey, UserProgress> UserProgressMap;

    static bool OfferContains(const QuestionOffer& offer,
                              uint16_t selected_choice);
    static int OfferSelectionIndex(const QuestionOffer& offer,
                                   uint16_t selected_choice);
    static uint32_t NextRandom(uint32_t* state);
    static bool BuildOffers(
        const pvf::minority::MinorityEventScript& script,
        uint32_t random_seed,
        std::vector<QuestionOffer>* offers);

    void FinalizeResults();
    static int FindMinoritySelectionIndex(
        const QuestionResultSnapshot& result);
    uint32_t NextClaimToken();

    uint8_t phase_;
    uint8_t event_round_;
    uint32_t reward_item_id_;
    uint32_t reward_item_count_;
    uint32_t reward_stipulation_;
    uint32_t next_claim_token_;
    std::vector<QuestionOffer> offers_;
    std::vector<QuestionResultSnapshot> results_;
    UserProgressMap users_;
};

}  // namespace minority
}  // namespace activity

#endif  // OLDSRV_OLD_GAME_ACTIVITY_MINORITY_MINORITY_EVENT_STATE_H_
