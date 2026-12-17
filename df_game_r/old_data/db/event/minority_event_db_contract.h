#ifndef OLDSRV_OLD_DATA_DB_EVENT_MINORITY_EVENT_DB_CONTRACT_H_
#define OLDSRV_OLD_DATA_DB_EVENT_MINORITY_EVENT_DB_CONTRACT_H_

#include <stdint.h>

namespace minority_event_db {

enum {
    kTaiwanInnerCode = 34,
    kMessageMagic = 0x59524e4du,  // "MNRY"
    kMessageVersion = 1,
    kMaximumServerGroupCount = 18,
    kQuestionCount = 5,
    kSelectionCount = 3,
    kCommandDetailResult = 564,
    kCommandRequestQuestion = 565,
    kCommandQuestionAnswer = 566,
    kCommandRequireReward = 567,
    kScheduleControlMagic = 0x4843534du,  // "MSCH"
};

enum Operation {
    kOperationDetailResult = 1,
    kOperationRequestQuestion = 2,
    kOperationQuestionAnswer = 3,
    kOperationRequireReward = 4,
    // Internal-only refresh used after a durable phase transition.  It has no
    // client command registration and emits only NOTI490.
    kOperationStateNotification = 5,
};

enum ResultCode {
    kResultSuccess = 0,
    kResultInvalidRequest = 1,
    kResultNotOpen = 2,
    kResultWrongPhase = 3,
    kResultIdentityMismatch = 4,
    kResultInvalidSequence = 5,
    kResultInvalidSelection = 6,
    kResultConflictingReplay = 7,
    kResultQuestionsComplete = 8,
    kResultNotQualified = 9,
    kResultDatabaseFailure = 255,
};

enum EventPhase {
    kPhasePrepare = 1,
    kPhaseVoting = 2,
    kPhaseResult = 3,
};

// Client NOTI490 phase-3 result states recovered from the target executable's
// decoded diagnostics and UI setters.  These are wire values, not DB errors.
enum ClientResultState {
    kClientStateNoReward = 0,
    kClientStateQualifiedUnclaimed = 1,
    kClientStateQualifiedClaimed = 2,
    kClientStateNotQualified = 3,
    kClientStateNotParticipated = 4,
};

const uint16_t kNoSelection = 0xffffu;

#pragma pack(push, 4)

// Pointer-free identity envelope shared by FEATURE_DB_Q and DISPATCH_Q.
// login_time/login_tick prevent a recycled UID from accepting a late result.
struct MessageHeader {
    uint32_t magic;
    uint16_t version;
    uint8_t operation;
    uint8_t reserved0;
    uint64_t operation_token;
    int32_t server_group;
    int32_t owner_user_idx;
    uint32_t account_id;
    uint32_t charac_no;
    uint32_t login_time;
    uint32_t login_tick;
    uint16_t command_id;
    uint16_t reserved1;
};

struct Request {
    MessageHeader header;
    uint16_t question_sequence;
    uint16_t selected_choice;
    uint32_t reserved[2];
};

struct DetailRow {
    uint16_t question_id;
    uint16_t selection_ids[kSelectionCount];
    uint32_t raw_vote_ratios[kSelectionCount];
    uint8_t player_selection_ordinal;
    uint8_t minority_selection_ordinal;
    uint16_t reserved;
};

struct Result {
    MessageHeader header;
    uint8_t result;
    uint8_t phase;
    uint8_t event_round;
    // Official client enum ClientResultState (0..4).
    uint8_t result_code;
    uint8_t reward_progress;
    uint8_t answered_question_count;
    uint8_t duplicate_replay;
    uint8_t already_delivered;
    uint16_t question_sequence;
    uint16_t question_id;
    uint16_t question_selection_ids[kSelectionCount];
    // Echoed for CMD566 so the dispatch owner can bind a result to the exact
    // answer payload in addition to the non-reusable operation token.
    uint16_t selected_choice;
    uint64_t round_id;
    uint64_t delivery_key;
    uint32_t reward_item_id;
    uint32_t reward_item_count;
    DetailRow detail[kQuestionCount];
    uint32_t reserved[2];
};

struct QuestionSnapshot {
    uint16_t question_sequence;
    uint16_t question_id;
    uint16_t selection_ids[kSelectionCount];
    uint16_t reserved;
};

struct AnswerSnapshot {
    uint16_t selected_choices[kQuestionCount];
    uint8_t answered_question_count;
    uint8_t reserved;
};

struct VoteSnapshot {
    uint64_t votes[kQuestionCount][kSelectionCount];
};

// Periodic game-thread schedule owner -> FEATURE_DB worker publication.
// The five selected questions and reward fields are immutable snapshots.
struct ScheduleControlRequest {
    uint32_t magic;
    uint16_t version;
    uint16_t reserved0;
    int32_t server_group;
    uint32_t reserved1;
    uint64_t schedule_id;
    uint8_t event_round;
    uint8_t reserved2;
    uint16_t reserved3;
    uint32_t random_seed;
    uint32_t reward_item_id;
    uint32_t reward_item_count;
    uint32_t reward_stipulation;
    uint64_t prepare_at;
    uint64_t voting_at;
    uint64_t result_at;
    QuestionSnapshot questions[kQuestionCount];
    uint32_t reserved[2];
};

struct ScheduleControlResult {
    uint32_t magic;
    uint16_t version;
    uint8_t result;
    uint8_t changed;
    int32_t server_group;
    uint64_t schedule_id;
    uint64_t round_id;
    uint8_t phase;
    uint8_t event_round;
    uint16_t reserved0;
    uint32_t reserved[2];
};

#pragma pack(pop)

static_assert(sizeof(MessageHeader) == 44u,
              "minority event identity header ABI changed");
static_assert(sizeof(Request) == 56u,
              "minority event request ABI changed");
static_assert(sizeof(DetailRow) == 24u,
              "minority event detail row ABI changed");
static_assert(sizeof(Result) == 216u,
              "minority event result ABI changed");
static_assert(sizeof(QuestionSnapshot) == 12u,
              "minority event question snapshot ABI changed");
static_assert(sizeof(ScheduleControlRequest) == 136u,
              "minority event schedule request ABI changed");
static_assert(sizeof(ScheduleControlResult) == 40u,
              "minority event schedule result ABI changed");

bool IsOperationCommandPair(uint8_t operation, uint16_t command_id);
bool IsStateNotificationOperation(uint8_t operation,
                                  uint16_t command_id);
bool IsValidRequest(const Request& request, int routed_user_idx);
bool IsValidResultEnvelope(const Result& result);
void InitializeResult(const Request& request, Result* result);

bool IsValidScheduleControlRequest(
    const ScheduleControlRequest& request);
bool IsValidScheduleControlResult(
    const ScheduleControlResult& result);
void InitializeScheduleControlResult(
    const ScheduleControlRequest& request,
    ScheduleControlResult* result);

bool ValidateQuestionSet(
    const QuestionSnapshot questions[kQuestionCount]);
int FindSelectionIndex(const QuestionSnapshot& question,
                       uint16_t selected_choice);
uint8_t FindMinorityOrdinal(
    const uint64_t votes[kSelectionCount]);
bool ComputeVoteRatios(const uint64_t votes[kSelectionCount],
                       uint32_t ratios[kSelectionCount]);
bool BuildDetailRows(
    const QuestionSnapshot questions[kQuestionCount],
    const VoteSnapshot& votes,
    const AnswerSnapshot& player_answers,
    DetailRow output[kQuestionCount]);
uint8_t ComputeRewardProgress(
    const QuestionSnapshot questions[kQuestionCount],
    const VoteSnapshot& votes,
    const AnswerSnapshot& player_answers);
uint8_t BuildClientResultState(uint8_t answered_question_count,
                               uint8_t reward_progress,
                               uint8_t reward_stipulation,
                               bool reward_claimed);

}  // namespace minority_event_db

#endif  // OLDSRV_OLD_DATA_DB_EVENT_MINORITY_EVENT_DB_CONTRACT_H_
