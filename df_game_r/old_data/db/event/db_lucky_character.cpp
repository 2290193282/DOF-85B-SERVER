#include "old_data/db/event/db_lucky_character.h"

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

namespace lucky_character_db {
namespace {

const char kScheduleTable[] = "d_taiwan.cn_activate_character_schedule";

bool QueueResult(const Result& result) {
    if (!IsValidResult(result)) return false;
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    // Global schedule state must not be tied to a recycled player UID.
    Taiwan::internal_stream(guard, kTaiwanInnerCode, -1);
    Result* const destination = reinterpret_cast<Result*>(
        guard.GetInBufferUntyped(static_cast<int>(sizeof(Result))));
    if (!destination) return false;
    *destination = result;
    return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}

bool LoadSnapshot(MySQL* database, const Request& request, Result* result) {
    if (!database || !result || !IsValidRequest(request)) return false;
    if (!database->set_query(
            "seLect job_id,grow_type,starts_at_epoch,ends_at_epoch "
            "from %s where enabled=1 and server_group in (-1,%d) "
            "and starts_at_epoch<=%llu and ends_at_epoch>%llu "
            "order by id limit 129",
            kScheduleTable, request.header.server_group,
            static_cast<unsigned long long>(request.header.now_epoch),
            static_cast<unsigned long long>(request.header.now_epoch)) ||
        database->exec(true) != true) {
        return false;
    }
    const int count = database->get_n_rows();
    if (count < 0 || count > kMaximumSnapshotRows) return false;

    Result candidate = {};
    candidate.header = request.header;
    for (int index = 0; index < count; ++index) {
        if (database->fetch() != true) return false;
        int job_id = -1;
        int grow_type = -2;
        unsigned long long starts_at = 0;
        unsigned long long ends_at = 0;
        if (database->get_int(0, job_id) != true ||
            database->get_int(1, grow_type) != true ||
            database->get_ulonglong(2, starts_at) != true ||
            database->get_ulonglong(3, ends_at) != true ||
            job_id < 0 || job_id > 12 ||
            grow_type < -1 || grow_type > 15) {
            return false;
        }
        Row& row = candidate.rows[index];
        row.job_id = static_cast<int16_t>(job_id);
        row.grow_type = static_cast<int16_t>(grow_type);
        row.starts_at_epoch = static_cast<uint64_t>(starts_at);
        row.ends_at_epoch = static_cast<uint64_t>(ends_at);
        if (!IsValidRow(row, request.header.now_epoch)) return false;
        candidate.row_count = static_cast<uint16_t>(index + 1);
    }
    candidate.success = 1u;
    if (!IsValidResult(candidate)) return false;
    *result = candidate;
    return true;
}

}  // namespace

DBLuckyCharacter::DBLuckyCharacter()
    : TaiwanInterfaceDBDispatcher(
          static_cast<TaiwanInternalPack::T>(kTaiwanInnerCode)) {}

DBLuckyCharacter::~DBLuckyCharacter() {}

bool DBLuckyCharacter::QueueSnapshot(int server_group,
                                     uint64_t now_epoch,
                                     uint32_t token) {
    Request request = {};
    request.header.magic = kMessageMagic;
    request.header.version = kMessageVersion;
    request.header.token = token;
    request.header.server_group = server_group;
    request.header.now_epoch = now_epoch;
    if (!IsValidRequest(request)) return false;

    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    // DB_Q has the existing d_taiwan handle 1.  FEATURE_DB_Q deliberately
    // cannot access that handle, so adding a second connection is unnecessary.
    Taiwan::internal_stream(guard, kTaiwanInnerCode, -1);
    Request* const destination = reinterpret_cast<Request*>(
        guard.GetInBufferUntyped(static_cast<int>(sizeof(Request))));
    if (!destination) return false;
    *destination = request;
    return queues->put(MsgQueueMgr::DB_Q, guard) == 1;
}

int DBLuckyCharacter::dispatch(int signal,
                                int user_idx,
                                Stream* stream) {
    (void)signal;
    if (!stream || user_idx != -1 ||
        stream->length() != static_cast<int>(sizeof(Request))) {
        return 0;
    }
    Request request = {};
    if (stream->get_binary(&request, static_cast<int>(sizeof(request))) != 1 ||
        !IsValidRequest(request)) {
        return 0;
    }

    Result response = {};
    response.header = request.header;
    MySQL* const database = GlobalData::s_db_mgr
        ? GlobalData::s_db_mgr->GetDBHandle(DB_HANDLE_1, SERVER_GROUP_DEFAULT)
        : 0;
    (void)LoadSnapshot(database, request, &response);
    // A failed or oversized query returns success=0,row_count=0.  The game
    // owner never observes a half-fetched subset as an active roster.
    return QueueResult(response) ? 1 : 0;
}

}  // namespace lucky_character_db
