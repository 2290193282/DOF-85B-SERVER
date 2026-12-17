#include "old_game/activity/minority/minority_event_state.h"

#include <limits.h>
#include <string.h>

#include <algorithm>
#include <vector>

namespace activity {
namespace minority {
namespace {

const uint16_t kNoSelection = 0xffffu;

}  // namespace

UserKey::UserKey() : account_id(0), charac_no(0) {}

UserKey::UserKey(uint32_t account, uint32_t character)
    : account_id(account), charac_no(character) {}

bool UserKey::operator<(const UserKey& other) const {
    return account_id < other.account_id ||
           (account_id == other.account_id && charac_no < other.charac_no);
}

bool UserKey::operator==(const UserKey& other) const {
    return account_id == other.account_id && charac_no == other.charac_no;
}

QuestionOffer::QuestionOffer()
    : question_sequence(0), sub_question_id(0), selection_ids() {
    for (int index = 0; index < MINORITY_EVENT_OFFER_SELECTION_COUNT;
         ++index) {
        selection_ids[index] = 0;
    }
}

QuestionResultSnapshot::QuestionResultSnapshot()
    : offer(), vote_counts(), raw_vote_ratios() {
    for (int index = 0; index < MINORITY_EVENT_OFFER_SELECTION_COUNT;
         ++index) {
        vote_counts[index] = 0;
        raw_vote_ratios[index] = 0;
    }
}

UserStateSnapshot::UserStateSnapshot()
    : phase(EVENT_PHASE_PREPARE),
      event_round(0),
      result_code(0),
      reward_progress(0),
      answered_question_count(0),
      reward_claimed(false) {}

UserDetailSnapshot::UserDetailSnapshot()
    : questions(),
      player_selection_ordinals(),
      minority_selection_ordinals() {
    for (int index = 0; index < MINORITY_EVENT_QUESTION_COUNT; ++index) {
        player_selection_ordinals[index] = 0u;
        minority_selection_ordinals[index] = 0u;
    }
}

MinorityEventState::UserProgress::UserProgress()
    : selected_choices(),
      answered_question_count(0),
      reward_progress(0),
      score_finalized(false),
      reward_claimed(false),
      pending_claim_token(0),
      committed_claim_token(0) {
    for (int index = 0; index < MINORITY_EVENT_QUESTION_COUNT; ++index) {
        selected_choices[index] = kNoSelection;
    }
}

MinorityEventState::MinorityEventState()
    : phase_(EVENT_PHASE_PREPARE),
      event_round_(0),
      reward_item_id_(0),
      reward_item_count_(0),
      reward_stipulation_(0),
      next_claim_token_(1),
      offers_(),
      results_(),
      users_() {}

uint32_t MinorityEventState::NextRandom(uint32_t* state) {
    uint32_t value = state ? *state : 0u;
    if (value == 0u) {
        value = 0x9e3779b9u;
    }
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    if (state) {
        *state = value;
    }
    return value;
}

bool MinorityEventState::BuildOffers(
    const pvf::minority::MinorityEventScript& script,
    uint32_t random_seed,
    std::vector<QuestionOffer>* offers) {
    if (!offers ||
        script.sub_questions.size() < MINORITY_EVENT_QUESTION_COUNT) {
        return false;
    }

    std::vector<uint16_t> sub_question_ids;
    for (size_t index = 0; index < script.sub_questions.size(); ++index) {
        const pvf::minority::SubQuestionDefinition& sub_question =
            script.sub_questions[index];
        if (sub_question.sub_question_id != index ||
            sub_question.selection_keys.size() <
                MINORITY_EVENT_OFFER_SELECTION_COUNT ||
            sub_question.selection_keys.size() >
                pvf::minority::MINORITY_EVENT_MAX_SELECTIONS) {
            return false;
        }
        sub_question_ids.push_back(sub_question.sub_question_id);
    }

    uint32_t random_state = random_seed;
    for (size_t remaining = sub_question_ids.size(); remaining > 1u;
         --remaining) {
        const size_t selected =
            static_cast<size_t>(NextRandom(&random_state)) % remaining;
        std::swap(sub_question_ids[selected],
                  sub_question_ids[remaining - 1u]);
    }

    std::vector<QuestionOffer> candidate;
    for (int sequence = 0; sequence < MINORITY_EVENT_QUESTION_COUNT;
         ++sequence) {
        QuestionOffer offer;
        offer.question_sequence = static_cast<uint16_t>(sequence);
        offer.sub_question_id =
            sub_question_ids[static_cast<size_t>(sequence)];
        const pvf::minority::SubQuestionDefinition& sub_question =
            script.sub_questions[offer.sub_question_id];

        std::vector<uint16_t> selection_ids;
        for (size_t selection = 0;
             selection < sub_question.selection_keys.size(); ++selection) {
            selection_ids.push_back(static_cast<uint16_t>(selection));
        }
        for (size_t remaining = selection_ids.size(); remaining > 1u;
             --remaining) {
            const size_t selected =
                static_cast<size_t>(NextRandom(&random_state)) % remaining;
            std::swap(selection_ids[selected],
                      selection_ids[remaining - 1u]);
        }
        for (int selected = 0;
             selected < MINORITY_EVENT_OFFER_SELECTION_COUNT; ++selected) {
            offer.selection_ids[selected] =
                selection_ids[static_cast<size_t>(selected)];
        }
        candidate.push_back(offer);
    }
    offers->swap(candidate);
    return true;
}

bool MinorityEventState::BeginRound(
    const pvf::minority::MinorityEventScript& script,
    uint8_t event_round,
    uint32_t random_seed) {
    if (script.reward.item_id == 0u || script.reward.item_count == 0u ||
        script.reward.stipulation == 0u ||
        script.reward.stipulation > MINORITY_EVENT_QUESTION_COUNT) {
        return false;
    }

    std::vector<QuestionOffer> candidate_offers;
    if (!BuildOffers(script, random_seed, &candidate_offers)) {
        return false;
    }

    std::vector<QuestionResultSnapshot> candidate_results;
    for (std::vector<QuestionOffer>::const_iterator offer =
             candidate_offers.begin();
         offer != candidate_offers.end(); ++offer) {
        QuestionResultSnapshot result;
        result.offer = *offer;
        candidate_results.push_back(result);
    }

    phase_ = EVENT_PHASE_PREPARE;
    event_round_ = event_round;
    reward_item_id_ = script.reward.item_id;
    reward_item_count_ = script.reward.item_count;
    reward_stipulation_ = script.reward.stipulation;
    offers_.swap(candidate_offers);
    results_.swap(candidate_results);
    users_.clear();
    return true;
}

bool MinorityEventState::SetPhase(uint8_t phase) {
    if (phase == phase_) {
        return true;
    }
    if (phase_ == EVENT_PHASE_PREPARE && phase == EVENT_PHASE_VOTING) {
        phase_ = phase;
        return true;
    }
    if (phase_ == EVENT_PHASE_VOTING && phase == EVENT_PHASE_RESULT) {
        phase_ = phase;
        FinalizeResults();
        return true;
    }
    return false;
}

bool MinorityEventState::OfferContains(const QuestionOffer& offer,
                                       uint16_t selected_choice) {
    return OfferSelectionIndex(offer, selected_choice) >= 0;
}

int MinorityEventState::OfferSelectionIndex(const QuestionOffer& offer,
                                            uint16_t selected_choice) {
    for (int index = 0; index < MINORITY_EVENT_OFFER_SELECTION_COUNT;
         ++index) {
        if (offer.selection_ids[index] == selected_choice) {
            return index;
        }
    }
    return -1;
}

OperationResult MinorityEventState::RequestQuestion(const UserKey& user,
                                                     QuestionOffer* offer) {
    if (!offer || user.account_id == 0u || user.charac_no == 0u ||
        phase_ != EVENT_PHASE_VOTING ||
        offers_.size() != MINORITY_EVENT_QUESTION_COUNT) {
        return OPERATION_NOT_READY;
    }
    UserProgress& progress = users_[user];
    if (progress.answered_question_count >=
        MINORITY_EVENT_QUESTION_COUNT) {
        return OPERATION_QUESTIONS_COMPLETE;
    }
    *offer = offers_[progress.answered_question_count];
    return OPERATION_OK;
}

OperationResult MinorityEventState::SubmitAnswer(
    const UserKey& user,
    uint16_t question_sequence,
    uint16_t selected_choice,
    bool* duplicate_retry) {
    if (duplicate_retry) {
        *duplicate_retry = false;
    }
    if (user.account_id == 0u || user.charac_no == 0u ||
        phase_ != EVENT_PHASE_VOTING ||
        question_sequence >= MINORITY_EVENT_QUESTION_COUNT ||
        offers_.size() != MINORITY_EVENT_QUESTION_COUNT) {
        return OPERATION_NOT_READY;
    }

    UserProgress& progress = users_[user];
    if (question_sequence < progress.answered_question_count) {
        if (progress.selected_choices[question_sequence] == selected_choice) {
            if (duplicate_retry) {
                *duplicate_retry = true;
            }
            return OPERATION_OK;
        }
        return OPERATION_CONFLICTING_RETRY;
    }
    if (question_sequence != progress.answered_question_count) {
        return OPERATION_INVALID_SEQUENCE;
    }
    const QuestionOffer& offer = offers_[question_sequence];
    if (!OfferContains(offer, selected_choice)) {
        return OPERATION_INVALID_SELECTION;
    }
    progress.selected_choices[question_sequence] = selected_choice;
    ++progress.answered_question_count;
    return OPERATION_OK;
}

void MinorityEventState::FinalizeResults() {
    results_.clear();
    for (std::vector<QuestionOffer>::const_iterator offer = offers_.begin();
         offer != offers_.end(); ++offer) {
        QuestionResultSnapshot result;
        result.offer = *offer;
        results_.push_back(result);
    }

    for (UserProgressMap::const_iterator user = users_.begin();
         user != users_.end(); ++user) {
        for (int sequence = 0; sequence < MINORITY_EVENT_QUESTION_COUNT;
             ++sequence) {
            const uint16_t selected =
                user->second.selected_choices[sequence];
            if (selected == kNoSelection) {
                continue;
            }
            const int selection_index =
                OfferSelectionIndex(offers_[sequence], selected);
            if (selection_index >= 0) {
                ++results_[sequence].vote_counts[selection_index];
            }
        }
    }

    for (int sequence = 0; sequence < MINORITY_EVENT_QUESTION_COUNT;
         ++sequence) {
        uint64_t total_votes = 0u;
        for (int selection = 0;
             selection < MINORITY_EVENT_OFFER_SELECTION_COUNT; ++selection) {
            total_votes += results_[sequence].vote_counts[selection];
        }
        if (total_votes == 0u) {
            continue;
        }
        for (int selection = 0;
             selection < MINORITY_EVENT_OFFER_SELECTION_COUNT; ++selection) {
            results_[sequence].raw_vote_ratios[selection] =
                static_cast<uint32_t>(
                    static_cast<uint64_t>(
                        results_[sequence].vote_counts[selection]) *
                    10000u / total_votes);
        }
    }

    for (UserProgressMap::iterator user = users_.begin();
         user != users_.end(); ++user) {
        uint8_t reward_progress = 0u;
        for (int sequence = 0; sequence < MINORITY_EVENT_QUESTION_COUNT;
             ++sequence) {
            const uint16_t selected =
                user->second.selected_choices[sequence];
            const int selected_index =
                OfferSelectionIndex(offers_[sequence], selected);
            if (selected_index < 0) {
                continue;
            }
            if (selected_index ==
                FindMinoritySelectionIndex(results_[sequence])) {
                ++reward_progress;
            }
        }
        user->second.reward_progress = reward_progress;
        user->second.score_finalized = true;
    }
}

int MinorityEventState::FindMinoritySelectionIndex(
    const QuestionResultSnapshot& result) {
    uint32_t minimum_positive = UINT_MAX;
    int minority_index = -1;
    for (int selection = 0;
         selection < MINORITY_EVENT_OFFER_SELECTION_COUNT; ++selection) {
        const uint32_t count = result.vote_counts[selection];
        // A zero-vote option cannot reward a player.  Equal positive minima
        // are resolved to the first wire slot because CMD564 can encode only
        // one minority-selection ordinal.
        if (count != 0u && count < minimum_positive) {
            minimum_positive = count;
            minority_index = selection;
        }
    }
    return minority_index;
}

bool MinorityEventState::GetState(const UserKey& user,
                                  UserStateSnapshot* state) const {
    if (!state || user.account_id == 0u || user.charac_no == 0u) {
        return false;
    }
    UserStateSnapshot candidate;
    candidate.phase = phase_;
    candidate.event_round = event_round_;
    const UserProgressMap::const_iterator found = users_.find(user);
    if (found != users_.end()) {
        candidate.answered_question_count =
            found->second.answered_question_count;
        candidate.reward_progress = found->second.reward_progress;
        candidate.reward_claimed = found->second.reward_claimed;
        if (phase_ == EVENT_PHASE_RESULT) {
            if (found->second.answered_question_count == 0u) {
                candidate.result_code = 4u;
            } else if (found->second.reward_progress <
                       reward_stipulation_) {
                candidate.result_code = 3u;
            } else {
                candidate.result_code =
                    found->second.reward_claimed ? 2u : 1u;
            }
        }
    } else if (phase_ == EVENT_PHASE_RESULT) {
        candidate.result_code = 4u;
    }
    *state = candidate;
    return true;
}

bool MinorityEventState::GetDetail(const UserKey& user,
                                   UserDetailSnapshot* detail) const {
    if (!detail || user.account_id == 0u || user.charac_no == 0u ||
        phase_ != EVENT_PHASE_RESULT ||
        results_.size() != MINORITY_EVENT_QUESTION_COUNT) {
        return false;
    }
    UserDetailSnapshot candidate;
    candidate.questions = results_;
    for (int sequence = 0; sequence < MINORITY_EVENT_QUESTION_COUNT;
         ++sequence) {
        const int minority_index =
            FindMinoritySelectionIndex(results_[sequence]);
        candidate.minority_selection_ordinals[sequence] =
            minority_index < 0
                ? 0u
                : static_cast<uint8_t>(minority_index + 1);
    }
    const UserProgressMap::const_iterator found = users_.find(user);
    if (found != users_.end()) {
        for (int sequence = 0; sequence < MINORITY_EVENT_QUESTION_COUNT;
             ++sequence) {
            const uint16_t selected =
                found->second.selected_choices[sequence];
            const int selected_index =
                OfferSelectionIndex(offers_[sequence], selected);
            if (selected_index < 0) {
                continue;
            }
            candidate.player_selection_ordinals[sequence] =
                static_cast<uint8_t>(selected_index + 1);
        }
    }
    detail->questions.swap(candidate.questions);
    for (int index = 0; index < MINORITY_EVENT_QUESTION_COUNT; ++index) {
        detail->player_selection_ordinals[index] =
            candidate.player_selection_ordinals[index];
        detail->minority_selection_ordinals[index] =
            candidate.minority_selection_ordinals[index];
    }
    return true;
}

uint32_t MinorityEventState::NextClaimToken() {
    uint32_t token = next_claim_token_++;
    if (token == 0u) {
        token = next_claim_token_++;
    }
    if (next_claim_token_ == 0u) {
        ++next_claim_token_;
    }
    return token;
}

OperationResult MinorityEventState::PrepareRewardClaim(
    const UserKey& user,
    uint32_t* claim_token) {
    if (!claim_token || phase_ != EVENT_PHASE_RESULT) {
        return OPERATION_NOT_READY;
    }
    UserProgressMap::iterator found = users_.find(user);
    if (found == users_.end() || !found->second.score_finalized ||
        found->second.reward_progress < reward_stipulation_) {
        return OPERATION_NOT_QUALIFIED;
    }
    if (found->second.reward_claimed) {
        return OPERATION_REWARD_ALREADY_CLAIMED;
    }
    if (found->second.pending_claim_token != 0u) {
        return OPERATION_REWARD_PENDING;
    }
    found->second.pending_claim_token = NextClaimToken();
    *claim_token = found->second.pending_claim_token;
    return OPERATION_OK;
}

bool MinorityEventState::CommitRewardClaim(const UserKey& user,
                                           uint32_t claim_token) {
    UserProgressMap::iterator found = users_.find(user);
    if (found == users_.end() || claim_token == 0u) {
        return false;
    }
    if (found->second.reward_claimed) {
        return found->second.committed_claim_token == claim_token;
    }
    if (found->second.pending_claim_token != claim_token) {
        return false;
    }
    found->second.pending_claim_token = 0u;
    found->second.committed_claim_token = claim_token;
    found->second.reward_claimed = true;
    return true;
}

bool MinorityEventState::CancelRewardClaim(const UserKey& user,
                                           uint32_t claim_token) {
    UserProgressMap::iterator found = users_.find(user);
    if (found == users_.end() || claim_token == 0u ||
        found->second.reward_claimed ||
        found->second.pending_claim_token != claim_token) {
        return false;
    }
    found->second.pending_claim_token = 0u;
    return true;
}

}  // namespace minority
}  // namespace activity
