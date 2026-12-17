#include "old_data/db/event/db_minority_event.h"

#include <limits.h>
#include <string.h>

#include "common/manager/global_data.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"

namespace minority_event_db {
namespace {

const char kRoundTable[] = "minority_event_round";
const char kActiveRoundTable[] = "minority_event_active_round";
const char kQuestionTable[] = "minority_event_question";
const char kAnswerTable[] = "minority_event_answer";
const char kRewardClaimTable[] = "minority_event_reward_claim";
const char kMailTitle[] = "Minority Event Reward";
const unsigned long long kMailNamespace = 0xD340000000000000ULL;
const unsigned long long kMailPayloadMask = 0x000FFFFFFFFFFFFFULL;

struct RoundSnapshot {
    RoundSnapshot()
        : round_id(0ULL), event_round(0u), phase(0u), reward_item_id(0u),
          reward_item_count(0u), reward_stipulation(0u) {}

    unsigned long long round_id;
    uint8_t event_round;
    uint8_t phase;
    uint32_t reward_item_id;
    uint32_t reward_item_count;
    uint8_t reward_stipulation;
};

struct PublishedRoundSnapshot {
    PublishedRoundSnapshot()
        : round_id(0ULL), schedule_id(0ULL), prepare_at(0ULL),
          voting_at(0ULL), result_at(0ULL), random_seed(0u),
          reward_item_id(0u), reward_item_count(0u), event_round(0u),
          phase(0u), reward_stipulation(0u), reserved(0u) {}

    unsigned long long round_id;
    unsigned long long schedule_id;
    unsigned long long prepare_at;
    unsigned long long voting_at;
    unsigned long long result_at;
    uint32_t random_seed;
    uint32_t reward_item_id;
    uint32_t reward_item_count;
    uint8_t event_round;
    uint8_t phase;
    uint8_t reward_stipulation;
    uint8_t reserved;
};

struct StoredClaim {
    StoredClaim()
        : claim_id(0ULL), round_id(0ULL), server_group(0u), account_id(0u),
          charac_no(0u), reward_item_id(0u), reward_item_count(0u),
          reward_progress(0u), claim_state(0u), delivery_key(0ULL) {}

    unsigned long long claim_id;
    unsigned long long round_id;
    uint32_t server_group;
    uint32_t account_id;
    uint32_t charac_no;
    uint32_t reward_item_id;
    uint32_t reward_item_count;
    uint32_t reward_progress;
    uint32_t claim_state;
    unsigned long long delivery_key;
};

bool IsValidServerGroup(int server_group) {
    return server_group >= 0 &&
           server_group < kMaximumServerGroupCount;
}

MySQL* GetPartitionDatabase(int handle_index, int server_group) {
    DBMgr* const manager = GlobalData::s_db_mgr;
    if (!manager || !IsValidServerGroup(server_group)) return 0;
    const ENUM_DB_HANDLE_IDX handle =
        static_cast<ENUM_DB_HANDLE_IDX>(handle_index);
    const ENUM_SERVER_GROUP group =
        static_cast<ENUM_SERVER_GROUP>(server_group);
    return manager->isActiveGlobalDB()
               ? manager->GetDBHandleServerGroup(handle, group)
               : manager->GetDBHandle(handle, group);
}

bool Begin(MySQL* database) {
    return database && database->set_query("start transaction") &&
           database->exec(true);
}

void Rollback(MySQL* database) {
    if (database && database->set_query("rollback")) {
        (void)database->exec(true);
    }
}

bool Commit(MySQL* database) {
    return database && database->set_query("commit") &&
           database->exec(true);
}

bool CharacterBelongsToAccount(MySQL* database, const Request& request) {
    unsigned int charac_no = 0u;
    return database &&
           database->set_query(
               "seLect charac_no from charac_info where cn12_creation_ready=1 AND charac_no=%u and m_id=%u and delete_flag=0 limit 2",
               static_cast<unsigned int>(request.header.charac_no),
               static_cast<unsigned int>(request.header.account_id)) &&
           database->exec(true) && database->get_n_rows() == 1 &&
           database->fetch() && database->get_uint(0, charac_no) &&
           charac_no == request.header.charac_no;
}

bool LoadActiveRoundForUpdate(MySQL* database,
                              const Request& request,
                              uint8_t required_phase,
                              RoundSnapshot& round,
                              uint8_t& failure) {
    failure = kResultDatabaseFailure;
    if (!database ||
        !database->set_query(
            "seLect r.round_id,r.event_round,r.phase,r.reward_item_id,"
            "r.reward_item_count,r.reward_stipulation from %s a join %s r "
            "on r.round_id=a.round_id where a.server_group=%u and "
            "r.server_group=%u limit 2 for update",
            kActiveRoundTable, kRoundTable,
            static_cast<unsigned int>(request.header.server_group),
            static_cast<unsigned int>(request.header.server_group)) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() == 0) {
        failure = kResultNotOpen;
        return false;
    }
    unsigned int event_round = 0u;
    unsigned int phase = 0u;
    unsigned int reward_item_id = 0u;
    unsigned int reward_item_count = 0u;
    unsigned int reward_stipulation = 0u;
    if (database->get_n_rows() != 1 || !database->fetch() ||
        !database->get_ulonglong(0, round.round_id) ||
        !database->get_uint(1, event_round) ||
        !database->get_uint(2, phase) ||
        !database->get_uint(3, reward_item_id) ||
        !database->get_uint(4, reward_item_count) ||
        !database->get_uint(5, reward_stipulation) ||
        round.round_id == 0ULL || event_round > UCHAR_MAX ||
        phase < kPhasePrepare || phase > kPhaseResult ||
        reward_item_id == 0u || reward_item_count == 0u ||
        reward_stipulation == 0u ||
        reward_stipulation > kQuestionCount) {
        return false;
    }
    round.event_round = static_cast<uint8_t>(event_round);
    round.phase = static_cast<uint8_t>(phase);
    round.reward_item_id = reward_item_id;
    round.reward_item_count = reward_item_count;
    round.reward_stipulation =
        static_cast<uint8_t>(reward_stipulation);
    if (required_phase != 0u && round.phase != required_phase) {
        failure = kResultWrongPhase;
        return false;
    }
    return true;
}

bool LoadQuestionsForUpdate(
    MySQL* database,
    unsigned long long round_id,
    QuestionSnapshot questions[kQuestionCount]) {
    if (!database || !questions ||
        !database->set_query(
            "seLect question_sequence,question_id,selection_id_0,"
            "selection_id_1,selection_id_2 from %s where round_id=%llu "
            "order by question_sequence for update",
            kQuestionTable, round_id) ||
        !database->exec(true) ||
        database->get_n_rows() != kQuestionCount) {
        return false;
    }
    QuestionSnapshot candidate[kQuestionCount];
    memset(candidate, 0, sizeof(candidate));
    for (int sequence = 0; sequence < kQuestionCount; ++sequence) {
        unsigned int values[5] = {};
        if (!database->fetch()) return false;
        for (int field = 0; field < 5; ++field) {
            if (!database->get_uint(field, values[field]) ||
                values[field] > USHRT_MAX) {
                return false;
            }
        }
        candidate[sequence].question_sequence =
            static_cast<uint16_t>(values[0]);
        candidate[sequence].question_id =
            static_cast<uint16_t>(values[1]);
        candidate[sequence].selection_ids[0] =
            static_cast<uint16_t>(values[2]);
        candidate[sequence].selection_ids[1] =
            static_cast<uint16_t>(values[3]);
        candidate[sequence].selection_ids[2] =
            static_cast<uint16_t>(values[4]);
    }
    if (!ValidateQuestionSet(candidate)) return false;
    memcpy(questions, candidate, sizeof(candidate));
    return true;
}

bool LoadAnswersForUpdate(
    MySQL* database,
    const Request& request,
    unsigned long long round_id,
    const QuestionSnapshot questions[kQuestionCount],
    AnswerSnapshot& answers) {
    memset(&answers, 0, sizeof(answers));
    for (int sequence = 0; sequence < kQuestionCount; ++sequence) {
        answers.selected_choices[sequence] = kNoSelection;
    }
    if (!database ||
        !database->set_query(
            "seLect question_sequence,selected_choice,m_id from %s where "
            "round_id=%llu and charac_no=%u order by question_sequence "
            "for update",
            kAnswerTable, round_id,
            static_cast<unsigned int>(request.header.charac_no)) ||
        !database->exec(true) ||
        database->get_n_rows() > kQuestionCount) {
        return false;
    }
    const int row_count = database->get_n_rows();
    for (int row = 0; row < row_count; ++row) {
        unsigned int sequence = 0u;
        unsigned int selected_choice = 0u;
        unsigned int account_id = 0u;
        if (!database->fetch() ||
            !database->get_uint(0, sequence) ||
            !database->get_uint(1, selected_choice) ||
            !database->get_uint(2, account_id) ||
            sequence != static_cast<unsigned int>(row) ||
            selected_choice > USHRT_MAX ||
            account_id != request.header.account_id ||
            FindSelectionIndex(
                questions[row],
                static_cast<uint16_t>(selected_choice)) < 0) {
            return false;
        }
        answers.selected_choices[row] =
            static_cast<uint16_t>(selected_choice);
    }
    answers.answered_question_count =
        static_cast<uint8_t>(row_count);
    return true;
}

bool LoadVotes(MySQL* database,
               unsigned long long round_id,
               VoteSnapshot& votes) {
    memset(&votes, 0, sizeof(votes));
    if (!database ||
        !database->set_query(
            "seLect q.question_sequence,count(a.question_sequence),"
            "coalesce(sum(c.charac_no is not null),0),"
            "coalesce(sum(a.selected_choice=q.selection_id_0),0),"
            "coalesce(sum(a.selected_choice=q.selection_id_1),0),"
            "coalesce(sum(a.selected_choice=q.selection_id_2),0) from %s q "
            "left join %s a on a.round_id=q.round_id and "
            "a.question_sequence=q.question_sequence left join charac_info c "
            "on c.charac_no=a.charac_no and c.m_id=a.m_id and "
            "c.delete_flag=0 where q.round_id=%llu group by "
            "q.question_sequence order by q.question_sequence",
            kQuestionTable, kAnswerTable, round_id) ||
        !database->exec(true) ||
        database->get_n_rows() != kQuestionCount) {
        return false;
    }
    for (int sequence = 0; sequence < kQuestionCount; ++sequence) {
        unsigned int loaded_sequence = 0u;
        unsigned long long total = 0ULL;
        unsigned long long valid_identity = 0ULL;
        unsigned long long counts[kSelectionCount] = {};
        if (!database->fetch() ||
            !database->get_uint(0, loaded_sequence) ||
            !database->get_ulonglong(1, total) ||
            !database->get_ulonglong(2, valid_identity) ||
            loaded_sequence != static_cast<unsigned int>(sequence)) {
            return false;
        }
        for (int selection = 0; selection < kSelectionCount; ++selection) {
            if (!database->get_ulonglong(selection + 3,
                                         counts[selection]) ||
                counts[selection] > UINT_MAX) {
                return false;
            }
            votes.votes[sequence][selection] = counts[selection];
        }
        if (total != valid_identity ||
            total != counts[0] + counts[1] + counts[2]) {
            return false;
        }
    }
    return true;
}

bool LoadDatabaseEpoch(MySQL* database,
                       unsigned long long& epoch) {
    epoch = 0ULL;
    return database && database->set_query("seLect unix_timestamp()") &&
           database->exec(true) && database->get_n_rows() == 1 &&
           database->fetch() && database->get_ulonglong(0, epoch) &&
           epoch != 0ULL;
}

uint8_t DesiredSchedulePhase(
    unsigned long long now,
    const ScheduleControlRequest& request) {
    if (now >= request.result_at) return kPhaseResult;
    if (now >= request.voting_at) return kPhaseVoting;
    if (now >= request.prepare_at) return kPhasePrepare;
    return 0u;
}

bool ReadPublishedRoundRow(MySQL* database,
                           PublishedRoundSnapshot& round) {
    unsigned int event_round = 0u;
    unsigned int phase = 0u;
    unsigned int random_seed = 0u;
    unsigned int reward_item_id = 0u;
    unsigned int reward_item_count = 0u;
    unsigned int reward_stipulation = 0u;
    if (!database || !database->fetch() ||
        !database->get_ulonglong(0, round.round_id) ||
        !database->get_ulonglong(1, round.schedule_id) ||
        !database->get_uint(2, event_round) ||
        !database->get_uint(3, phase) ||
        !database->get_uint(4, random_seed) ||
        !database->get_uint(5, reward_item_id) ||
        !database->get_uint(6, reward_item_count) ||
        !database->get_uint(7, reward_stipulation) ||
        !database->get_ulonglong(8, round.prepare_at) ||
        !database->get_ulonglong(9, round.voting_at) ||
        !database->get_ulonglong(10, round.result_at) ||
        round.round_id == 0ULL || round.schedule_id == 0ULL ||
        event_round == 0u || event_round > UCHAR_MAX ||
        phase < kPhasePrepare || phase > kPhaseResult ||
        random_seed == 0u || reward_item_id == 0u ||
        reward_item_count == 0u || reward_stipulation == 0u ||
        reward_stipulation > kQuestionCount ||
        round.prepare_at == 0ULL ||
        round.prepare_at >= round.voting_at ||
        round.voting_at >= round.result_at) {
        return false;
    }
    round.event_round = static_cast<uint8_t>(event_round);
    round.phase = static_cast<uint8_t>(phase);
    round.random_seed = random_seed;
    round.reward_item_id = reward_item_id;
    round.reward_item_count = reward_item_count;
    round.reward_stipulation =
        static_cast<uint8_t>(reward_stipulation);
    return true;
}

bool LoadActivePublishedRoundForUpdate(
    MySQL* database,
    int server_group,
    PublishedRoundSnapshot& round,
    bool& found) {
    found = false;
    if (!database ||
        !database->set_query(
            "seLect r.round_id,r.schedule_id,r.event_round,r.phase,"
            "r.random_seed,r.reward_item_id,r.reward_item_count,"
            "r.reward_stipulation,r.prepare_at,r.voting_at,r.result_at "
            "from %s a join %s r on r.round_id=a.round_id where "
            "a.server_group=%u and r.server_group=%u limit 2 for update",
            kActiveRoundTable, kRoundTable,
            static_cast<unsigned int>(server_group),
            static_cast<unsigned int>(server_group)) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() == 0) return true;
    if (database->get_n_rows() != 1 ||
        !ReadPublishedRoundRow(database, round)) {
        return false;
    }
    found = true;
    return true;
}

bool LoadScheduledRoundForUpdate(
    MySQL* database,
    const ScheduleControlRequest& request,
    PublishedRoundSnapshot& round) {
    return database &&
           database->set_query(
               "seLect round_id,schedule_id,event_round,phase,random_seed,"
               "reward_item_id,reward_item_count,reward_stipulation,"
               "prepare_at,voting_at,result_at from %s where "
               "server_group=%u and schedule_id=%llu limit 2 for update",
               kRoundTable,
               static_cast<unsigned int>(request.server_group),
               static_cast<unsigned long long>(request.schedule_id)) &&
           database->exec(true) && database->get_n_rows() == 1 &&
           ReadPublishedRoundRow(database, round);
}

bool PublishedRoundMatches(
    const PublishedRoundSnapshot& round,
    const ScheduleControlRequest& request) {
    return round.schedule_id == request.schedule_id &&
           round.event_round == request.event_round &&
           round.random_seed == request.random_seed &&
           round.reward_item_id == request.reward_item_id &&
           round.reward_item_count == request.reward_item_count &&
           round.reward_stipulation == request.reward_stipulation &&
           round.prepare_at == request.prepare_at &&
           round.voting_at == request.voting_at &&
           round.result_at == request.result_at;
}

bool EnsurePublishedRound(
    MySQL* database,
    const ScheduleControlRequest& request,
    PublishedRoundSnapshot& round) {
    if (!database->set_query(
            "inSert into %s(server_group,schedule_id,event_round,phase,"
            "random_seed,reward_item_id,reward_item_count,"
            "reward_stipulation,prepare_at,voting_at,result_at,"
            "created_at,updated_at) values(%u,%llu,%u,%u,%u,%u,%u,%u,"
            "%llu,%llu,%llu,now(),now()) on duplicate key update "
            "round_id=last_insert_id(round_id)",
            kRoundTable,
            static_cast<unsigned int>(request.server_group),
            static_cast<unsigned long long>(request.schedule_id),
            static_cast<unsigned int>(request.event_round),
            static_cast<unsigned int>(kPhasePrepare),
            static_cast<unsigned int>(request.random_seed),
            static_cast<unsigned int>(request.reward_item_id),
            static_cast<unsigned int>(request.reward_item_count),
            static_cast<unsigned int>(request.reward_stipulation),
            static_cast<unsigned long long>(request.prepare_at),
            static_cast<unsigned long long>(request.voting_at),
            static_cast<unsigned long long>(request.result_at)) ||
        !database->exec(true) ||
        !LoadScheduledRoundForUpdate(database, request, round)) {
        return false;
    }
    return PublishedRoundMatches(round, request);
}

bool LoadPublishedQuestionsForUpdate(
    MySQL* database,
    unsigned long long round_id,
    QuestionSnapshot questions[kQuestionCount],
    bool& found) {
    found = false;
    if (!database || !questions ||
        !database->set_query(
            "seLect question_sequence,question_id,selection_id_0,"
            "selection_id_1,selection_id_2 from %s where round_id=%llu "
            "order by question_sequence for update",
            kQuestionTable, round_id) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() == 0) return true;
    if (database->get_n_rows() != kQuestionCount) return false;
    QuestionSnapshot candidate[kQuestionCount];
    memset(candidate, 0, sizeof(candidate));
    for (int sequence = 0; sequence < kQuestionCount; ++sequence) {
        unsigned int values[5] = {};
        if (!database->fetch()) return false;
        for (int field = 0; field < 5; ++field) {
            if (!database->get_uint(field, values[field]) ||
                values[field] > USHRT_MAX) {
                return false;
            }
        }
        candidate[sequence].question_sequence =
            static_cast<uint16_t>(values[0]);
        candidate[sequence].question_id =
            static_cast<uint16_t>(values[1]);
        candidate[sequence].selection_ids[0] =
            static_cast<uint16_t>(values[2]);
        candidate[sequence].selection_ids[1] =
            static_cast<uint16_t>(values[3]);
        candidate[sequence].selection_ids[2] =
            static_cast<uint16_t>(values[4]);
    }
    if (!ValidateQuestionSet(candidate)) return false;
    memcpy(questions, candidate, sizeof(candidate));
    found = true;
    return true;
}

bool EnsurePublishedQuestions(
    MySQL* database,
    unsigned long long round_id,
    const QuestionSnapshot expected[kQuestionCount]) {
    QuestionSnapshot stored[kQuestionCount];
    bool found = false;
    if (!LoadPublishedQuestionsForUpdate(database, round_id, stored,
                                         found)) {
        return false;
    }
    if (!found) {
        for (int sequence = 0; sequence < kQuestionCount; ++sequence) {
            const QuestionSnapshot& question = expected[sequence];
            if (!database->set_query(
                    "inSert into %s(round_id,question_sequence,"
                    "question_id,selection_id_0,selection_id_1,"
                    "selection_id_2,created_at) values(%llu,%u,%u,%u,%u,"
                    "%u,now())",
                    kQuestionTable, round_id,
                    static_cast<unsigned int>(
                        question.question_sequence),
                    static_cast<unsigned int>(question.question_id),
                    static_cast<unsigned int>(question.selection_ids[0]),
                    static_cast<unsigned int>(question.selection_ids[1]),
                    static_cast<unsigned int>(question.selection_ids[2])) ||
                !database->exec(true) ||
                database->getAffectedRowCount() != 1u) {
                return false;
            }
        }
        if (!LoadPublishedQuestionsForUpdate(database, round_id, stored,
                                             found) || !found) {
            return false;
        }
    }
    return memcmp(stored, expected, sizeof(stored)) == 0;
}

bool SetActivePublishedRound(
    MySQL* database,
    int server_group,
    const PublishedRoundSnapshot* previous,
    unsigned long long round_id) {
    if (!previous) {
        return database->set_query(
                   "inSert into %s(server_group,round_id,updated_at) "
                   "values(%u,%llu,now())",
                   kActiveRoundTable,
                   static_cast<unsigned int>(server_group), round_id) &&
               database->exec(true) &&
               database->getAffectedRowCount() == 1u;
    }
    return database->set_query(
               "upDate %s set round_id=%llu,updated_at=now() where "
               "server_group=%u and round_id=%llu",
               kActiveRoundTable, round_id,
               static_cast<unsigned int>(server_group),
               previous->round_id) &&
           database->exec(true) &&
           database->getAffectedRowCount() == 1u;
}

bool AdvancePublishedRoundPhase(MySQL* database,
                                uint8_t desired_phase,
                                PublishedRoundSnapshot& round,
                                bool& changed) {
    while (round.phase < desired_phase) {
        const uint8_t next_phase =
            round.phase == kPhasePrepare
                ? static_cast<uint8_t>(kPhaseVoting)
                : (round.phase == kPhaseVoting
                       ? static_cast<uint8_t>(kPhaseResult)
                       : 0u);
        if (next_phase == 0u || next_phase > desired_phase ||
            !database->set_query(
                "upDate %s set phase=%u,updated_at=now() where "
                "round_id=%llu and phase=%u",
                kRoundTable, static_cast<unsigned int>(next_phase),
                round.round_id,
                static_cast<unsigned int>(round.phase)) ||
            !database->exec(true) ||
            database->getAffectedRowCount() != 1u) {
            return false;
        }
        round.phase = next_phase;
        changed = true;
    }
    return round.phase >= desired_phase;
}

void ProcessScheduleControl(
    MySQL* database,
    const ScheduleControlRequest& request,
    ScheduleControlResult& result) {
    if (!Begin(database)) return;
    unsigned long long now = 0ULL;
    if (!LoadDatabaseEpoch(database, now)) {
        Rollback(database);
        return;
    }
    const uint8_t desired_phase = DesiredSchedulePhase(now, request);
    if (desired_phase == 0u) {
        result.result = kResultNotOpen;
        Rollback(database);
        return;
    }

    PublishedRoundSnapshot active;
    bool active_found = false;
    if (!LoadActivePublishedRoundForUpdate(
            database, request.server_group, active, active_found)) {
        Rollback(database);
        return;
    }
    if (active_found && active.schedule_id > request.schedule_id) {
        result.result = kResultSuccess;
        result.schedule_id = active.schedule_id;
        result.round_id = active.round_id;
        result.phase = active.phase;
        result.event_round = active.event_round;
        if (!Commit(database)) {
            Rollback(database);
            result.result = kResultDatabaseFailure;
        }
        return;
    }

    PublishedRoundSnapshot published;
    if (!EnsurePublishedRound(database, request, published) ||
        !EnsurePublishedQuestions(database, published.round_id,
                                  request.questions)) {
        Rollback(database);
        return;
    }

    bool changed = false;
    if (!active_found) {
        if (!SetActivePublishedRound(database, request.server_group, 0,
                                     published.round_id)) {
            Rollback(database);
            return;
        }
        changed = true;
    } else if (active.schedule_id < request.schedule_id) {
        if (!SetActivePublishedRound(database, request.server_group,
                                     &active, published.round_id)) {
            Rollback(database);
            return;
        }
        changed = true;
    } else if (active.round_id != published.round_id) {
        Rollback(database);
        return;
    }

    if (!AdvancePublishedRoundPhase(database, desired_phase, published,
                                    changed) || !Commit(database)) {
        Rollback(database);
        return;
    }
    result.result = kResultSuccess;
    result.changed = changed ? 1u : 0u;
    result.round_id = published.round_id;
    result.phase = published.phase;
    result.event_round = published.event_round;
}

bool CommitOrFail(MySQL* database, Result& result) {
    if (Commit(database)) return true;
    Rollback(database);
    result.result = kResultDatabaseFailure;
    return false;
}

bool LoadRewardClaimedForUpdate(MySQL* database,
                                unsigned long long round_id,
                                uint32_t charac_no,
                                bool& reward_claimed) {
    reward_claimed = false;
    if (!database ||
        !database->set_query(
            "seLect claim_state from %s where round_id=%llu and "
            "charac_no=%u limit 2 for update",
            kRewardClaimTable, round_id,
            static_cast<unsigned int>(charac_no)) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() == 0) return true;
    unsigned int claim_state = 0u;
    if (database->get_n_rows() != 1 || !database->fetch() ||
        !database->get_uint(0, claim_state) || claim_state > 1u) {
        return false;
    }
    reward_claimed = claim_state == 1u;
    return true;
}

void ProcessStateNotification(MySQL* database,
                              const Request& request,
                              Result& result) {
    if (!Begin(database)) return;
    RoundSnapshot round;
    uint8_t failure = kResultDatabaseFailure;
    QuestionSnapshot questions[kQuestionCount];
    AnswerSnapshot answers;
    if (!LoadActiveRoundForUpdate(database, request, 0u, round, failure)) {
        result.result = failure;
        Rollback(database);
        return;
    }
    if (!CharacterBelongsToAccount(database, request)) {
        result.result = kResultIdentityMismatch;
        Rollback(database);
        return;
    }
    if (!LoadQuestionsForUpdate(database, round.round_id, questions) ||
        !LoadAnswersForUpdate(database, request, round.round_id,
                              questions, answers)) {
        result.result = kResultDatabaseFailure;
        Rollback(database);
        return;
    }
    result.result = kResultSuccess;
    result.phase = round.phase;
    result.event_round = round.event_round;
    result.round_id = round.round_id;
    result.answered_question_count = answers.answered_question_count;
    if (round.phase == kPhaseResult) {
        VoteSnapshot votes;
        bool reward_claimed = false;
        if (!LoadVotes(database, round.round_id, votes) ||
            !LoadRewardClaimedForUpdate(database, round.round_id,
                                        request.header.charac_no,
                                        reward_claimed)) {
            result.result = kResultDatabaseFailure;
            Rollback(database);
            return;
        }
        result.reward_progress =
            ComputeRewardProgress(questions, votes, answers);
        result.result_code = BuildClientResultState(
            answers.answered_question_count, result.reward_progress,
            round.reward_stipulation, reward_claimed);
    }
    (void)CommitOrFail(database, result);
}

void ProcessDetail(MySQL* database,
                   const Request& request,
                   Result& result) {
    if (!Begin(database)) return;
    RoundSnapshot round;
    uint8_t failure = kResultDatabaseFailure;
    QuestionSnapshot questions[kQuestionCount];
    AnswerSnapshot answers;
    VoteSnapshot votes;
    if (!LoadActiveRoundForUpdate(database, request, kPhaseResult,
                                  round, failure)) {
        result.result = failure;
        Rollback(database);
        return;
    }
    if (!CharacterBelongsToAccount(database, request)) {
        result.result = kResultIdentityMismatch;
        Rollback(database);
        return;
    }
    if (!LoadQuestionsForUpdate(database, round.round_id, questions) ||
        !LoadAnswersForUpdate(database, request, round.round_id,
                              questions, answers) ||
        !LoadVotes(database, round.round_id, votes) ||
        !BuildDetailRows(questions, votes, answers, result.detail)) {
        Rollback(database);
        return;
    }
    result.result = kResultSuccess;
    result.phase = round.phase;
    result.event_round = round.event_round;
    result.round_id = round.round_id;
    result.answered_question_count = answers.answered_question_count;
    result.reward_progress =
        ComputeRewardProgress(questions, votes, answers);
    bool reward_claimed = false;
    if (!LoadRewardClaimedForUpdate(database, round.round_id,
                                    request.header.charac_no,
                                    reward_claimed)) {
        result.result = kResultDatabaseFailure;
        Rollback(database);
        return;
    }
    result.result_code = BuildClientResultState(
        answers.answered_question_count, result.reward_progress,
        round.reward_stipulation, reward_claimed);
    (void)CommitOrFail(database, result);
}

void ProcessQuestion(MySQL* database,
                     const Request& request,
                     Result& result) {
    if (!Begin(database)) return;
    RoundSnapshot round;
    uint8_t failure = kResultDatabaseFailure;
    QuestionSnapshot questions[kQuestionCount];
    AnswerSnapshot answers;
    if (!LoadActiveRoundForUpdate(database, request, kPhaseVoting,
                                  round, failure)) {
        result.result = failure;
        Rollback(database);
        return;
    }
    if (!CharacterBelongsToAccount(database, request)) {
        result.result = kResultIdentityMismatch;
        Rollback(database);
        return;
    }
    if (!LoadQuestionsForUpdate(database, round.round_id, questions) ||
        !LoadAnswersForUpdate(database, request, round.round_id,
                              questions, answers)) {
        Rollback(database);
        return;
    }
    if (answers.answered_question_count >= kQuestionCount) {
        result.result = kResultQuestionsComplete;
        Rollback(database);
        return;
    }
    const QuestionSnapshot& question =
        questions[answers.answered_question_count];
    result.result = kResultSuccess;
    result.phase = round.phase;
    result.event_round = round.event_round;
    result.round_id = round.round_id;
    result.answered_question_count = answers.answered_question_count;
    result.question_sequence = question.question_sequence;
    result.question_id = question.question_id;
    for (int selection = 0; selection < kSelectionCount; ++selection) {
        result.question_selection_ids[selection] =
            question.selection_ids[selection];
    }
    (void)CommitOrFail(database, result);
}

void ProcessAnswer(MySQL* database,
                   const Request& request,
                   Result& result) {
    if (!Begin(database)) return;
    RoundSnapshot round;
    uint8_t failure = kResultDatabaseFailure;
    QuestionSnapshot questions[kQuestionCount];
    AnswerSnapshot answers;
    if (!LoadActiveRoundForUpdate(database, request, 0u,
                                  round, failure)) {
        result.result = failure;
        Rollback(database);
        return;
    }
    if (!CharacterBelongsToAccount(database, request)) {
        result.result = kResultIdentityMismatch;
        Rollback(database);
        return;
    }
    if (!LoadQuestionsForUpdate(database, round.round_id, questions) ||
        !LoadAnswersForUpdate(database, request, round.round_id,
                              questions, answers)) {
        Rollback(database);
        return;
    }
    const uint16_t sequence = request.question_sequence;
    if (sequence >= kQuestionCount) {
        result.result = kResultInvalidSequence;
        Rollback(database);
        return;
    }
    if (sequence < answers.answered_question_count) {
        if (answers.selected_choices[sequence] != request.selected_choice) {
            result.result = kResultConflictingReplay;
            Rollback(database);
            return;
        }
        if (round.phase != kPhaseVoting && round.phase != kPhaseResult) {
            result.result = kResultWrongPhase;
            Rollback(database);
            return;
        }
        result.duplicate_replay = 1u;
    } else if (sequence != answers.answered_question_count) {
        result.result = kResultInvalidSequence;
        Rollback(database);
        return;
    } else {
        if (round.phase != kPhaseVoting) {
            result.result = kResultWrongPhase;
            Rollback(database);
            return;
        }
        if (FindSelectionIndex(questions[sequence],
                               request.selected_choice) < 0) {
            result.result = kResultInvalidSelection;
            Rollback(database);
            return;
        }
        if (!database->set_query(
                "inSert into %s(round_id,m_id,charac_no,"
                "question_sequence,selected_choice,created_at,updated_at) "
                "values(%llu,%u,%u,%u,%u,now(),now())",
                kAnswerTable, round.round_id,
                static_cast<unsigned int>(request.header.account_id),
                static_cast<unsigned int>(request.header.charac_no),
                static_cast<unsigned int>(sequence),
                static_cast<unsigned int>(request.selected_choice)) ||
            !database->exec(true) ||
            database->getAffectedRowCount() != 1u) {
            Rollback(database);
            return;
        }
        ++answers.answered_question_count;
    }
    result.result = kResultSuccess;
    result.phase = round.phase;
    result.event_round = round.event_round;
    result.round_id = round.round_id;
    result.answered_question_count = answers.answered_question_count;
    if (round.phase == kPhaseResult) {
        VoteSnapshot votes;
        if (!LoadVotes(database, round.round_id, votes)) {
            result.result = kResultDatabaseFailure;
            Rollback(database);
            return;
        }
        result.reward_progress =
            ComputeRewardProgress(questions, votes, answers);
        bool reward_claimed = false;
        if (!LoadRewardClaimedForUpdate(database, round.round_id,
                                        request.header.charac_no,
                                        reward_claimed)) {
            result.result = kResultDatabaseFailure;
            Rollback(database);
            return;
        }
        result.result_code = BuildClientResultState(
            answers.answered_question_count, result.reward_progress,
            round.reward_stipulation, reward_claimed);
    }
    (void)CommitOrFail(database, result);
}

bool SelectClaimForUpdate(MySQL* database,
                          unsigned long long round_id,
                          uint32_t charac_no,
                          StoredClaim& claim) {
    return database &&
           database->set_query(
               "seLect claim_id,round_id,server_group,m_id,charac_no,"
               "reward_item_id,reward_item_count,reward_progress,"
               "claim_state,ifnull(delivery_key,0) from %s where "
               "round_id=%llu and charac_no=%u limit 2 for update",
               kRewardClaimTable, round_id,
               static_cast<unsigned int>(charac_no)) &&
           database->exec(true) && database->get_n_rows() == 1 &&
           database->fetch() &&
           database->get_ulonglong(0, claim.claim_id) &&
           database->get_ulonglong(1, claim.round_id) &&
           database->get_uint(2, claim.server_group) &&
           database->get_uint(3, claim.account_id) &&
           database->get_uint(4, claim.charac_no) &&
           database->get_uint(5, claim.reward_item_id) &&
           database->get_uint(6, claim.reward_item_count) &&
           database->get_uint(7, claim.reward_progress) &&
           database->get_uint(8, claim.claim_state) &&
           database->get_ulonglong(9, claim.delivery_key);
}

bool ClaimMatches(const StoredClaim& claim,
                  const Request& request,
                  const RoundSnapshot& round,
                  uint8_t reward_progress) {
    return claim.claim_id != 0ULL && claim.round_id == round.round_id &&
           claim.server_group ==
               static_cast<uint32_t>(request.header.server_group) &&
           claim.account_id == request.header.account_id &&
           claim.charac_no == request.header.charac_no &&
           claim.reward_item_id == round.reward_item_id &&
           claim.reward_item_count == round.reward_item_count &&
           claim.reward_progress == reward_progress &&
           claim.claim_state <= 1u;
}

bool ReserveRewardClaim(MySQL* database,
                        const Request& request,
                        const RoundSnapshot& round,
                        uint8_t reward_progress,
                        StoredClaim& claim) {
    if (!database->set_query(
            "inSert into %s(round_id,server_group,m_id,charac_no,"
            "request_token,reward_item_id,reward_item_count,"
            "reward_progress,claim_state,delivery_key,created_at,updated_at) "
            "values(%llu,%u,%u,%u,%llu,%u,%u,%u,0,null,now(),now()) "
            "on duplicate key update claim_id=last_insert_id(claim_id)",
            kRewardClaimTable, round.round_id,
            static_cast<unsigned int>(request.header.server_group),
            static_cast<unsigned int>(request.header.account_id),
            static_cast<unsigned int>(request.header.charac_no),
            static_cast<unsigned long long>(
                request.header.operation_token),
            static_cast<unsigned int>(round.reward_item_id),
            static_cast<unsigned int>(round.reward_item_count),
            static_cast<unsigned int>(reward_progress)) ||
        !database->exec(true) ||
        !SelectClaimForUpdate(database, round.round_id,
                              request.header.charac_no, claim) ||
        !ClaimMatches(claim, request, round, reward_progress)) {
        return false;
    }
    if (claim.delivery_key == 0ULL) {
        if (claim.claim_id > kMailPayloadMask) return false;
        claim.delivery_key = kMailNamespace | claim.claim_id;
        if (!database->set_query(
                "upDate %s set delivery_key=%llu,updated_at=now() where "
                "claim_id=%llu and delivery_key is null",
                kRewardClaimTable, claim.delivery_key, claim.claim_id) ||
            !database->exec(true) ||
            database->getAffectedRowCount() != 1u) {
            return false;
        }
    }
    return true;
}

bool FindMail(MySQL* database,
              unsigned long long delivery_key,
              const Request& request,
              const RoundSnapshot& round,
              bool& found) {
    found = false;
    if (!database ||
        !database->set_query(
            "seLect receive_charac_no,item_id,add_info from postal where "
            "auction_id=%llu limit 2", delivery_key) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() == 0) return true;
    unsigned int receiver = 0u;
    unsigned int item_id = 0u;
    unsigned int add_info = 0u;
    if (database->get_n_rows() != 1 || !database->fetch() ||
        !database->get_uint(0, receiver) ||
        !database->get_uint(1, item_id) ||
        !database->get_uint(2, add_info) ||
        receiver != request.header.charac_no ||
        item_id != round.reward_item_id ||
        add_info != round.reward_item_count) {
        return false;
    }
    found = true;
    return true;
}

bool InsertMail(MySQL* database,
                unsigned long long delivery_key,
                const Request& request,
                const RoundSnapshot& round) {
    uint8_t item_guid[10] = {};
    uint8_t random_option[14] = {};
    char escaped_title[sizeof(kMailTitle) * 2u + 1u] = {};
    if (!database ||
        database->escape_string(escaped_title, kMailTitle) < 0) {
        return false;
    }
    char* const guid = database->blob_to_str(
        0, item_guid, static_cast<int>(sizeof(item_guid)));
    char* const random = database->blob_to_str(
        1, random_option, static_cast<int>(sizeof(random_option)));
    return guid && random &&
           database->set_query(
               "inSert into postal(occ_time,send_charac_no,"
               "receive_charac_no,seal_flag,item_id,add_info,endurance,"
               "upgrade,amplify_option,amplify_value,gold,send_charac_name,"
               "creature_flag,avata_flag,letter_id,extend_info,item_guid,"
               "auction_id,random_option,chronicle_value,seperate_upgrade,"
               "unlimit_flag,type) values(now(),0,%u,0,%u,%u,0,0,0,0,0,"
               "'%s',0,0,0,0,'%s',%llu,'%s',0,0,0,0)",
               static_cast<unsigned int>(request.header.charac_no),
               static_cast<unsigned int>(round.reward_item_id),
               static_cast<unsigned int>(round.reward_item_count),
               escaped_title, guid, delivery_key, random) &&
           database->exec(true);
}

bool EnsureMail(MySQL* database,
                unsigned long long delivery_key,
                const Request& request,
                const RoundSnapshot& round) {
    bool found = false;
    if (!FindMail(database, delivery_key, request, round, found)) {
        return false;
    }
    if (found) return true;
    if (InsertMail(database, delivery_key, request, round)) return true;
    return FindMail(database, delivery_key, request, round, found) && found;
}

bool DeliverRewardClaim(MySQL* claim_database,
                        MySQL* mail_database,
                        const Request& request,
                        const RoundSnapshot& round,
                        uint8_t reward_progress,
                        StoredClaim& claim,
                        bool& already_delivered) {
    already_delivered = false;
    if (!Begin(claim_database)) return false;
    StoredClaim locked;
    if (!SelectClaimForUpdate(claim_database, round.round_id,
                              request.header.charac_no, locked) ||
        !ClaimMatches(locked, request, round, reward_progress) ||
        locked.delivery_key == 0ULL) {
        Rollback(claim_database);
        return false;
    }
    claim = locked;
    if (locked.claim_state == 1u) {
        already_delivered = true;
        if (!Commit(claim_database)) {
            Rollback(claim_database);
            return false;
        }
        return true;
    }
    // The InnoDB claim row serializes this MyISAM postal reconciliation.
    // A crash after INSERT but before claim COMMIT is recovered by looking up
    // the same deterministic postal.auction_id on the next CMD567 retry.
    if (!EnsureMail(mail_database, locked.delivery_key, request, round) ||
        !claim_database->set_query(
            "upDate %s set claim_state=1,delivered_at=now(),updated_at=now() "
            "where claim_id=%llu and claim_state=0 and delivery_key=%llu",
            kRewardClaimTable, locked.claim_id, locked.delivery_key) ||
        !claim_database->exec(true) ||
        claim_database->getAffectedRowCount() != 1u ||
        !Commit(claim_database)) {
        Rollback(claim_database);
        return false;
    }
    return true;
}

void ProcessReward(MySQL* database,
                   MySQL* mail_database,
                   const Request& request,
                   Result& result) {
    if (!Begin(database)) return;
    RoundSnapshot round;
    uint8_t failure = kResultDatabaseFailure;
    QuestionSnapshot questions[kQuestionCount];
    AnswerSnapshot answers;
    VoteSnapshot votes;
    if (!LoadActiveRoundForUpdate(database, request, kPhaseResult,
                                  round, failure)) {
        result.result = failure;
        Rollback(database);
        return;
    }
    if (!CharacterBelongsToAccount(database, request)) {
        result.result = kResultIdentityMismatch;
        Rollback(database);
        return;
    }
    if (!LoadQuestionsForUpdate(database, round.round_id, questions) ||
        !LoadAnswersForUpdate(database, request, round.round_id,
                              questions, answers) ||
        !LoadVotes(database, round.round_id, votes)) {
        Rollback(database);
        return;
    }
    const uint8_t reward_progress =
        ComputeRewardProgress(questions, votes, answers);
    if (reward_progress < round.reward_stipulation) {
        result.result = kResultNotQualified;
        Rollback(database);
        return;
    }
    StoredClaim claim;
    if (!ReserveRewardClaim(database, request, round, reward_progress,
                            claim) ||
        !Commit(database)) {
        Rollback(database);
        return;
    }
    bool already_delivered = false;
    if (!mail_database ||
        !DeliverRewardClaim(database, mail_database, request, round,
                            reward_progress, claim,
                            already_delivered)) {
        return;
    }
    result.result = kResultSuccess;
    result.phase = round.phase;
    result.event_round = round.event_round;
    result.round_id = round.round_id;
    result.answered_question_count = answers.answered_question_count;
    result.reward_progress = reward_progress;
    // The successful delivery itself is the durable authority.  Both the
    // first delivery and an already-delivered replay must keep the target
    // client's claim button disabled (official NOTI490 state 2).
    result.result_code =
        static_cast<uint8_t>(kClientStateQualifiedClaimed);
    result.delivery_key = claim.delivery_key;
    result.reward_item_id = round.reward_item_id;
    result.reward_item_count = round.reward_item_count;
    result.already_delivered = already_delivered ? 1u : 0u;
}

bool QueueResponse(int user_idx, const Result& response) {
    if (!IsValidResultEnvelope(response)) return false;
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kTaiwanInnerCode, user_idx);
    Result* const destination = reinterpret_cast<Result*>(
        guard.GetInBufferUntyped(static_cast<int>(sizeof(Result))));
    if (!destination) return false;
    *destination = response;
    return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}

bool QueueScheduleControlResponse(
    const ScheduleControlResult& response) {
    if (!IsValidScheduleControlResult(response)) return false;
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    // This is a process-wide schedule result, not a reply owned by UID 0.
    // The official Taiwan global-event route uses -1 so DISPATCH_Q does not
    // bind delivery to the lifetime of an arbitrary player slot.
    Taiwan::internal_stream(guard, kTaiwanInnerCode, -1);
    ScheduleControlResult* const destination =
        reinterpret_cast<ScheduleControlResult*>(
            guard.GetInBufferUntyped(
                static_cast<int>(sizeof(ScheduleControlResult))));
    if (!destination) return false;
    *destination = response;
    return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}

}  // namespace

DBMinorityEvent::DBMinorityEvent()
    : TaiwanInterfaceDBDispatcher(
          static_cast<TaiwanInternalPack::T>(kTaiwanInnerCode)) {}

DBMinorityEvent::~DBMinorityEvent() {}

bool DBMinorityEvent::QueueRequest(int user_idx,
                                   const Request& request) {
    if (!IsValidRequest(request, user_idx)) return false;
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kTaiwanInnerCode, user_idx);
    Request* const destination = reinterpret_cast<Request*>(
        guard.GetInBufferUntyped(static_cast<int>(sizeof(Request))));
    if (!destination) return false;
    *destination = request;
    return queues->put(MsgQueueMgr::FEATURE_DB_Q, guard) == 1;
}

bool DBMinorityEvent::QueueScheduleControl(
    const ScheduleControlRequest& request) {
    if (!IsValidScheduleControlRequest(request)) return false;
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    // Periodic publication is global work.  Match the official Taiwan
    // process-wide event route instead of borrowing a live player UID.
    Taiwan::internal_stream(guard, kTaiwanInnerCode, -1);
    ScheduleControlRequest* const destination =
        reinterpret_cast<ScheduleControlRequest*>(
            guard.GetInBufferUntyped(
                static_cast<int>(sizeof(ScheduleControlRequest))));
    if (!destination) return false;
    *destination = request;
    return queues->put(MsgQueueMgr::FEATURE_DB_Q, guard) == 1;
}

int DBMinorityEvent::dispatch(int signal,
                              int user_idx,
                              Stream* stream) {
    (void)signal;
    if (!stream) {
        return 0;
    }
    if (stream->length() ==
        static_cast<int>(sizeof(ScheduleControlRequest))) {
        ScheduleControlRequest control;
        if (stream->get_binary(
                &control, static_cast<int>(sizeof(control))) != 1 ||
            !IsValidScheduleControlRequest(control)) {
            return 0;
        }
        ScheduleControlResult control_result;
        InitializeScheduleControlResult(control, &control_result);
        MySQL* const database =
            GetPartitionDatabase(2, control.server_group);
        if (database) {
            ProcessScheduleControl(database, control, control_result);
        }
        (void)QueueScheduleControlResponse(control_result);
        return 1;
    }
    if (stream->length() != static_cast<int>(sizeof(Request))) {
        return 0;
    }
    Request request;
    if (stream->get_binary(&request,
                           static_cast<int>(sizeof(request))) != 1 ||
        !IsValidRequest(request, user_idx)) {
        return 0;
    }
    Result result;
    InitializeResult(request, &result);
    MySQL* const database =
        GetPartitionDatabase(2, request.header.server_group);
    MySQL* const mail_database =
        GetPartitionDatabase(3, request.header.server_group);
    if (database) {
        switch (request.header.operation) {
        case kOperationDetailResult:
            ProcessDetail(database, request, result);
            break;
        case kOperationRequestQuestion:
            ProcessQuestion(database, request, result);
            break;
        case kOperationQuestionAnswer:
            ProcessAnswer(database, request, result);
            break;
        case kOperationRequireReward:
            ProcessReward(database, mail_database, request, result);
            break;
        case kOperationStateNotification:
            ProcessStateNotification(database, request, result);
            break;
        default:
            result.result = kResultInvalidRequest;
            break;
        }
    }
    // If DISPATCH_Q is unavailable the durable answer/claim remains the
    // authority.  A same-request retry receives a fresh token and reconstructs
    // the same idempotent result; no raw CUser crosses this worker boundary.
    (void)QueueResponse(user_idx, result);
    return 1;
}

}  // namespace minority_event_db
