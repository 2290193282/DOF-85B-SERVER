#include "old_data/db/event/minority_event_db_contract.h"

#include <limits.h>
#include <string.h>

namespace minority_event_db {

namespace {

bool IsSupportedPhase(uint8_t phase) {
    return phase == kPhasePrepare || phase == kPhaseVoting ||
           phase == kPhaseResult;
}

bool IsKnownResult(uint8_t result) {
    return result <= kResultNotQualified ||
           result == kResultDatabaseFailure;
}

}  // namespace

bool IsOperationCommandPair(uint8_t operation, uint16_t command_id) {
    return (operation == kOperationDetailResult &&
            command_id == kCommandDetailResult) ||
           (operation == kOperationRequestQuestion &&
            command_id == kCommandRequestQuestion) ||
           (operation == kOperationQuestionAnswer &&
            command_id == kCommandQuestionAnswer) ||
           (operation == kOperationRequireReward &&
            command_id == kCommandRequireReward);
}

bool IsStateNotificationOperation(uint8_t operation,
                                  uint16_t command_id) {
    return operation == kOperationStateNotification && command_id == 0u;
}

bool IsValidRequest(const Request& request, int routed_user_idx) {
    const MessageHeader& header = request.header;
    if (header.magic != kMessageMagic ||
        header.version != kMessageVersion ||
        (!IsOperationCommandPair(header.operation, header.command_id) &&
         !IsStateNotificationOperation(header.operation,
                                       header.command_id)) ||
        header.reserved0 != 0u || header.reserved1 != 0u ||
        header.operation_token == 0u || header.server_group < 0 ||
        header.server_group >= kMaximumServerGroupCount ||
        header.owner_user_idx < 0 ||
        header.owner_user_idx != routed_user_idx ||
        header.account_id == 0u || header.charac_no == 0u ||
        header.login_time == 0u || header.login_tick == 0u ||
        request.reserved[0] != 0u || request.reserved[1] != 0u) {
        return false;
    }
    if (header.operation != kOperationQuestionAnswer &&
        (request.question_sequence != 0u ||
         request.selected_choice != 0u)) {
        return false;
    }
    return true;
}

bool IsValidResultEnvelope(const Result& result) {
    const MessageHeader& header = result.header;
    if (header.magic != kMessageMagic ||
        header.version != kMessageVersion ||
        (!IsOperationCommandPair(header.operation, header.command_id) &&
         !IsStateNotificationOperation(header.operation,
                                       header.command_id)) ||
        header.reserved0 != 0u || header.reserved1 != 0u ||
        header.operation_token == 0u || header.server_group < 0 ||
        header.server_group >= kMaximumServerGroupCount ||
        header.owner_user_idx < 0 || header.account_id == 0u ||
        header.charac_no == 0u || header.login_time == 0u ||
        header.login_tick == 0u || !IsKnownResult(result.result) ||
        result.reserved[0] != 0u ||
        result.reserved[1] != 0u || result.duplicate_replay > 1u ||
        result.already_delivered > 1u) {
        return false;
    }
    if (header.operation != kOperationQuestionAnswer &&
        result.selected_choice != 0u) {
        return false;
    }
    if (result.result != kResultSuccess) {
        return true;
    }
    if (!IsSupportedPhase(result.phase) || result.round_id == 0u ||
        result.answered_question_count > kQuestionCount ||
        result.reward_progress > kQuestionCount ||
        result.result_code > kClientStateNotParticipated) {
        return false;
    }
    if (header.operation == kOperationRequestQuestion) {
        if (result.phase != kPhaseVoting ||
            result.question_sequence >= kQuestionCount) {
            return false;
        }
        QuestionSnapshot question;
        memset(&question, 0, sizeof(question));
        question.question_sequence = result.question_sequence;
        question.question_id = result.question_id;
        for (int index = 0; index < kSelectionCount; ++index) {
            question.selection_ids[index] =
                result.question_selection_ids[index];
        }
        return FindSelectionIndex(question,
                                  question.selection_ids[0]) == 0 &&
               question.selection_ids[0] != question.selection_ids[1] &&
               question.selection_ids[0] != question.selection_ids[2] &&
               question.selection_ids[1] != question.selection_ids[2];
    }
    if (header.operation == kOperationQuestionAnswer &&
        (result.question_sequence >= kQuestionCount ||
         (result.phase != kPhaseVoting && result.phase != kPhaseResult))) {
        return false;
    }
    if (header.operation == kOperationDetailResult) {
        if (result.phase != kPhaseResult) return false;
        for (int question = 0; question < kQuestionCount; ++question) {
            const DetailRow& row = result.detail[question];
            if (row.reserved != 0u ||
                row.player_selection_ordinal > kSelectionCount ||
                row.minority_selection_ordinal > kSelectionCount ||
                row.raw_vote_ratios[0] > 10000u ||
                row.raw_vote_ratios[1] > 10000u ||
                row.raw_vote_ratios[2] > 10000u ||
                row.selection_ids[0] == row.selection_ids[1] ||
                row.selection_ids[0] == row.selection_ids[2] ||
                row.selection_ids[1] == row.selection_ids[2]) {
                return false;
            }
        }
    }
    if (header.operation == kOperationRequireReward &&
        (result.phase != kPhaseResult || result.delivery_key == 0u ||
         result.reward_item_id == 0u || result.reward_item_count == 0u)) {
        return false;
    }
    return true;
}

void InitializeResult(const Request& request, Result* result) {
    if (!result) return;
    memset(result, 0, sizeof(*result));
    result->header = request.header;
    result->result = kResultDatabaseFailure;
    result->question_sequence = request.question_sequence;
    result->selected_choice = request.selected_choice;
}

bool IsValidScheduleControlRequest(
    const ScheduleControlRequest& request) {
    if (request.magic != kScheduleControlMagic ||
        request.version != kMessageVersion || request.reserved0 != 0u ||
        request.server_group < 0 ||
        request.server_group >= kMaximumServerGroupCount ||
        request.reserved1 != 0u || request.schedule_id == 0u ||
        request.event_round == 0u || request.reserved2 != 0u ||
        request.reserved3 != 0u || request.random_seed == 0u ||
        request.reward_item_id == 0u ||
        request.reward_item_count == 0u ||
        request.reward_stipulation == 0u ||
        request.reward_stipulation > kQuestionCount ||
        request.prepare_at == 0u ||
        request.prepare_at >= request.voting_at ||
        request.voting_at >= request.result_at ||
        request.reserved[0] != 0u || request.reserved[1] != 0u) {
        return false;
    }
    return ValidateQuestionSet(request.questions);
}

bool IsValidScheduleControlResult(
    const ScheduleControlResult& result) {
    if (result.magic != kScheduleControlMagic ||
        result.version != kMessageVersion ||
        result.changed > 1u || result.server_group < 0 ||
        result.server_group >= kMaximumServerGroupCount ||
        result.schedule_id == 0u || result.reserved0 != 0u ||
        result.reserved[0] != 0u || result.reserved[1] != 0u ||
        !IsKnownResult(result.result)) {
        return false;
    }
    if (result.result != kResultSuccess) {
        return result.changed == 0u;
    }
    return result.round_id != 0u &&
           IsSupportedPhase(result.phase) && result.event_round != 0u;
}

void InitializeScheduleControlResult(
    const ScheduleControlRequest& request,
    ScheduleControlResult* result) {
    if (!result) return;
    memset(result, 0, sizeof(*result));
    result->magic = kScheduleControlMagic;
    result->version = kMessageVersion;
    result->result = kResultDatabaseFailure;
    result->server_group = request.server_group;
    result->schedule_id = request.schedule_id;
    result->event_round = request.event_round;
}

bool ValidateQuestionSet(
    const QuestionSnapshot questions[kQuestionCount]) {
    if (!questions) return false;
    for (int sequence = 0; sequence < kQuestionCount; ++sequence) {
        const QuestionSnapshot& question = questions[sequence];
        if (question.question_sequence != sequence ||
            question.reserved != 0u ||
            question.selection_ids[0] == question.selection_ids[1] ||
            question.selection_ids[0] == question.selection_ids[2] ||
            question.selection_ids[1] == question.selection_ids[2]) {
            return false;
        }
    }
    return true;
}

int FindSelectionIndex(const QuestionSnapshot& question,
                       uint16_t selected_choice) {
    for (int index = 0; index < kSelectionCount; ++index) {
        if (question.selection_ids[index] == selected_choice) return index;
    }
    return -1;
}

uint8_t FindMinorityOrdinal(const uint64_t votes[kSelectionCount]) {
    if (!votes) return 0u;
    uint64_t minimum_positive = UINT64_MAX;
    int minority_index = -1;
    for (int index = 0; index < kSelectionCount; ++index) {
        if (votes[index] != 0u && votes[index] < minimum_positive) {
            minimum_positive = votes[index];
            minority_index = index;
        }
    }
    return minority_index < 0
               ? 0u
               : static_cast<uint8_t>(minority_index + 1);
}

bool ComputeVoteRatios(const uint64_t votes[kSelectionCount],
                       uint32_t ratios[kSelectionCount]) {
    if (!votes || !ratios) return false;
    uint64_t total = 0u;
    for (int index = 0; index < kSelectionCount; ++index) {
        if (votes[index] > UINT_MAX) return false;
        total += votes[index];
    }
    for (int index = 0; index < kSelectionCount; ++index) {
        ratios[index] = total == 0u
            ? 0u
            : static_cast<uint32_t>(votes[index] * 10000u / total);
    }
    return true;
}

bool BuildDetailRows(
    const QuestionSnapshot questions[kQuestionCount],
    const VoteSnapshot& votes,
    const AnswerSnapshot& player_answers,
    DetailRow output[kQuestionCount]) {
    if (!output || !ValidateQuestionSet(questions) ||
        player_answers.answered_question_count > kQuestionCount ||
        player_answers.reserved != 0u) {
        return false;
    }
    DetailRow candidate[kQuestionCount];
    memset(candidate, 0, sizeof(candidate));
    for (int sequence = 0; sequence < kQuestionCount; ++sequence) {
        candidate[sequence].question_id =
            questions[sequence].question_id;
        for (int selection = 0; selection < kSelectionCount; ++selection) {
            candidate[sequence].selection_ids[selection] =
                questions[sequence].selection_ids[selection];
        }
        if (!ComputeVoteRatios(votes.votes[sequence],
                               candidate[sequence].raw_vote_ratios)) {
            return false;
        }
        candidate[sequence].minority_selection_ordinal =
            FindMinorityOrdinal(votes.votes[sequence]);
        const uint16_t selected = player_answers.selected_choices[sequence];
        if (selected != kNoSelection) {
            const int selected_index =
                FindSelectionIndex(questions[sequence], selected);
            if (selected_index < 0) return false;
            candidate[sequence].player_selection_ordinal =
                static_cast<uint8_t>(selected_index + 1);
        }
    }
    memcpy(output, candidate, sizeof(candidate));
    return true;
}

uint8_t ComputeRewardProgress(
    const QuestionSnapshot questions[kQuestionCount],
    const VoteSnapshot& votes,
    const AnswerSnapshot& player_answers) {
    if (!ValidateQuestionSet(questions) ||
        player_answers.answered_question_count > kQuestionCount ||
        player_answers.reserved != 0u) {
        return 0u;
    }
    uint8_t progress = 0u;
    for (int sequence = 0; sequence < kQuestionCount; ++sequence) {
        const uint16_t selected = player_answers.selected_choices[sequence];
        if (selected == kNoSelection) continue;
        const int selected_index =
            FindSelectionIndex(questions[sequence], selected);
        if (selected_index < 0) return 0u;
        if (static_cast<uint8_t>(selected_index + 1) ==
            FindMinorityOrdinal(votes.votes[sequence])) {
            ++progress;
        }
    }
    return progress;
}

uint8_t BuildClientResultState(uint8_t answered_question_count,
                               uint8_t reward_progress,
                               uint8_t reward_stipulation,
                               bool reward_claimed) {
    if (answered_question_count == 0u) {
        return static_cast<uint8_t>(kClientStateNotParticipated);
    }
    if (reward_stipulation == 0u ||
        reward_progress < reward_stipulation) {
        return static_cast<uint8_t>(kClientStateNotQualified);
    }
    return static_cast<uint8_t>(
        reward_claimed ? kClientStateQualifiedClaimed
                       : kClientStateQualifiedUnclaimed);
}

}  // namespace minority_event_db
