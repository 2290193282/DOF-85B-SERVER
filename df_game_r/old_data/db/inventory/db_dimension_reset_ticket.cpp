#include "old_data/db/inventory/db_dimension_reset_ticket.h"

#include <cstring>
#include <locale>
#include <sstream>
#include <string>

#include "common/manager/global_data.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"

namespace dimension_reset_ticket_db {
namespace {

const char kTable[] = "cn12_dimension_reset_ticket";

template <typename T> std::string Number(T value) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << value;
    return out.str();
}

bool Sql(MySQL* database, const std::string& query) {
    return database && query.size() < 4096u &&
           database->set_query("%s", query.c_str()) &&
           database->exec_redacted();
}

MySQL* DatabaseFor(int server_group) {
    DBMgr* const manager = GlobalData::s_db_mgr;
    if (!manager || server_group < 0 || server_group >= 18) return 0;
    const ENUM_SERVER_GROUP group =
        static_cast<ENUM_SERVER_GROUP>(server_group);
    // The request carries an already authenticated character group.  The
    // ServerGroup helper may remap DEFAULT(0) through a mutable UID cache;
    // exact routing is required for both claim and character-owner checks.
    return manager->GetDBHandleExact(DB_HANDLE_2, group);
}

bool SchemaReady(MySQL* database) {
    if (!Sql(database,
             "SELECT ENGINE FROM information_schema.tables WHERE "
             "table_schema=DATABASE() AND table_name='" +
             std::string(kTable) + "' LIMIT 2") ||
        database->get_n_rows() != 1 || !database->fetch()) {
        return false;
    }
    char engine[16] = {};
    if (!database->get_str(0, engine, sizeof(engine)) ||
        std::strcmp(engine, "InnoDB") != 0 ||
        !Sql(database,
             "SELECT column_name,seq_in_index FROM "
             "information_schema.statistics WHERE table_schema=DATABASE() "
             "AND table_name='" + std::string(kTable) +
             "' AND index_name='PRIMARY' ORDER BY seq_in_index") ||
        database->get_n_rows() != 4) {
        return false;
    }
    const char* const expected[] = {
        "server_group", "charac_no", "item_id", "game_day"
    };
    for (unsigned index = 0; index < 4; ++index) {
        char column[32] = {};
        unsigned sequence = 0;
        if (!database->fetch() ||
            !database->get_str(0, column, sizeof(column)) ||
            !database->get_uint(1, sequence) ||
            std::strcmp(column, expected[index]) != 0 ||
            sequence != index + 1u) return false;
    }
    return true;
}

bool CharacterOwner(MySQL* database, const Request& request) {
    if (!Sql(database,
             "SELECT m_id FROM charac_info WHERE cn12_creation_ready=1 AND charac_no=" +
             Number(request.charac_no) + " AND delete_flag=0 LIMIT 2") ||
        database->get_n_rows() != 1 || !database->fetch()) {
        return false;
    }
    unsigned account_id = 0;
    return database->get_uint(0, account_id) &&
           account_id == request.account_id;
}

std::string Key(const Request& request) {
    return "server_group=" + Number(request.server_group) +
           " AND charac_no=" + Number(request.charac_no) +
           " AND item_id=" + Number(request.item_id) +
           " AND game_day=" + Number(request.game_day);
}

bool Load(MySQL* database, const Request& request, Result* result) {
    if (!Sql(database,
             "SELECT item_id,state FROM " + std::string(kTable) +
             " WHERE server_group=" + Number(request.server_group) +
             " AND charac_no=" + Number(request.charac_no) +
             " AND game_day=" + Number(request.game_day) +
             " AND item_id IN (10000681,10000682) LIMIT 3") ||
        database->get_n_rows() < 0 || database->get_n_rows() > 2) {
        return false;
    }
    for (int row = 0; row < database->get_n_rows(); ++row) {
        unsigned item_id = 0, state = 0;
        if (!database->fetch() || !database->get_uint(0, item_id) ||
            !database->get_uint(1, state) || !IsVoucher(item_id) ||
            (state != 1u && state != 2u)) {
            return false;
        }
        result->used_mask |= item_id == kBasicItem ? 1u : 2u;
    }
    return true;
}

uint32_t Claim(MySQL* database, const Request& request) {
    // INSERT IGNORE and the composite primary key arbitrate concurrent
    // channels atomically.  A reservation is intentionally fail-closed on
    // uncertain response; it is never silently recycled on a timer.
    const std::string insert =
        "INSERT IGNORE INTO " + std::string(kTable) +
        " (server_group,charac_no,item_id,game_day,state,claim_token,updated_at) "
        "VALUES (" + Number(request.server_group) + "," +
        Number(request.charac_no) + "," + Number(request.item_id) + "," +
        Number(request.game_day) + ",1," + Number(request.token) +
        ",UNIX_TIMESTAMP())";
    if (!Sql(database, insert)) return kDatabaseFailure;
    const unsigned long long affected = database->getAffectedRowCount();
    if (affected > 1u) return kDatabaseFailure;
    if (!Sql(database,
             "SELECT state,claim_token FROM " + std::string(kTable) +
             " WHERE " + Key(request) + " LIMIT 2") ||
        database->get_n_rows() != 1 || !database->fetch()) {
        return kDatabaseFailure;
    }
    unsigned state = 0;
    unsigned long long token = 0;
    if (!database->get_uint(0, state) ||
        !database->get_ulonglong(1, token) ||
        (state != 1u && state != 2u)) {
        return kDatabaseFailure;
    }
    if (affected == 1u && state == 1u && token == request.token)
        return kSuccess;
    // The DB worker may retry after a connection loss.  Re-reading the same
    // reserved token is idempotent, but the game dispatcher still applies a
    // successful ACK at most once for that pending token.
    if (affected == 0u && state == 1u && token == request.token)
        return kSuccess;
    return affected == 0u ? kDailyUsed : kDatabaseFailure;
}

uint32_t Release(MySQL* database, const Request& request) {
    if (!Sql(database,
             "DELETE FROM " + std::string(kTable) + " WHERE " +
             Key(request) + " AND state=1 AND claim_token=" +
             Number(request.token))) {
        return kDatabaseFailure;
    }
    return database->getAffectedRowCount() == 1u
        ? kSuccess : kDatabaseFailure;
}

uint32_t Finalize(MySQL* database, const Request& request) {
    if (!Sql(database,
             "UPDATE " + std::string(kTable) +
             " SET state=2,updated_at=UNIX_TIMESTAMP() WHERE " +
             Key(request) + " AND state=1 AND claim_token=" +
             Number(request.token))) {
        return kDatabaseFailure;
    }
    return database->getAffectedRowCount() == 1u
        ? kSuccess : kDatabaseFailure;
}

bool QueueResult(const Result& result) {
    if (!ValidResult(result)) return false;
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kInnerCode, result.request.user_idx);
    Result* const destination = reinterpret_cast<Result*>(
        guard.GetInBufferUntyped(static_cast<int>(sizeof(Result))));
    if (!destination) return false;
    *destination = result;
    return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}

}  // namespace

bool Queue(const Request& request) {
    if (!ValidRequest(request)) return false;
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kInnerCode, request.user_idx);
    Request* const destination = reinterpret_cast<Request*>(
        guard.GetInBufferUntyped(static_cast<int>(sizeof(Request))));
    if (!destination) return false;
    *destination = request;
    return queues->put(MsgQueueMgr::DB_Q, guard) == 1;
}

Database::Database()
    : TaiwanInterfaceDBDispatcher(
          static_cast<TaiwanInternalPack::T>(kInnerCode)) {}
Database::~Database() {}

int Database::dispatch(int signal, int user_idx, Stream* stream) {
    (void)signal;
    if (!stream || stream->length() != static_cast<int>(sizeof(Request)))
        return 0;
    Request request = {};
    if (stream->get_binary(&request, static_cast<int>(sizeof(request))) != 1 ||
        !ValidRequest(request) || request.user_idx != user_idx)
        return 0;

    Result result = {};
    result.request = request;
    result.code = kDatabaseFailure;
    MySQL* const database = DatabaseFor(request.server_group);
    if (SchemaReady(database)) {
        if (!CharacterOwner(database, request)) {
            result.code = kInvalid;
        } else if (request.operation == kLoad) {
            result.code = Load(database, request, &result)
                ? kSuccess : kDatabaseFailure;
        } else if (request.operation == kClaim) {
            result.code = Claim(database, request);
        } else if (request.operation == kRelease) {
            result.code = Release(database, request);
        } else if (request.operation == kFinalize) {
            result.code = Finalize(database, request);
        }
    }
    return QueueResult(result) ? 1 : 0;
}

}  // namespace dimension_reset_ticket_db
