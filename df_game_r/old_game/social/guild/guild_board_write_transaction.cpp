#include "old_game/social/guild/guild_board_write_transaction.h"

#include <map>

#include "infra/concurrent/thread/mutex.h"

namespace {

struct PendingRecord {
    PendingRecord()
        : identity(),
          local_generation(0u),
          started_at(0u),
          send_result(0),
          send_result_observed(false) {}

    oldsrv::guild_board_write_transaction::SessionIdentity identity;
    uint64_t local_generation;
    uint32_t started_at;
    int send_result;
    bool send_result_observed;
};

Mutex& PendingMutex() {
    static Mutex mutex;
    return mutex;
}

std::map<int, PendingRecord>& PendingRecords() {
    static std::map<int, PendingRecord> records;
    return records;
}

uint64_t& NextLocalGeneration() {
    static uint64_t generation = 0u;
    return generation;
}

bool IsIdentityValid(
    const oldsrv::guild_board_write_transaction::SessionIdentity& identity) {
    return identity.user_instance != 0u && identity.route_uid >= 0 &&
           identity.unique_id >= 0 && identity.server_group >= 0 &&
           identity.account_id != 0u &&
           identity.charac_no != 0u && identity.guild_key != 0u &&
           identity.login_time > 0 && identity.login_tick > 0;
}

bool IsSameIdentity(
    const oldsrv::guild_board_write_transaction::SessionIdentity& left,
    const oldsrv::guild_board_write_transaction::SessionIdentity& right) {
    return left.user_instance == right.user_instance &&
           left.route_uid == right.route_uid &&
           left.unique_id == right.unique_id &&
           left.server_group == right.server_group &&
           left.account_id == right.account_id &&
           left.charac_no == right.charac_no &&
           left.guild_key == right.guild_key &&
           left.login_time == right.login_time &&
           left.login_tick == right.login_tick;
}

bool IsExpired(uint32_t now_seconds, uint32_t started_at) {
    return static_cast<uint32_t>(now_seconds - started_at) >=
           static_cast<uint32_t>(
               oldsrv::guild_board_write_transaction::
                   kPendingReplyTimeoutSeconds);
}

size_t ExpireLocked(uint32_t now_seconds) {
    std::map<int, PendingRecord>& records = PendingRecords();
    size_t removed = 0u;
    std::map<int, PendingRecord>::iterator current = records.begin();
    while (current != records.end()) {
        if (IsExpired(now_seconds, current->second.started_at)) {
            std::map<int, PendingRecord>::iterator expired = current++;
            records.erase(expired);
            ++removed;
        } else {
            ++current;
        }
    }
    return removed;
}

void CopyView(const PendingRecord& record,
              oldsrv::guild_board_write_transaction::PendingView* view) {
    if (!view) {
        return;
    }
    view->identity = record.identity;
    view->local_generation = record.local_generation;
    view->started_at = record.started_at;
    view->send_result = record.send_result;
    view->send_result_observed = record.send_result_observed;
}

}  // namespace

namespace oldsrv {
namespace guild_board_write_transaction {

SessionIdentity::SessionIdentity()
    : user_instance(0u),
      route_uid(-1),
      unique_id(-1),
      server_group(-1),
      account_id(0u),
      charac_no(0u),
      guild_key(0u),
      login_time(0),
      login_tick(0) {}

PendingView::PendingView()
    : identity(),
      local_generation(0u),
      started_at(0u),
      send_result(0),
      send_result_observed(false) {}

BeginResult Begin(const SessionIdentity& identity, uint32_t now_seconds) {
    if (!IsIdentityValid(identity)) {
        return BEGIN_INVALID_IDENTITY;
    }

    MutexGuard guard(&PendingMutex());
    ExpireLocked(now_seconds);
    std::map<int, PendingRecord>& records = PendingRecords();
    if (records.find(identity.route_uid) != records.end()) {
        return BEGIN_ALREADY_PENDING;
    }

    PendingRecord record;
    record.identity = identity;
    record.started_at = now_seconds;
    record.local_generation = ++NextLocalGeneration();
    if (record.local_generation == 0u) {
        record.local_generation = ++NextLocalGeneration();
    }
    records[identity.route_uid] = record;
    return BEGIN_ACCEPTED;
}

bool RecordSendResult(const SessionIdentity& identity, int send_result) {
    MutexGuard guard(&PendingMutex());
    std::map<int, PendingRecord>& records = PendingRecords();
    const std::map<int, PendingRecord>::iterator found =
        records.find(identity.route_uid);
    if (found == records.end() ||
        !IsSameIdentity(found->second.identity, identity)) {
        return false;
    }
    found->second.send_result = send_result;
    found->second.send_result_observed = true;
    return true;
}

ConsumeResult Consume(const SessionIdentity& current_identity,
                      uint32_t reply_charac_no,
                      uint32_t now_seconds,
                      PendingView* consumed) {
    if (!IsIdentityValid(current_identity) || reply_charac_no == 0u) {
        return CONSUME_IDENTITY_MISMATCH;
    }

    MutexGuard guard(&PendingMutex());
    std::map<int, PendingRecord>& records = PendingRecords();
    const std::map<int, PendingRecord>::iterator found =
        records.find(current_identity.route_uid);
    if (found == records.end()) {
        return CONSUME_NO_PENDING;
    }
    if (IsExpired(now_seconds, found->second.started_at)) {
        records.erase(found);
        return CONSUME_EXPIRED;
    }
    if (!IsSameIdentity(found->second.identity, current_identity) ||
        found->second.identity.charac_no != reply_charac_no) {
        return CONSUME_IDENTITY_MISMATCH;
    }

    CopyView(found->second, consumed);
    records.erase(found);
    return CONSUME_MATCHED;
}

bool CancelBeforeSend(const SessionIdentity& identity) {
    MutexGuard guard(&PendingMutex());
    std::map<int, PendingRecord>& records = PendingRecords();
    const std::map<int, PendingRecord>::iterator found =
        records.find(identity.route_uid);
    if (found == records.end() ||
        !IsSameIdentity(found->second.identity, identity) ||
        found->second.send_result_observed) {
        return false;
    }
    records.erase(found);
    return true;
}

size_t Expire(uint32_t now_seconds) {
    MutexGuard guard(&PendingMutex());
    return ExpireLocked(now_seconds);
}

bool ClearSession(const SessionIdentity& identity) {
    MutexGuard guard(&PendingMutex());
    std::map<int, PendingRecord>& records = PendingRecords();
    const std::map<int, PendingRecord>::iterator found =
        records.find(identity.route_uid);
    if (found == records.end() ||
        !IsSameIdentity(found->second.identity, identity)) {
        return false;
    }
    records.erase(found);
    return true;
}

}  // namespace guild_board_write_transaction
}  // namespace oldsrv
