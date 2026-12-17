#include "old_data/db/dungeon/db_tod_daily_clear.h"

#include <cstdio>
#include <cstring>
#include <ctime>

#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "common/manager/global_tools.h"
#include "core/config/env/environment.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/security/policy/service_restrict_manager_abi.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"

namespace tod_daily_clear {
namespace {

const char kTable[] = "charac_tod_daily_clear";

struct Legacy {
    uint32_t layer;
    uint32_t clear_time;
    Legacy() : layer(0u), clear_time(0u) {}
};

struct Row {
    uint32_t account_id;
    uint32_t epoch;
    uint32_t completed;
    uint32_t layer;
    uint32_t clear_time;
    unsigned char tokens[kDailyMaximum][16];
    unsigned char token_lengths[kDailyMaximum];
    Row() : account_id(0u), epoch(0u), completed(0u), layer(0u),
            clear_time(0u), tokens(), token_lengths() {}
};

bool Query(MySQL* db, const char* sql) {
    return db && db->set_query("%s", sql) && db->exec_redacted();
}

uint32_t NextEpoch(uint32_t epoch) {
    const std::time_t base = static_cast<std::time_t>(epoch);
    std::tm local = {};
    if (!localtime_r(&base, &local)) return 0u;
    ++local.tm_mday;
    local.tm_isdst = -1;
    const std::time_t next = std::mktime(&local);
    if (next <= base || static_cast<unsigned long long>(next) > UINT32_MAX)
        return 0u;
    return static_cast<uint32_t>(next);
}

bool Schema(MySQL* db) {
    if (!Query(db,
            "SELECT engine FROM information_schema.tables "
            "WHERE table_schema=DATABASE() AND "
            "table_name='charac_tod_daily_clear' LIMIT 2") ||
        db->get_n_rows() != 1 || !db->fetch()) return false;
    char engine[16] = {};
    if (!db->get_str(0, engine, sizeof(engine)) ||
        std::strcmp(engine, "InnoDB") != 0) return false;
    if (!Query(db,
            "SELECT column_name,column_type,is_nullable,column_key "
            "FROM information_schema.columns WHERE table_schema=DATABASE() "
            "AND table_name='charac_tod_daily_clear'") ||
        db->get_n_rows() != 9) return false;
    static const char* const names[9] = {
        "charac_no", "account_id", "day_epoch", "completed_count",
        "last_clear_layer", "last_clear_time", "token1", "token2", "token3"
    };
    bool seen[9] = {};
    unsigned primary_count = 0u;
    for (int index = 0; index < 9; ++index) {
        if (!db->fetch()) return false;
        char name[40] = {}, type[40] = {}, nullable[8] = {}, key[8] = {};
        if (!db->get_str(0, name, sizeof(name)) ||
            !db->get_str(1, type, sizeof(type)) ||
            !db->get_str(2, nullable, sizeof(nullable)) ||
            !db->get_str(3, key, sizeof(key)) ||
            std::strcmp(nullable, "NO") != 0) return false;
        unsigned field = 0u;
        while (field < 9u && std::strcmp(name, names[field]) != 0) ++field;
        if (field == 9u || seen[field]) return false;
        seen[field] = true;
        if (std::strcmp(key, "PRI") == 0) ++primary_count;
        if ((field == 0u || field == 2u) !=
            (std::strcmp(key, "PRI") == 0)) return false;
        if (field >= 6u) {
            if (std::strcmp(type, "varbinary(16)") != 0) return false;
        } else if ((field == 3u || field == 4u)
                       ? (std::strncmp(type, "tinyint(", 8) != 0 ||
                          !std::strstr(type, "unsigned"))
                       : (std::strncmp(type, "int(", 4) != 0 ||
                          !std::strstr(type, "unsigned"))) {
            return false;
        }
    }
    return primary_count == 2u;
}

bool CharacterOwner(MySQL* db, const Message& request) {
    return db && db->set_query(
               "SELECT m_id FROM charac_info WHERE cn12_creation_ready=1 AND charac_no=%u AND delete_flag=0 LIMIT 2", request.charac_no) &&
           db->exec_redacted() && db->get_n_rows() == 1 && db->fetch() &&
           [&]() {
               uint32_t owner = 0u;
               return db->get_uint(0, owner) && owner == request.account_id;
           }();
}

bool ReadLegacy(MySQL* db, uint32_t character, Legacy* out) {
    if (!out || !db || !db->set_query(
            "SELECT IFNULL(last_clear_layer,0),"
            "IFNULL(UNIX_TIMESTAMP(last_clear_date),0) "
            "FROM charac_tower_despair WHERE charac_no=%u LIMIT 2",
            character) || !db->exec_redacted()) return false;
    if (db->get_n_rows() == 0) {
        *out = Legacy();
        return true;
    }
    Legacy value;
    if (db->get_n_rows() != 1 || !db->fetch() ||
        !db->get_uint(0, value.layer) || value.layer > 100u ||
        !db->get_uint(1, value.clear_time)) return false;
    *out = value;
    return true;
}

bool ReadPreviousDay(MySQL* db, const Message& request, Legacy* out,
                     bool* found) {
    if (!db || !out || !found || !db->set_query(
            "SELECT account_id,last_clear_layer,last_clear_time "
            "FROM charac_tod_daily_clear WHERE charac_no=%u "
            "AND day_epoch<%u ORDER BY day_epoch DESC LIMIT 1",
            request.charac_no, request.day_epoch) || !db->exec_redacted())
        return false;
    *found = db->get_n_rows() == 1;
    *out = Legacy();
    if (!*found) return db->get_n_rows() == 0;
    uint32_t account = 0u;
    return db->fetch() && db->get_uint(0, account) &&
           account == request.account_id &&
           db->get_uint(1, out->layer) && out->layer <= 100u &&
           db->get_uint(2, out->clear_time);
}

bool InitializeDay(MySQL* db, const Message& request,
                   const Legacy& baseline) {
    // The old charac_tower_despair table is MyISAM and still receives async
    // absolute snapshots. There is deliberately no cross-table transaction.
    // One InnoDB row per reset day preserves previous-day tokens when a
    // 05:59 clear reaches DB_Q after 06:00. New-day count always starts zero.
    return db && db->set_query(
        "INSERT INTO charac_tod_daily_clear "
        "(charac_no,account_id,day_epoch,completed_count,last_clear_layer,"
        "last_clear_time,token1,token2,token3) "
        "VALUES(%u,%u,%u,0,%u,%u,'','','') "
        "ON DUPLICATE KEY UPDATE charac_no=charac_no",
        request.charac_no, request.account_id, request.day_epoch,
        baseline.layer, baseline.clear_time) && db->exec_redacted();
}

bool ReadRow(MySQL* db, const Message& request, Row* out) {
    if (!out || !db || !db->set_query(
            "SELECT account_id,day_epoch,completed_count,last_clear_layer,"
            "last_clear_time,token1,token2,token3 FROM %s "
            "WHERE charac_no=%u AND day_epoch=%u LIMIT 2", kTable,
            request.charac_no, request.day_epoch) ||
        !db->exec_redacted() || db->get_n_rows() != 1 || !db->fetch())
        return false;
    Row row;
    if (!db->get_uint(0, row.account_id) ||
        row.account_id != request.account_id ||
        !db->get_uint(1, row.epoch) ||
        !db->get_uint(2, row.completed) || row.completed > kDailyMaximum ||
        !db->get_uint(3, row.layer) || row.layer > 100u ||
        !db->get_uint(4, row.clear_time)) return false;
    for (unsigned index = 0; index < kDailyMaximum; ++index) {
        const int length = db->get_binary_length(5 + index);
        if (length != 0 && length != 16) return false;
        row.token_lengths[index] = static_cast<unsigned char>(length);
        if (length == 16 &&
            !db->get_binary(5 + index, row.tokens[index], 16)) return false;
    }
    *out = row;
    return true;
}

unsigned ForwardDistance(uint32_t from, uint32_t to) {
    if (from > 100u || !to || to > 100u) return 101u;
    if (from == to) return 0u;
    if (!from) return to;
    return to > from ? to - from : 100u - from + to;
}

bool ReconcileProgress(MySQL* db, const Message& request,
                       const Legacy& source, bool count_this_day,
                       uint32_t next_epoch, Row* out) {
    // Re-read after each CAS. The previous day's InnoDB row or a late MyISAM
    // absolute snapshot may move the completed floor forward, but an older
    // snapshot can never roll it backward. Prior-day progress does not debit
    // the new day's successful-clear count.
    for (int attempt = 0; attempt < 4; ++attempt) {
        Row row;
        if (!ReadRow(db, request, &row) || row.epoch != request.day_epoch)
            return false;
        if (!source.clear_time || source.clear_time >= next_epoch ||
            source.clear_time < row.clear_time) {
            *out = row;
            return true;
        }
        if (!source.layer) return false;
        const bool charge = count_this_day &&
                            source.clear_time >= request.day_epoch;
        const unsigned distance = ForwardDistance(row.layer, source.layer);
        unsigned updated_count = row.completed;
        if (!distance) {
            // Fresh migration cannot reconstruct the old table's number of
            // clears; it must count at least the known successful clear.
            if (charge && !updated_count) updated_count = 1u;
            else {
                *out = row;
                return true;
            }
        } else if (distance <= kDailyMaximum &&
                   (!charge || distance <= kDailyMaximum - updated_count)) {
            if (charge) updated_count += distance;
        } else {
            // Ambiguous (>3 floors) or over-quota progress must not
            // silently permit another floor. Fail closed for investigation.
            return false;
        }
        if (!db->set_query(
                "UPDATE charac_tod_daily_clear SET completed_count=%u,"
                "last_clear_layer=%u,last_clear_time=%u "
                "WHERE charac_no=%u AND account_id=%u AND day_epoch=%u "
                "AND completed_count=%u AND last_clear_layer=%u "
                "AND last_clear_time=%u AND last_clear_time<=%u",
                updated_count, source.layer, source.clear_time,
                request.charac_no, request.account_id, request.day_epoch,
                row.completed, row.layer, row.clear_time,
                source.clear_time) ||
            !db->exec_redacted()) return false;
        // A competing channel may have won the CAS. Read again instead of
        // treating a zero affected-row count as a newly permitted clear.
    }
    return false;
}

void TokenBytes(const uint32_t (&words)[4], unsigned char (&bytes)[16]) {
    for (unsigned i = 0; i < 4; ++i) {
        bytes[i * 4] = static_cast<unsigned char>(words[i] >> 24);
        bytes[i * 4 + 1] = static_cast<unsigned char>(words[i] >> 16);
        bytes[i * 4 + 2] = static_cast<unsigned char>(words[i] >> 8);
        bytes[i * 4 + 3] = static_cast<unsigned char>(words[i]);
    }
}

bool HasCommittedToken(const Row& row, const Message& request) {
    unsigned char bytes[16] = {};
    TokenBytes(request.clear_token, bytes);
    for (unsigned index = 0; index < kDailyMaximum; ++index)
        if (row.token_lengths[index] == 16 &&
            std::memcmp(row.tokens[index], bytes, sizeof(bytes)) == 0)
            return true;
    return false;
}

uint32_t AdoptRecordedClear(MySQL* db, const Message& request, Row* row) {
    // The prior MyISAM save may have reached DB_Q ahead of this commit, then
    // moved on to a newer day's clear. The exact same layer/second in this
    // durable day row is the authority: attach only its empty token slot,
    // never increment its already charged count or overwrite another token.
    if (row->layer != request.last_clear_layer ||
        row->clear_time != request.clear_time ||
        row->completed == 0u || row->completed > kDailyMaximum)
        return kConflict;
    const unsigned slot = row->completed - 1u;
    if (row->token_lengths[slot] != 0u) return kConflict;
    static const char* const columns[kDailyMaximum] = {
        "token1", "token2", "token3"
    };
    char token[33] = {};
    const int length = std::snprintf(token, sizeof(token),
        "%08x%08x%08x%08x", request.clear_token[0], request.clear_token[1],
        request.clear_token[2], request.clear_token[3]);
    if (length != 32) return kDatabaseFailure;
    if (!db->set_query(
            "UPDATE charac_tod_daily_clear SET %s=UNHEX('%s') "
            "WHERE charac_no=%u AND account_id=%u AND day_epoch=%u "
            "AND completed_count=%u AND last_clear_layer=%u "
            "AND last_clear_time=%u AND %s='' "
            "AND token1<>UNHEX('%s') AND token2<>UNHEX('%s') "
            "AND token3<>UNHEX('%s')",
            columns[slot], token, request.charac_no, request.account_id,
            request.day_epoch, row->completed, row->layer, row->clear_time,
            columns[slot], token, token, token) || !db->exec_redacted() ||
        !ReadRow(db, request, row) || row->epoch != request.day_epoch)
        return kDatabaseFailure;
    return HasCommittedToken(*row, request) ? kOk : kConflict;
}

uint32_t Commit(MySQL* db, const Message& request, Row* row,
                uint32_t next_epoch) {
    if (HasCommittedToken(*row, request)) return kOk;
    if (row->layer == request.cleared_layer &&
        row->clear_time == request.clear_time)
        return AdoptRecordedClear(db, request, row);
    if (row->completed >= kDailyMaximum) return kQuota;
    const uint32_t expected = row->layer == 100u ? 1u : row->layer + 1u;
    if (expected != request.cleared_layer) return kConflict;
    const uint32_t now = static_cast<uint32_t>(std::time(0));
    if (request.clear_time < request.day_epoch ||
        request.clear_time >= next_epoch ||
        request.clear_time > now + 5u ||
        request.clear_time < row->clear_time) return kConflict;
    char token[33] = {};
    const int length = std::snprintf(token, sizeof(token),
        "%08x%08x%08x%08x", request.clear_token[0], request.clear_token[1],
        request.clear_token[2], request.clear_token[3]);
    if (length != 32) return kDatabaseFailure;
    // One InnoDB row update is the complete debit. MySQL's retry/reconnect
    // can replay this statement, so the token exclusion is in its own WHERE.
    // The three token slots are assigned before count increments (MySQL's
    // single-table assignment order); the count is updated last.
    if (!db->set_query(
            "UPDATE charac_tod_daily_clear SET "
            "token1=IF(completed_count=0,UNHEX('%s'),token1),"
            "token2=IF(completed_count=1,UNHEX('%s'),token2),"
            "token3=IF(completed_count=2,UNHEX('%s'),token3),"
            "last_clear_layer=%u,last_clear_time=%u,"
            "completed_count=completed_count+1 "
            "WHERE charac_no=%u AND account_id=%u AND day_epoch=%u "
            "AND completed_count<3 AND last_clear_layer=%u "
            "AND token1<>UNHEX('%s') AND token2<>UNHEX('%s') "
            "AND token3<>UNHEX('%s')",
            token, token, token, request.last_clear_layer,
            request.clear_time, request.charac_no, request.account_id,
            request.day_epoch, row->layer, token, token, token) ||
        !db->exec_redacted()) return kDatabaseFailure;
    if (!ReadRow(db, request, row) || row->epoch != request.day_epoch)
        return kDatabaseFailure;
    if (HasCommittedToken(*row, request)) return kOk;
    if (row->completed >= kDailyMaximum) return kQuota;
    return kConflict;
}

uint32_t Execute(MySQL* db, const Message& request, Row* out) {
    if (!db || !out) return kDatabaseFailure;
    const uint32_t current = CurrentEpoch();
    if (!current) return kDatabaseFailure;
    const uint32_t previous = EpochForTime(current - 1u);
    const bool current_day = request.day_epoch == current;
    const bool late_previous = request.operation == kCommit &&
                               request.day_epoch == previous &&
                               request.clear_time < current;
    if (!current_day && !late_previous) return kStaleEpoch;
    const uint32_t next = NextEpoch(request.day_epoch);
    if (!next || (late_previous && next != current) ||
        (request.operation == kCommit &&
         EpochForTime(request.clear_time) != request.day_epoch))
        return kStaleEpoch;
    if (!Schema(db) || !CharacterOwner(db, request)) return kDatabaseFailure;
    Legacy legacy;
    Legacy previous_state;
    bool has_previous = false;
    if (!ReadLegacy(db, request.charac_no, &legacy) ||
        legacy.clear_time > static_cast<uint32_t>(std::time(0)) + 5u ||
        !ReadPreviousDay(db, request, &previous_state, &has_previous) ||
        previous_state.clear_time > static_cast<uint32_t>(std::time(0)) + 5u)
        return kDatabaseFailure;
    const Legacy baseline = has_previous ? previous_state
        : (legacy.clear_time < next ? legacy : Legacy());
    if (!InitializeDay(db, request, baseline) ||
        !ReconcileProgress(db, request, previous_state, false, next, out) ||
        !ReconcileProgress(db, request, legacy, true, next, out))
        return kDatabaseFailure;
    if (request.operation == kLoad) return kOk;
    return Commit(db, request, out, next);
}

bool Send(MsgQueueMgr::QUEUE_IDX queue, const Message& message) {
    StreamPool* const pool = GlobalData::stream_pool();
    MsgQueueMgr* const queues = GlobalData::msgq_mgr();
    if (!pool || !queues) return false;
    Stream* const stream = pool->Acquire(__FILE__, __LINE__);
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    Taiwan::internal_stream(guard, kTaiwanInnerCode, -1);
    void* const destination = guard.GetInBufferUntyped(sizeof(message));
    if (!destination) return false;
    std::memcpy(destination, &message, sizeof(message));
    return queues->put(queue, guard) == 1;
}

}  // namespace

uint32_t EpochForTime(uint32_t event_time) {
    const CEnvironment* const environment = G_CEnvironment();
    if (!environment) return 0u;
    const int hour = environment->get_fatigue_time();
    if (hour < 0 || hour > 23) return 0u;
    const std::time_t event = static_cast<std::time_t>(event_time);
    const std::time_t start = GetCurrentResetBaseTime(event, hour);
    if (start <= 0 || static_cast<unsigned long long>(start) > UINT32_MAX)
        return 0u;
    return static_cast<uint32_t>(start);
}

uint32_t CurrentEpoch() {
    const std::time_t now = std::time(0);
    if (now <= 0 || static_cast<unsigned long long>(now) > UINT32_MAX)
        return 0u;
    return EpochForTime(static_cast<uint32_t>(now));
}

bool QueueRequest(const Message& request) {
    return ValidRequest(request) && Send(MsgQueueMgr::DB_Q, request);
}

Database::Database()
    : TaiwanInterfaceDBDispatcher(
          static_cast<TaiwanInternalPack::T>(kTaiwanInnerCode)) {}

Database::~Database() {}

int Database::dispatch(int signal, int user_idx, Stream* stream) {
    (void)signal;
    if (user_idx != -1 || !stream ||
        stream->length() != static_cast<int>(sizeof(Message))) return 0;
    Message request = {};
    if (stream->get_binary(&request, sizeof(request)) != 1 ||
        !ValidRequest(request)) return 0;
    Message reply = request;
    reply.completed_count = 0u;
    reply.last_clear_layer = 0u;
    reply.last_clear_time = 0u;
    DBMgr* const manager = GlobalData::s_db_mgr;
    MySQL* const db = manager ? manager->GetDBHandleExact(
        DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(request.server_group)) : 0;
    Row row;
    try {
        reply.result = Execute(db, request, &row);
        if (reply.result == kOk || reply.result == kQuota ||
            reply.result == kConflict) {
            reply.completed_count = row.completed;
            reply.last_clear_layer = row.layer;
            reply.last_clear_time = row.clear_time;
        }
    } catch (...) {
        reply.result = kDatabaseFailure;
    }
    return ValidReply(reply) && Send(MsgQueueMgr::DISPATCH_Q, reply) ? 1 : 0;
}

}  // namespace tod_daily_clear
