#include "old_data/db/quest/account_quest_state.h"

#include "common/manager/global_data.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"

#include <cstdio>
#include <cstring>

namespace account_quest_db {
namespace {

static_assert(MsgQueueMgr::FEATURE_DB_Q == 6,
              "account quest must remain on FEATURE_DB_Q(6)");
static_assert(kTaiwanInnerCode ==
                  static_cast<int>(TaiwanInternalPack::ACCOUNT_QUEST_STATE),
              "account quest Taiwan inner-code owner drifted");

const char kOwnerTable[] = "account_quest_owner";
const char kStateTable[] = "account_quest_state";
const char kOutboxTable[] = "account_quest_operation_outbox";

bool ExecuteLiteral(MySQL* database, const char* sql) {
    return database && database->set_query("%s", sql) &&
           database->exec(true);
}

class Transaction {
public:
    explicit Transaction(MySQL* database, gm_web_job_legacy::WriteGuard* writer = 0)
        : database_(database), active_(false), writer_(writer) {}
    ~Transaction() { Rollback(); }

    bool Begin() {
        if (!ExecuteLiteral(database_, "start transaction")) return false;
        active_ = true;
        return true;
    }
    bool Commit() {
        // A joined writer lease keeps its no-reconnect pin alive through this
        // caller's commit. It neither commits nor unpins the caller's TX.
        if (!active_ || (writer_ && !writer_->Finish(true)) || !ExecuteLiteral(database_, "commit")) return false;
        active_ = false;
        return true;
    }
    void Rollback() {
        if (active_) {
            (void)ExecuteLiteral(database_, "rollback");
            active_ = false;
        }
        if (writer_) (void)writer_->Finish(false);
    }

private:
    MySQL* database_;
    bool active_;
    gm_web_job_legacy::WriteGuard* writer_;
    Transaction(const Transaction&);
    Transaction& operator=(const Transaction&);
};

struct CurrentState {
    CurrentState()
        : exists(false), state(kStateAbsent), trigger_value(0u),
          revision(0u) {}
    bool exists;
    uint8_t state;
    uint32_t trigger_value;
    uint64_t revision;
};

enum CharacterOwnerStatus {
    kCharacterOwnerDatabaseFailure = 0,
    kCharacterOwnerMismatch = 1,
    kCharacterOwnerMatches = 2,
};

MySQL* GetDatabase(int server_group) {
    if (gm_web_job_legacy::Enabled())
        return GlobalData::s_db_mgr ? GlobalData::s_db_mgr->GetDBHandle(DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(server_group)) : 0;
    return GlobalData::s_db_mgr
               ? GlobalData::s_db_mgr->GetDBHandleExact(
                     DB_HANDLE_FEATURE_DB2,
                     static_cast<ENUM_SERVER_GROUP>(server_group))
               : 0;
}

CharacterOwnerStatus CheckCharacterOwner(MySQL* database,
                                         const MessageHeader& header) {
    if (!database ||
        !database->set_query(
            "seLect charac_no from charac_info where cn12_creation_ready=1 AND charac_no=%u and m_id=%u and delete_flag=0 limit 2",
            static_cast<unsigned int>(header.charac_no),
            static_cast<unsigned int>(header.account_id)) ||
        !database->exec(true)) {
        return kCharacterOwnerDatabaseFailure;
    }
    if (database->get_n_rows() != 1) return kCharacterOwnerMismatch;
    unsigned int charac_no = 0u;
    if (!database->fetch() || !database->get_uint(0, charac_no)) {
        return kCharacterOwnerDatabaseFailure;
    }
    return charac_no == header.charac_no ? kCharacterOwnerMatches
                                         : kCharacterOwnerMismatch;
}

bool LoadOwnerRevision(MySQL* database,
                       const MessageHeader& header,
                       uint64_t& revision) {
    revision = 0u;
    if (!database ||
        !database->set_query(
            "seLect revision from %s where server_group=%u and m_id=%u "
            "limit 2 for update",
            kOwnerTable,
            static_cast<unsigned int>(header.server_group),
            static_cast<unsigned int>(header.account_id)) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() == 0) return true;
    unsigned long long stored_revision = 0u;
    if (database->get_n_rows() != 1 || !database->fetch() ||
        !database->get_ulonglong(0, stored_revision)) {
        return false;
    }
    revision = static_cast<uint64_t>(stored_revision);
    return true;
}

bool EnsureAndLockOwner(MySQL* database,
                        const MessageHeader& header,
                        uint64_t& revision) {
    return database &&
           database->set_query(
               "inSert ignore into %s(server_group,m_id,revision,created_at,"
               "updated_at) values(%u,%u,0,now(),now())",
               kOwnerTable,
               static_cast<unsigned int>(header.server_group),
               static_cast<unsigned int>(header.account_id)) &&
           database->exec(true) &&
           LoadOwnerRevision(database, header, revision);
}

bool LoadCurrentState(MySQL* database,
                      const MutationRequest& request,
                      CurrentState& current) {
    current = CurrentState();
    if (!database ||
        !database->set_query(
            "seLect state,trigger_value,revision from %s where "
            "server_group=%u and m_id=%u and quest_index=%u limit 2 "
            "for update",
            kStateTable,
            static_cast<unsigned int>(request.header.server_group),
            static_cast<unsigned int>(request.header.account_id),
            static_cast<unsigned int>(request.quest_index)) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() == 0) return true;
    unsigned char state = 0u;
    unsigned int trigger_value = 0u;
    unsigned long long revision = 0u;
    if (database->get_n_rows() != 1 || !database->fetch() ||
        !database->get_ubyte(0, state) ||
        !database->get_uint(1, trigger_value) ||
        !database->get_ulonglong(2, revision) ||
        (state != kStateActive && state != kStateCleared) ||
        revision == 0u ||
        (state == kStateCleared && trigger_value != 0u)) {
        return false;
    }
    current.exists = true;
    current.state = static_cast<uint8_t>(state);
    current.trigger_value = static_cast<uint32_t>(trigger_value);
    current.revision = static_cast<uint64_t>(revision);
    return true;
}

bool LoadStates(MySQL* database,
                const MessageHeader& header,
                LoadResult& result) {
    if (!database ||
        !database->set_query(
            "seLect quest_index,state,trigger_value,revision from %s where "
            "server_group=%u and m_id=%u order by quest_index limit %u",
            kStateTable,
            static_cast<unsigned int>(header.server_group),
            static_cast<unsigned int>(header.account_id),
            static_cast<unsigned int>(kMaximumStateRecords + 1)) ||
        !database->exec(true)) {
        return false;
    }
    const int rows = database->get_n_rows();
    if (rows > kMaximumStateRecords) return false;
    uint32_t previous_quest = 0u;
    for (int index = 0; index < rows; ++index) {
        if (!database->fetch()) return false;
        unsigned int quest_index = 0u;
        unsigned char state = 0u;
        unsigned int trigger = 0u;
        unsigned long long revision = 0u;
        if (!database->get_uint(0, quest_index) ||
            !database->get_ubyte(1, state) ||
            !database->get_uint(2, trigger) ||
            !database->get_ulonglong(3, revision) ||
            quest_index == 0u || quest_index > 29999u ||
            quest_index <= previous_quest ||
            (state != kStateActive && state != kStateCleared) ||
            revision == 0u ||
            (state == kStateCleared && trigger != 0u)) {
            return false;
        }
        StateRecord& record = result.records[index];
        record.quest_index = static_cast<uint32_t>(quest_index);
        record.state = static_cast<uint8_t>(state);
        record.trigger_value = static_cast<uint32_t>(trigger);
        record.revision = static_cast<uint64_t>(revision);
        previous_quest = record.quest_index;
    }
    result.record_count = static_cast<uint16_t>(rows);
    return true;
}

bool ProcessLoad(MySQL* database,
                 const LoadRequest& request,
                 LoadResult& result) {
    // Ordinary publication cannot expose an incomplete GM account state.
    // Cold recovery instead uses section5's separately authorized raw domain
    // reader + pure rebase, never this old Load/ACK-producing path.
    if (!gm_web_job_legacy::AllowExact(database, request.header.server_group,
        request.header.account_id, request.header.charac_no)) return false;
    gm_web_job_legacy::WriteGuard writer;
    Transaction transaction(database, &writer);
    if (!transaction.Begin() ||
        !writer.AcquireExact(database, request.header.server_group, request.header.account_id, request.header.charac_no) ||
        CheckCharacterOwner(database, request.header) !=
            kCharacterOwnerMatches ||
        !LoadOwnerRevision(database, request.header, result.owner_revision) ||
        !LoadStates(database, request.header, result)) {
        return false;
    }
    return transaction.Commit();
}

void EncodeHex(const void* input, size_t bytes, char* output) {
    static const char digits[] = "0123456789abcdef";
    const uint8_t* const source = static_cast<const uint8_t*>(input);
    for (size_t index = 0u; index < bytes; ++index) {
        output[index * 2u] = digits[(source[index] >> 4u) & 0x0fu];
        output[index * 2u + 1u] = digits[source[index] & 0x0fu];
    }
    output[bytes * 2u] = '\0';
}

void FillMutationResult(const MutationRequest& request,
                        ResultCode code,
                        uint64_t owner_revision,
                        const CurrentState& state,
                        MutationResult& result) {
    std::memset(&result, 0, sizeof(result));
    result.header = request.header;
    result.result = static_cast<uint8_t>(code);
    result.state = state.exists ? state.state : kStateAbsent;
    result.owner_revision = owner_revision;
    result.state_revision = state.exists ? state.revision : 0u;
    result.trigger_value = state.exists ? state.trigger_value : 0u;
    result.quest_index = request.quest_index;
}

bool ReadOutbox(MySQL* database,
                const MutationRequest& request,
                MutationRequest& stored_request,
                MutationResult& stored_result,
                uint8_t& outbox_state,
                bool& exists) {
    exists = false;
    outbox_state = 0u;
    std::memset(&stored_request, 0, sizeof(stored_request));
    std::memset(&stored_result, 0, sizeof(stored_result));
    if (!database ||
        !database->set_query(
            "seLect request_blob,result_blob,outbox_state from %s where "
            "server_group=%u and operation_token=%llu limit 2 for update",
            kOutboxTable,
            static_cast<unsigned int>(request.header.server_group),
            static_cast<unsigned long long>(
                request.header.operation_token)) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() == 0) return true;
    unsigned char state = 0u;
    if (database->get_n_rows() != 1 || !database->fetch() ||
        !database->is_valid_data(0) ||
        database->get_binary_length(0) !=
            static_cast<int>(sizeof(stored_request)) ||
        !database->get_binary(0, &stored_request,
                              sizeof(stored_request)) ||
        !database->is_valid_data(1) ||
        database->get_binary_length(1) !=
            static_cast<int>(sizeof(stored_result)) ||
        !database->get_binary(1, &stored_result,
                              sizeof(stored_result)) ||
        !database->get_ubyte(2, state) || state > 3u ||
        !IsValidMutationRequest(stored_request,
                                stored_request.header.owner_user_idx) ||
        !IsValidMutationResult(stored_result)) {
        return false;
    }
    outbox_state = static_cast<uint8_t>(state);
    exists = true;
    return true;
}

bool InsertOutbox(MySQL* database,
                  const MutationRequest& request,
                  const MutationResult& result,
                  uint8_t outbox_state) {
    if (!database || (outbox_state != 1u && outbox_state != 2u)) {
        return false;
    }
    char request_hex[sizeof(request) * 2u + 1u];
    char reward_hex[sizeof(request.reward_fingerprint) * 2u + 1u];
    char result_hex[sizeof(result) * 2u + 1u];
    EncodeHex(&request, sizeof(request), request_hex);
    EncodeHex(request.reward_fingerprint,
              sizeof(request.reward_fingerprint), reward_hex);
    EncodeHex(&result, sizeof(result), result_hex);
    const unsigned long long desired_revision =
        static_cast<unsigned long long>(
            request.expected_owner_revision + 1u);
    const char* const applied_at = outbox_state == 1u ? "now()" : "null";
    const char* const acknowledged_at =
        outbox_state == 2u ? "now()" : "null";
    return database->set_query(
               "inSert into %s(server_group,operation_token,m_id,charac_no,"
               "session_increment_id,owner_user_idx,operation,quest_index,"
               "expected_owner_revision,desired_owner_revision,"
               "expected_state_revision,desired_state_revision,"
               "expected_state,desired_state,expected_trigger_value,"
               "desired_trigger_value,request_blob,reward_fingerprint,"
               "result_code,result_blob,outbox_state,created_at,applied_at,"
               "acknowledged_at,updated_at) values(%u,%llu,%u,%u,%u,%d,"
               "%u,%u,%llu,%llu,%llu,%llu,%u,%u,%u,%u,unhex('%s'),"
               "unhex('%s'),%u,unhex('%s'),%u,now(),%s,%s,now())",
               kOutboxTable,
               static_cast<unsigned int>(request.header.server_group),
               static_cast<unsigned long long>(
                   request.header.operation_token),
               static_cast<unsigned int>(request.header.account_id),
               static_cast<unsigned int>(request.header.charac_no),
               static_cast<unsigned int>(
                   request.header.session_increment_id),
               request.header.owner_user_idx,
               static_cast<unsigned int>(request.header.operation),
               static_cast<unsigned int>(request.quest_index),
               static_cast<unsigned long long>(
                   request.expected_owner_revision),
               desired_revision,
               static_cast<unsigned long long>(
                   request.expected_state_revision),
               desired_revision,
               static_cast<unsigned int>(request.expected_state),
               static_cast<unsigned int>(request.desired_state),
               static_cast<unsigned int>(request.expected_trigger_value),
               static_cast<unsigned int>(request.desired_trigger_value),
               request_hex, reward_hex,
               static_cast<unsigned int>(result.result), result_hex,
               static_cast<unsigned int>(outbox_state), applied_at,
               acknowledged_at) &&
           database->exec(true);
}

bool PersistFailure(Transaction& transaction,
                    MySQL* database,
                    const MutationRequest& request,
                    ResultCode code,
                    uint64_t owner_revision,
                    const CurrentState& current,
                    MutationResult& result) {
    FillMutationResult(request, code, owner_revision, current, result);
    return InsertOutbox(database, request, result, 2u) &&
           transaction.Commit();
}

bool HasClearedCollision(MySQL* database,
                         const MutationRequest& request,
                         bool& collision) {
    collision = false;
    if (request.collision_count == 0u) return true;
    char indices[kMaximumCollisionQuests * 12u + 1u];
    size_t used = 0u;
    indices[0] = '\0';
    for (uint16_t index = 0u; index < request.collision_count; ++index) {
        const int written = std::snprintf(
            indices + used, sizeof(indices) - used,
            index == 0u ? "%u" : ",%u",
            static_cast<unsigned int>(
                request.collision_quest_indices[index]));
        if (written <= 0 ||
            static_cast<size_t>(written) >= sizeof(indices) - used) {
            return false;
        }
        used += static_cast<size_t>(written);
    }
    if (!database ||
        !database->set_query(
            "seLect quest_index from %s where server_group=%u and m_id=%u "
            "and state=%u and quest_index in (%s) limit 1 for update",
            kStateTable,
            static_cast<unsigned int>(request.header.server_group),
            static_cast<unsigned int>(request.header.account_id),
            static_cast<unsigned int>(kStateCleared), indices) ||
        !database->exec(true)) {
        return false;
    }
    if (database->get_n_rows() > 1) return false;
    collision = database->get_n_rows() == 1;
    return true;
}

bool HasStateCapacity(MySQL* database,
                      const MutationRequest& request,
                      bool& has_capacity) {
    has_capacity = false;
    if (!database ||
        !database->set_query(
            "seLect quest_index from %s where server_group=%u and m_id=%u "
            "limit %u",
            kStateTable,
            static_cast<unsigned int>(request.header.server_group),
            static_cast<unsigned int>(request.header.account_id),
            static_cast<unsigned int>(kMaximumStateRecords + 1)) ||
        !database->exec(true)) {
        return false;
    }
    has_capacity = database->get_n_rows() < kMaximumStateRecords;
    return true;
}

bool ApplyMutationPostImage(MySQL* database,
                            const MutationRequest& request,
                            uint64_t desired_revision) {
    if (!database ||
        !database->set_query(
            "upDate %s set revision=%llu,updated_at=now() where "
            "server_group=%u and m_id=%u and revision=%llu",
            kOwnerTable,
            static_cast<unsigned long long>(desired_revision),
            static_cast<unsigned int>(request.header.server_group),
            static_cast<unsigned int>(request.header.account_id),
            static_cast<unsigned long long>(
                request.expected_owner_revision)) ||
        !database->exec(true)) {
        return false;
    }
    if (request.desired_state == kStateAbsent) {
        return database->set_query(
                   "deLete from %s where server_group=%u and m_id=%u and "
                   "quest_index=%u and state=%u and trigger_value=%u and "
                   "revision=%llu",
                   kStateTable,
                   static_cast<unsigned int>(request.header.server_group),
                   static_cast<unsigned int>(request.header.account_id),
                   static_cast<unsigned int>(request.quest_index),
                   static_cast<unsigned int>(request.expected_state),
                   static_cast<unsigned int>(
                       request.expected_trigger_value),
                   static_cast<unsigned long long>(
                       request.expected_state_revision)) &&
               database->exec(true);
    }
    if (request.expected_state == kStateAbsent) {
        return database->set_query(
                   "inSert into %s(server_group,m_id,quest_index,state,"
                   "trigger_value,revision,last_charac_no,created_at,"
                   "updated_at,cleared_at) values(%u,%u,%u,%u,%u,%llu,%u,"
                   "now(),now(),%s)",
                   kStateTable,
                   static_cast<unsigned int>(request.header.server_group),
                   static_cast<unsigned int>(request.header.account_id),
                   static_cast<unsigned int>(request.quest_index),
                   static_cast<unsigned int>(request.desired_state),
                   static_cast<unsigned int>(request.desired_trigger_value),
                   static_cast<unsigned long long>(desired_revision),
                   static_cast<unsigned int>(request.header.charac_no),
                   request.desired_state == kStateCleared ? "now()" :
                                                            "null") &&
               database->exec(true);
    }
    return database->set_query(
               "upDate %s set state=%u,trigger_value=%u,revision=%llu,"
               "last_charac_no=%u,updated_at=now(),cleared_at=%s where "
               "server_group=%u and m_id=%u and quest_index=%u and "
               "state=%u and trigger_value=%u and revision=%llu",
               kStateTable,
               static_cast<unsigned int>(request.desired_state),
               static_cast<unsigned int>(request.desired_trigger_value),
               static_cast<unsigned long long>(desired_revision),
               static_cast<unsigned int>(request.header.charac_no),
               request.desired_state == kStateCleared ? "now()" : "null",
               static_cast<unsigned int>(request.header.server_group),
               static_cast<unsigned int>(request.header.account_id),
               static_cast<unsigned int>(request.quest_index),
               static_cast<unsigned int>(request.expected_state),
               static_cast<unsigned int>(request.expected_trigger_value),
               static_cast<unsigned long long>(
                   request.expected_state_revision)) &&
           database->exec(true);
}

bool VerifyMutationPostImage(MySQL* database,
                             const MutationRequest& request,
                             uint64_t desired_revision) {
    uint64_t owner_revision = 0u;
    CurrentState current;
    if (!LoadOwnerRevision(database, request.header, owner_revision) ||
        owner_revision != desired_revision ||
        !LoadCurrentState(database, request, current)) {
        return false;
    }
    if (request.desired_state == kStateAbsent) return !current.exists;
    return current.exists && current.state == request.desired_state &&
           current.trigger_value == request.desired_trigger_value &&
           current.revision == desired_revision;
}

bool ProcessMutation(MySQL* database,
                     const MutationRequest& request,
                     MutationResult& result) {
    FillMutationResult(request, kResultDatabaseFailure, 0u,
                       CurrentState(), result);
    if (!gm_web_job_legacy::AllowExact(database, request.header.server_group,
        request.header.account_id, request.header.charac_no)) return false;
    gm_web_job_legacy::WriteGuard writer;
    Transaction transaction(database, &writer);
    if (!transaction.Begin() || !writer.AcquireExact(database, request.header.server_group,
        request.header.account_id, request.header.charac_no)) return false;

    MutationRequest stored_request;
    MutationResult stored_result;
    uint8_t outbox_state = 0u;
    bool outbox_exists = false;
    if (!ReadOutbox(database, request, stored_request, stored_result,
                    outbox_state, outbox_exists)) {
        return false;
    }
    if (outbox_exists) {
        if (std::memcmp(&stored_request, &request, sizeof(request)) != 0) {
            FillMutationResult(request, kResultConflictingReplay, 0u,
                               CurrentState(), result);
            return transaction.Commit();
        }
        if (outbox_state == 0u || outbox_state == 3u) return false;
        result = stored_result;
        result.duplicate_replay = 1u;
        return transaction.Commit();
    }

    const CharacterOwnerStatus owner_status =
        CheckCharacterOwner(database, request.header);
    if (owner_status == kCharacterOwnerDatabaseFailure) return false;
    if (owner_status == kCharacterOwnerMismatch) {
        FillMutationResult(request, kResultIdentityMismatch, 0u,
                           CurrentState(), result);
        return transaction.Commit();
    }

    uint64_t owner_revision = 0u;
    CurrentState current;
    if (!EnsureAndLockOwner(database, request.header, owner_revision) ||
        !LoadCurrentState(database, request, current)) {
        return false;
    }
    if (owner_revision != request.expected_owner_revision) {
        return PersistFailure(transaction, database, request,
                              kResultOwnerRevisionConflict,
                              owner_revision, current, result);
    }
    const uint8_t current_state = current.exists ? current.state
                                                 : kStateAbsent;
    const uint64_t current_revision = current.exists ? current.revision : 0u;
    const uint32_t current_trigger = current.exists
                                         ? current.trigger_value : 0u;
    if (current_state != request.expected_state ||
        current_revision != request.expected_state_revision ||
        current_trigger != request.expected_trigger_value) {
        return PersistFailure(transaction, database, request,
                              kResultStateRevisionConflict,
                              owner_revision, current, result);
    }

    if (request.header.operation == kOperationFinish) {
        return PersistFailure(transaction, database, request,
                              kResultFeatureDisabled,
                              owner_revision, current, result);
    }

    bool has_capacity = true;
    if (request.header.operation == kOperationAccept &&
        !HasStateCapacity(database, request, has_capacity)) {
        return false;
    }
    if (request.header.operation == kOperationAccept && !has_capacity) {
        return PersistFailure(transaction, database, request,
                              kResultCapacityExceeded,
                              owner_revision, current, result);
    }

    bool collision = false;
    if (request.header.operation == kOperationAccept &&
        (!HasClearedCollision(database, request, collision) || collision)) {
        if (!collision) return false;
        return PersistFailure(transaction, database, request,
                              kResultCollisionQuestCleared,
                              owner_revision, current, result);
    }

    const uint64_t desired_revision = owner_revision + 1u;
    CurrentState desired;
    desired.exists = request.desired_state != kStateAbsent;
    desired.state = request.desired_state;
    desired.trigger_value = request.desired_trigger_value;
    desired.revision = desired.exists ? desired_revision : 0u;
    FillMutationResult(request, kResultSuccess, desired_revision,
                       desired, result);
    if (!InsertOutbox(database, request, result, 1u) ||
        !ApplyMutationPostImage(database, request, desired_revision) ||
        !VerifyMutationPostImage(database, request, desired_revision)) {
        return false;
    }
    return transaction.Commit();
}

bool ProcessAcknowledge(MySQL* database,
                        const AcknowledgeRequest& acknowledge) {
    Transaction transaction(database);
    if (!transaction.Begin()) return false;
    if (acknowledge.applied_operation == kOperationLoad) {
        uint64_t owner_revision = 0u;
        if (CheckCharacterOwner(database, acknowledge.header) !=
                kCharacterOwnerMatches ||
            !LoadOwnerRevision(database, acknowledge.header,
                               owner_revision) ||
            owner_revision != acknowledge.projected_owner_revision ||
            !database->set_query(
                "upDate %s set outbox_state=2,"
                "acknowledged_at=coalesce(acknowledged_at,now()),"
                "updated_at=now() where server_group=%u and m_id=%u and "
                "outbox_state=1 and desired_owner_revision<=%llu",
                kOutboxTable,
                static_cast<unsigned int>(
                    acknowledge.header.server_group),
                static_cast<unsigned int>(acknowledge.header.account_id),
                static_cast<unsigned long long>(owner_revision)) ||
            !database->exec(true)) {
            return false;
        }
        return transaction.Commit();
    }
    if (!database ||
        !database->set_query(
            "seLect result_blob,outbox_state from %s where server_group=%u "
            "and operation_token=%llu limit 2 for update",
            kOutboxTable,
            static_cast<unsigned int>(acknowledge.header.server_group),
            static_cast<unsigned long long>(
                acknowledge.header.operation_token)) ||
        !database->exec(true) || database->get_n_rows() != 1 ||
        !database->fetch() || !database->is_valid_data(0)) {
        return false;
    }
    MutationResult result;
    std::memset(&result, 0, sizeof(result));
    unsigned char outbox_state = 0u;
    if (database->get_binary_length(0) != static_cast<int>(sizeof(result)) ||
        !database->get_binary(0, &result, sizeof(result)) ||
        !database->get_ubyte(1, outbox_state) ||
        !IsValidMutationResult(result) ||
        result.result != kResultSuccess ||
        result.header.operation != acknowledge.applied_operation ||
        result.header.operation_token != acknowledge.header.operation_token ||
        result.header.server_group != acknowledge.header.server_group ||
        result.header.owner_user_idx != acknowledge.header.owner_user_idx ||
        result.header.session_increment_id !=
            acknowledge.header.session_increment_id ||
        result.header.account_id != acknowledge.header.account_id ||
        result.header.charac_no != acknowledge.header.charac_no ||
        result.quest_index != acknowledge.quest_index ||
        result.owner_revision != acknowledge.projected_owner_revision) {
        return false;
    }
    if (outbox_state == 2u) return transaction.Commit();
    if (outbox_state != 1u ||
        !database->set_query(
            "upDate %s set outbox_state=2,acknowledged_at=now(),"
            "updated_at=now() where server_group=%u and "
            "operation_token=%llu and outbox_state=1",
            kOutboxTable,
            static_cast<unsigned int>(acknowledge.header.server_group),
            static_cast<unsigned long long>(
                acknowledge.header.operation_token)) ||
        !database->exec(true) ||
        !database->set_query(
            "seLect outbox_state from %s where server_group=%u and "
            "operation_token=%llu limit 2",
            kOutboxTable,
            static_cast<unsigned int>(acknowledge.header.server_group),
            static_cast<unsigned long long>(
                acknowledge.header.operation_token)) ||
        !database->exec(true) || database->get_n_rows() != 1 ||
        !database->fetch() || !database->get_ubyte(0, outbox_state) ||
        outbox_state != 2u) {
        return false;
    }
    return transaction.Commit();
}

Stream* AcquireSmallResultStream() {
    SmallStreamPool* const small_pool = GlobalData::small_stream_pool();
    Stream* stream = small_pool ? small_pool->Acquire(__FILE__, __LINE__) : 0;
    if (!stream) {
        StreamPool* const pool = GlobalData::stream_pool();
        stream = pool ? pool->Acquire(__FILE__, __LINE__) : 0;
    }
    if (!stream) {
        BigStreamPool* const pool = GlobalData::big_stream_pool();
        stream = pool ? pool->Acquire(__FILE__, __LINE__) : 0;
    }
    return stream;
}

bool QueueLoadResult(int user_idx, const LoadResult& result) {
    BigStreamPool* const pool = GlobalData::big_stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues || !IsValidLoadResult(result)) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kTaiwanInnerCode, user_idx);
    LoadResult* const output = reinterpret_cast<LoadResult*>(
        guard.GetInBufferUntyped(static_cast<int>(sizeof(LoadResult))));
    if (!output) return false;
    *output = result;
    return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}

bool QueueMutationResult(int user_idx, const MutationResult& result) {
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!queues || !IsValidMutationResult(result)) return false;
    Stream* const stream = AcquireSmallResultStream();
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kTaiwanInnerCode, user_idx);
    MutationResult* const output = reinterpret_cast<MutationResult*>(
        guard.GetInBufferUntyped(static_cast<int>(sizeof(MutationResult))));
    if (!output) return false;
    *output = result;
    return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}

bool QueueFeatureRequest(const void* request,
                         int bytes,
                         int owner_user_idx) {
    BigStreamPool* const pool = GlobalData::big_stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues || !request || bytes <= 0 || owner_user_idx < 0) {
        return false;
    }
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kTaiwanInnerCode, owner_user_idx);
    void* const output = guard.GetInBufferUntyped(bytes);
    if (!output) return false;
    std::memcpy(output, request, static_cast<size_t>(bytes));
    return queues->put(MsgQueueMgr::FEATURE_DB_Q, guard) == 1;
}

bool QueueMutationResultOrReplay(const MutationRequest& request,
                                 const MutationResult& result) {
    for (unsigned int attempt = 0u; attempt < 3u; ++attempt) {
        if (QueueMutationResult(request.header.owner_user_idx, result)) {
            return true;
        }
    }
    for (unsigned int attempt = 0u; attempt < 3u; ++attempt) {
        if (QueueFeatureRequest(&request, sizeof(request),
                                request.header.owner_user_idx)) {
            return true;
        }
    }
    return false;
}

}  // namespace

DBAccountQuestState::DBAccountQuestState()
    : TaiwanInterfaceDBDispatcher(
          static_cast<TaiwanInternalPack::T>(kTaiwanInnerCode)) {}

DBAccountQuestState::~DBAccountQuestState() {}

bool DBAccountQuestState::QueueLoad(const LoadRequest& request) {
    return IsValidLoadRequest(request, request.header.owner_user_idx) &&
           QueueFeatureRequest(&request, sizeof(request),
                               request.header.owner_user_idx);
}

bool DBAccountQuestState::QueueMutation(const MutationRequest& request) {
    return IsValidMutationRequest(request, request.header.owner_user_idx) &&
           QueueFeatureRequest(&request, sizeof(request),
                               request.header.owner_user_idx);
}

bool DBAccountQuestState::QueueAcknowledge(
    const AcknowledgeRequest& request) {
    return IsValidAcknowledgeRequest(request,
                                     request.header.owner_user_idx) &&
           QueueFeatureRequest(&request, sizeof(request),
                               request.header.owner_user_idx);
}

int DBAccountQuestState::dispatch(int signal,
                                  int user_idx,
                                  Stream* stream) {
    if (signal != kTaiwanEnvelopeSignal || !stream) return 0;

    if (stream->length() == static_cast<int>(sizeof(LoadRequest))) {
        LoadRequest request;
        std::memset(&request, 0, sizeof(request));
        if (stream->get_binary(&request, sizeof(request)) != 1 ||
            stream->length() != 0 ||
            !IsValidLoadRequest(request, user_idx)) {
            return 0;
        }
        LoadResult result;
        std::memset(&result, 0, sizeof(result));
        result.header = request.header;
        result.result = kResultDatabaseFailure;
        if (ProcessLoad(GetDatabase(request.header.server_group),
                        request, result)) {
            result.result = kResultSuccess;
        } else {
            result.owner_revision = 0u;
            result.record_count = 0u;
            std::memset(result.records, 0, sizeof(result.records));
        }
        return QueueLoadResult(user_idx, result) ? 1 : 0;
    }

    if (stream->length() == static_cast<int>(sizeof(MutationRequest))) {
        MutationRequest request;
        std::memset(&request, 0, sizeof(request));
        if (stream->get_binary(&request, sizeof(request)) != 1 ||
            stream->length() != 0 ||
            !IsValidMutationRequest(request, user_idx)) {
            return 0;
        }
        MutationResult result;
        if (!ProcessMutation(GetDatabase(request.header.server_group),
                             request, result)) {
            FillMutationResult(request, kResultDatabaseFailure, 0u,
                               CurrentState(), result);
        }
        return QueueMutationResultOrReplay(request, result) ? 1 : 0;
    }

    if (stream->length() == static_cast<int>(sizeof(AcknowledgeRequest))) {
        AcknowledgeRequest request;
        std::memset(&request, 0, sizeof(request));
        if (stream->get_binary(&request, sizeof(request)) != 1 ||
            stream->length() != 0 ||
            !IsValidAcknowledgeRequest(request, user_idx)) {
            return 0;
        }
        return ProcessAcknowledge(GetDatabase(request.header.server_group),
                                  request) ? 1 : 0;
    }
    return 0;
}

}  // namespace account_quest_db
