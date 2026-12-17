#include "old_data/db/dungeon/db_carrier_entry_quota.h"
#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "common/manager/global_tools.h"
#include "core/config/env/environment.h"
#include "old_data/db/core/mysql.h"
#include "old_data/PVF/map/datamanager/dungeon_runtime.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/log/format/log_manager.h"
#include <ctime>
#include <cstring>
#include <vector>

namespace carrier_entry_quota {
uint32_t CurrentEpoch() {
    const CEnvironment* const environment = G_CEnvironment();
    if (!environment) return 0u;
    const int hour = environment->get_fatigue_time();
    if (hour < 0 || hour > 23) return 0u;
    const std::time_t epoch = GetCurrentResetBaseTime(std::time(0), hour);
    return epoch > 0 && static_cast<uint64_t>(epoch) <= UINT32_MAX
        ? static_cast<uint32_t>(epoch) : 0u;
}

namespace {
bool Send(MsgQueueMgr::QUEUE_IDX queue, int uid, const Message& message) {
    StreamPool* const pool = GlobalData::stream_pool();
    Stream* const stream = pool ? pool->Acquire(__FILE__, __LINE__) : 0;
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    *guard << static_cast<int>(kDbSignal);
    *guard << uid;
    if (guard.put_binary(const_cast<Message*>(&message), sizeof(message)) != 1)
        return false;
    return GlobalData::msgq_mgr()->put(queue, guard) == 1;
}

bool Valid(const Message& message) {
    if (message.magic != kMagic || message.version != kVersion ||
        message.result != kRequest ||
        (message.operation != kLoad && message.operation != kCharge) ||
        !message.account_id || !message.charac_no ||
        !message.generation || !message.serial || !message.epoch ||
        message.server_group < 0 || message.server_group >= 18) return false;
    std::vector<dungeon_runtime::InCountRecord> records;
    if (!dungeon_runtime::GetDailyEntryQuotaRecords(&records) ||
        records.empty() || records.size() > kRowCount) return false;
    bool target = false;
    for (unsigned int i = 0; i < kRowCount; ++i) {
        if (i >= records.size()) {
            if (message.rows[i].dungeon_index || message.rows[i].maximum ||
                message.rows[i].used) return false;
            continue;
        }
        if (message.rows[i].dungeon_index !=
                static_cast<uint32_t>(records[i].dungeon_index) ||
            message.rows[i].maximum !=
                static_cast<uint32_t>(records[i].maximum_count) ||
            message.rows[i].used != 0u) return false;
        if (message.dungeon_index == message.rows[i].dungeon_index) target = true;
    }
    const uint32_t token = message.token[0] | message.token[1] |
                           message.token[2] | message.token[3];
    return message.operation == kLoad
        ? message.dungeon_index == 0u && token == 0u
        : target && token != 0u;
}

bool ReadRows(MySQL* database, Message& message) {
    for (unsigned int i = 0; i < kRowCount; ++i) {
        Row& row = message.rows[i];
        if (!row.dungeon_index) continue;
        if (!database->set_query(
                "select day_epoch,maximum_count,used_count from "
                "charac_carrier_entry_quota where charac_no=%u "
                "and dungeon_id=%u and account_id=%u",
                message.charac_no, row.dungeon_index, message.account_id) ||
            !database->exec(true) || database->get_n_rows() != 1 ||
            !database->fetch()) return false;
        unsigned int epoch = 0, maximum = 0, used = 0;
        if (!database->get_uint(0, epoch) || !database->get_uint(1, maximum) ||
            !database->get_uint(2, used) || epoch != message.epoch ||
            maximum != row.maximum || used > 127u) return false;
        row.used = used;
    }
    return true;
}

bool Execute(MySQL* database, Message& message) {
    if (!database || message.epoch != CurrentEpoch()) return false;
    // Account authority is the real DB2 character owner, not client data.
    if (!database->set_query(
            "select charac_no from charac_info where cn12_creation_ready=1 AND charac_no=%u and m_id=%u",
            message.charac_no, message.account_id) ||
        !database->exec(true) || database->get_n_rows() != 1) return false;

    // Each statement is independently atomic. The charge and journal are
    // ONE InnoDB INSERT with a trigger, never a multi-query transaction that
    // the legacy auto-reconnecting MySQL wrapper could silently split.
    if (message.operation == kLoad) {
        for (unsigned int i = 0; i < kRowCount; ++i) {
            const Row& row = message.rows[i];
            if (!row.dungeon_index) continue;
            if (!database->set_query(
                    "insert into charac_carrier_entry_quota "
                    "(charac_no,dungeon_id,account_id,day_epoch,maximum_count,used_count) "
                    "values(%u,%u,%u,%u,%u,0) on duplicate key update "
                    "used_count=if(account_id=values(account_id) and day_epoch<values(day_epoch),0,used_count),"
                    "maximum_count=if(account_id=values(account_id) and day_epoch<=values(day_epoch),values(maximum_count),maximum_count),"
                    "day_epoch=if(account_id=values(account_id),greatest(day_epoch,values(day_epoch)),day_epoch)",
                    message.charac_no, row.dungeon_index, message.account_id,
                    message.epoch, row.maximum) || !database->exec(true)) return false;
        }
    } else {
        unsigned int maximum = 0u;
        for (unsigned int i = 0; i < kRowCount; ++i)
            if (message.rows[i].dungeon_index == message.dungeon_index)
                maximum = message.rows[i].maximum;
        if (!database->set_query(
                "select maximum_count from charac_carrier_entry_quota "
                "where charac_no=%u and dungeon_id=%u and account_id=%u and day_epoch=%u",
                message.charac_no, message.dungeon_index, message.account_id, message.epoch) ||
            !database->exec(true) || database->get_n_rows() != 1 || !database->fetch()) return false;
        unsigned int persisted_maximum = 0u;
        if (!database->get_uint(0, persisted_maximum) || persisted_maximum != maximum) return false;
        // A duplicate token is validated by the BEFORE INSERT trigger before
        // taking its no-op path. In particular duplicate CMD37 cannot debit twice.
        if (!database->set_query(
                "insert into charac_carrier_entry_journal "
                "(charac_no,dungeon_id,entry_token,account_id,day_epoch,remaining_after) "
                "values(%u,%u,unhex('%08x%08x%08x%08x'),%u,%u,0) "
                "on duplicate key update entry_token=values(entry_token)",
                message.charac_no, message.dungeon_index,
                message.token[0], message.token[1], message.token[2], message.token[3],
                message.account_id, message.epoch) || !database->exec(true)) return false;
        if (!database->set_query(
                "select day_epoch from charac_carrier_entry_journal "
                "where charac_no=%u and dungeon_id=%u "
                "and entry_token=unhex('%08x%08x%08x%08x') and account_id=%u",
                message.charac_no, message.dungeon_index,
                message.token[0], message.token[1], message.token[2], message.token[3],
                message.account_id) || !database->exec(true) ||
            database->get_n_rows() != 1 || !database->fetch()) return false;
        unsigned int epoch = 0;
        if (!database->get_uint(0, epoch) || epoch != message.epoch) return false;
    }
    return ReadRows(database, message);
}
}

bool Queue(int uid, const Message& message) {
    return uid >= 0 && Valid(message) && Send(MsgQueueMgr::DB_Q, uid, message);
}

bool Database::dispatch(int signal, int uid, Stream* stream) {
    Message message;
    if (signal != kDbSignal || !stream ||
        stream->get_binary(&message, sizeof(message)) != 1 ||
        stream->length() != 0 || !Valid(message)) return false;
    MySQL* const database = GlobalData::s_db_mgr->GetDBHandle(
        static_cast<ENUM_DB_HANDLE_IDX>(2),
        static_cast<ENUM_SERVER_GROUP>(message.server_group));
    message.result = Execute(database, message) ? kSuccess : kDatabaseFailure;
    const bool sent = Send(MsgQueueMgr::DISPATCH_Q, uid, message);
    LogManager::logFormat(1, __FILE__, "carrier_entry_quota::Database", 0,
        "[CARRIER_QUOTA] op=%u char=%u dungeon=%u day=%u token=%08x%08x%08x%08x result=%u ack_queued=%d",
        message.operation, message.charac_no, message.dungeon_index, message.epoch,
        message.token[0], message.token[1], message.token[2], message.token[3],
        message.result, sent ? 1 : 0);
    return sent;
}
}
