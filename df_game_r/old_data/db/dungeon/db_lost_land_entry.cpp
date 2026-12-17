#include "old_data/db/dungeon/db_lost_land_entry.h"

#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "common/manager/global_tools.h"
#include "core/config/env/environment.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/log/format/log_manager.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "old_data/PVF/map/datamanager/dungeon_runtime.h"
#include "old_data/db/core/mysql.h"
#include "old_game/dungeon/instance/lost_land_entry_policy.h"

#include <cstring>
#include <ctime>

namespace lost_land_entry {

uint32_t CurrentDayEpoch() {
    const CEnvironment* const environment = G_CEnvironment();
    if (!environment) return 0u;
    const int reset_hour = environment->get_fatigue_time();
    if (reset_hour < 0 || reset_hour > 23) return 0u;
    const std::time_t epoch =
        GetCurrentResetBaseTime(std::time(0), reset_hour);
    return epoch > 0 && static_cast<uint64_t>(epoch) <= UINT32_MAX
               ? static_cast<uint32_t>(epoch)
               : 0u;
}

namespace {

bool Send(MsgQueueMgr::QUEUE_IDX queue, int user_idx,
          const Message& message) {
    StreamPool* const pool = GlobalData::stream_pool();
    Stream* const stream = pool ? pool->Acquire(__FILE__, __LINE__) : 0;
    if (!stream) return false;
    CStreamGuard guard(stream, true);
    *guard << static_cast<int>(kDbSignal);
    *guard << user_idx;
    if (guard.put_binary(const_cast<Message*>(&message), sizeof(message)) != 1)
        return false;
    return GlobalData::msgq_mgr()->put(queue, guard) == 1;
}

bool ResolveOwner(uint32_t* dungeon_index) {
    if (!dungeon_index) return false;
    dungeon_runtime::InCountRecord record;
    if (!dungeon_runtime::GetLostLandInCountRecord(&record) ||
        record.dungeon_index <= 0 || record.dungeon_index > 65535 ||
        record.channel_type != 0 ||
        record.maximum_count != policy::kDisplayedMaximum ||
        record.reset_value != 0) {
        return false;
    }
    *dungeon_index = static_cast<uint32_t>(record.dungeon_index);
    return true;
}

bool ValidRequest(const Message& message) {
    uint32_t dungeon_index = 0u;
    if (message.magic != kMagic || message.version != kVersion ||
        message.result != kRequest ||
        (message.operation != kLoad && message.operation != kEarnBonus &&
         message.operation != kCharge) ||
        !message.account_id || !message.charac_no || !message.session_id ||
        !message.generation || !message.serial || !message.day_epoch ||
        message.server_group < 0 || message.server_group >= 18 ||
        message.reserved_47 != 0u || message.free_used != 0u ||
        message.bonus_earned != 0u || message.bonus_used != 0u ||
        !ResolveOwner(&dungeon_index) ||
        message.dungeon_index != dungeon_index) {
        return false;
    }
    const uint32_t token = message.token[0] | message.token[1] |
                           message.token[2] | message.token[3];
    if (message.operation == kCharge) return token != 0u;
    if (token != 0u) return false;
    return message.operation != kEarnBonus ||
           message.used_fatigue >= policy::kFatigueThreshold;
}

bool ReadState(MySQL* database, Message* message) {
    if (!database || !message ||
        !database->set_query(
            "select day_epoch,free_used,bonus_earned,bonus_used from "
            "charac_lost_land_entry where charac_no=%u and account_id=%u",
            message->charac_no, message->account_id) ||
        !database->exec(true) || database->get_n_rows() != 1 ||
        !database->fetch()) {
        return false;
    }
    unsigned int day_epoch = 0u;
    unsigned char free_used = 0u;
    unsigned char bonus_earned = 0u;
    unsigned char bonus_used = 0u;
    if (!database->get_uint(0, day_epoch) ||
        !database->get_ubyte(1, free_used) ||
        !database->get_ubyte(2, bonus_earned) ||
        !database->get_ubyte(3, bonus_used)) {
        return false;
    }
    policy::DailyState state = {free_used, bonus_earned, bonus_used};
    if (day_epoch != message->day_epoch || !policy::IsValid(state))
        return false;
    message->free_used = free_used;
    message->bonus_earned = bonus_earned;
    message->bonus_used = bonus_used;
    return true;
}

bool Execute(MySQL* database, Message* message) {
    if (!database || !message || message->day_epoch != CurrentDayEpoch())
        return false;
    if (!database->set_query(
            "select charac_no from charac_info where cn12_creation_ready=1 AND charac_no=%u and m_id=%u",
            message->charac_no, message->account_id) ||
        !database->exec(true) || database->get_n_rows() != 1) {
        return false;
    }

    const unsigned int fatigue_bonus =
        message->used_fatigue >= policy::kFatigueThreshold ? 1u : 0u;
    if (message->operation == kLoad) {
        if (!database->set_query(
                "insert into charac_lost_land_entry "
                "(charac_no,account_id,day_epoch,free_used,bonus_earned,bonus_used) "
                "values(%u,%u,%u,0,%u,0) on duplicate key update "
                "free_used=if(account_id=values(account_id) and day_epoch<values(day_epoch),0,free_used),"
                "bonus_used=if(account_id=values(account_id) and day_epoch<values(day_epoch),0,bonus_used),"
                "bonus_earned=if(account_id=values(account_id),"
                "if(day_epoch<values(day_epoch),values(bonus_earned),"
                "greatest(bonus_earned,values(bonus_earned))),bonus_earned),"
                "day_epoch=if(account_id=values(account_id),"
                "greatest(day_epoch,values(day_epoch)),day_epoch)",
                message->charac_no, message->account_id,
                message->day_epoch, fatigue_bonus) ||
            !database->exec(true)) {
            return false;
        }
    } else if (message->operation == kEarnBonus) {
        if (!database->set_query(
                "update charac_lost_land_entry set bonus_earned=1 "
                "where charac_no=%u and account_id=%u and day_epoch=%u",
                message->charac_no, message->account_id,
                message->day_epoch) || !database->exec(true)) {
            return false;
        }
    } else {
        if (!database->set_query(
                "insert into charac_lost_land_entry_journal "
                "(charac_no,entry_token,account_id,day_epoch,remaining_after) "
                "values(%u,unhex('%08x%08x%08x%08x'),%u,%u,0) "
                "on duplicate key update entry_token=values(entry_token)",
                message->charac_no, message->token[0], message->token[1],
                message->token[2], message->token[3], message->account_id,
                message->day_epoch) || !database->exec(true)) {
            return false;
        }
    }
    return ReadState(database, message);
}

}  // namespace

bool Queue(int user_idx, const Message& message) {
    return user_idx >= 0 && ValidRequest(message) &&
           Send(MsgQueueMgr::DB_Q, user_idx, message);
}

bool Database::dispatch(int signal, int user_idx, Stream* stream) {
    Message message;
    if (signal != kDbSignal || !stream ||
        stream->get_binary(&message, sizeof(message)) != 1 ||
        stream->length() != 0 || !ValidRequest(message)) {
        return false;
    }
    MySQL* const database = GlobalData::s_db_mgr->GetDBHandle(
        static_cast<ENUM_DB_HANDLE_IDX>(2),
        static_cast<ENUM_SERVER_GROUP>(message.server_group));
    message.result = Execute(database, &message) ? kSuccess : kDatabaseFailure;
    const bool sent = Send(MsgQueueMgr::DISPATCH_Q, user_idx, message);
    LogManager::logFormat(
        1, __FILE__, "lost_land_entry::Database", 0,
        "[LOST_LAND_ENTRY] op=%u char=%u dungeon=%u day=%u result=%u ack_queued=%d",
        message.operation, message.charac_no, message.dungeon_index,
        message.day_epoch, message.result, sent ? 1 : 0);
    return sent;
}

}  // namespace lost_land_entry
