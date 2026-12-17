#include "db_event380.h"
#include "common/config.h"
#ifndef EVENT380_DB_CORE_TEST
#include "common/manager/global_data.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/mysql.h"
#include "old_data/db/core/db_legacy_feature_fence.h"
#include "old_data/db/inventory/db_inventory_mutation_barrier.h"
#include "infra/security/policy/checksum.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#endif
#include <cstring>
#include <climits>
#include <sstream>
#include <locale>

namespace event380_db {
namespace {
const char* const kPoolTable = "taiwan_login.cn12_event380_pool";
const char* const kAccountTable = "taiwan_login.cn12_event380_account";
const char* const kDailyTable = "taiwan_login.cn12_event380_daily";
const char* const kEntitlementTable = "taiwan_login.cn12_event380_entitlement";
const char* const kAttemptTable = "taiwan_login.cn12_event380_attempt";
const char* const kClearTable = "taiwan_login.cn12_event380_clear";
const char* const kNoticeTable = "taiwan_login.cn12_event380_notice";


template <class V> std::string Num(V n) {
  std::ostringstream s;
  s.imbue(std::locale::classic());
  s << n;
  return s.str();
}


std::string Hex(const void* v, size_t n) {
  const uint8_t* p = static_cast<const uint8_t*>(v);
  const char* h = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; ++i) {
    s += h[p[i] >> 4];
    s += h[p[i] & 15];
  }
  return s;
}


bool Sql(MySQL* d, const std::string& q) {
  return d && q.size() < 24000 && d->set_query("%s", q.c_str()) && d->exec_redacted();
}


bool Query(MySQL* d, const std::string& q, int cols) {
  return Sql(d, q) && d->is_valid_col(cols - 1) && !d->is_valid_col(cols);
}


bool ReadUnsigned(MySQL* d, int col, uint64_t max, uint64_t& out) {
  if (!d->is_valid_data(col))
    return false;
  char b[24] = {};
  int n = d->get_binary_length(col);
  if (n < 1 || n >= 24 || !d->get_str(col, b, 24) || std::strlen(b) != static_cast<size_t>(n))
    return false;
  uint64_t v = 0;
  for (int i = 0; i < n; ++i) {
    unsigned digit = b[i] - '0';
    if (digit > 9 || digit > max || v > (max - digit) / 10)
      return false;
    v = v * 10 + digit;
  }
  out = v;
  return true;
}


bool ReadScalar(MySQL* d, const std::string& q, uint64_t& n) {
  return Query(d, q, 1) && d->get_n_rows() == 1 && d->fetch() && ReadUnsigned(d, 0, UINT64_MAX, n);
}


bool ReadBinary(MySQL* d, int col, void* p, size_t n) {
  return d->is_valid_data(col) && d->get_binary_length(col) == static_cast<int>(n) &&
         d->get_binary(col, p, n);
}


std::string CampaignWhere() {
  return "campaign_id=" + Num(kCampaign);
}


std::string AccountWhere(const Message& m) {
  return CampaignWhere() + " AND account_id=" + Num(m.account_id);
}


std::string AttemptWhere(const Message& m, uint64_t id) {
  return AccountWhere(m) + " AND attempt_id=" + Num(id);
}


std::string DailyWhere(const Message& m, uint32_t day) {
  return AccountWhere(m) + " AND day_key=" + Num(day);
}


bool IsRewardItem(uint32_t item) {
  for (const auto& x : event380_runtime::Config().success_rewards)
    if (x.second.item == item && x.second.count == 1)
      return true;
  return false;
}


uint32_t BusinessDay(uint32_t utc) {
  return static_cast<uint32_t>((uint64_t(utc) + 7200) / 86400);
}


unsigned SuccessRate(uint32_t utc) {
  const auto& r = event380_runtime::Config();
  unsigned hour = ((uint64_t(utc) + 28800) / 3600) % 24;
  for (const auto& v : r.fever_hours)
    if (hour >= static_cast<unsigned>(v.first) && hour < static_cast<unsigned>(v.second))
      return r.fever_rate_raw;
  return r.normal_rate_raw;
}


bool ReadDatabaseTime(MySQL* d, uint32_t& now, bool& open) {
  uint64_t t = 0, a = 0;
  if (!Query(d,
             "SELECT UNIX_TIMESTAMP(),EXISTS(SELECT 1 FROM d_taiwan.dnf_event_info WHERE "
             "event_id=380 AND start_date<>'0000-00-00' AND end_date<>'0000-00-00' AND "
             "TIMESTAMPDIFF(SECOND,'1970-01-01 08:00:00',start_date)<=UNIX_TIMESTAMP() AND "
             "(TIMESTAMPDIFF(SECOND,'1970-01-01 08:00:00',end_date + INTERVAL 1 DAY) - 1)>=UNIX_TIMESTAMP())",
             2) ||
      d->get_n_rows() != 1 || !d->fetch() || !ReadUnsigned(d, 0, INT_MAX, t) ||
      !ReadUnsigned(d, 1, 1, a))
    return false;
  now = t;
  open = a != 0;
  return true;
}


bool ReadCharacter(MySQL* d, const Message& m, char* name = 0) {
  uint64_t acc = 0, level = 0;
  if (!Query(d,
             "SELECT m_id,lev,charac_name FROM charac_info WHERE cn12_creation_ready=1 AND "
             "delete_flag=0 AND charac_no=" +
                 Num(m.character_id) + " LIMIT 2",
             3) ||
      d->get_n_rows() != 1 || !d->fetch() || !ReadUnsigned(d, 0, UINT_MAX, acc) ||
      acc != m.account_id || !ReadUnsigned(d, 1, 200, level) || level < 20)
    return false;
  if (name) {
    int n = d->get_binary_length(2);
    if (n < 1 || n >= 30 || !d->get_str(2, name, 30) || std::strlen(name) != static_cast<size_t>(n))
      return false;
  }
  return true;
}


struct DatabaseTransaction {
  MySQL* d;
  unsigned id;
  bool active;


  explicit DatabaseTransaction(MySQL* x) : d(x), id(0), active(false) {
  }


  bool Same() {
    uint64_t n = 0;
    return ReadScalar(d, "SELECT CONNECTION_ID()", n) && n == id;
  }


  bool Begin() {
    uint64_t n = 0, a = 0;
    if (!Query(d, "SELECT CONNECTION_ID(),@@autocommit", 2) || !d->fetch() ||
        !ReadUnsigned(d, 0, UINT_MAX, n) || !n || !ReadUnsigned(d, 1, 1, a) || a != 1)
      return false;
    id = n;
    active = true;
    return Sql(d, "START TRANSACTION") && Same();
  }


  std::string Guard() {
    return "CONNECTION_ID()=" + Num(id);
  }


  bool Commit() {
    if (!active || !Same() || !Sql(d, "COMMIT"))
      return false;
    active = false;
    return Same();
  }


  ~DatabaseTransaction() {
    if (active && !Sql(d, "ROLLBACK"))
      d->reset_connection_redacted();
  }


};


bool SchemaReady(MySQL* d) {
  if (!Query(d,
             "SELECT ENGINE FROM information_schema.tables WHERE TABLE_SCHEMA='taiwan_login' AND "
             "TABLE_NAME IN "
             "('cn12_event380_pool','cn12_event380_account','cn12_event380_daily','cn12_event380_"
             "entitlement','cn12_event380_attempt','cn12_event380_clear','cn12_event380_notice')",
             1) ||
      d->get_n_rows() != 7 || !event11_remaining_mail::SchemaReady(d))
    return false;
  // SchemaReady above consumes the result, so fetch our seven engines again.
  if (!Query(d,
             "SELECT ENGINE FROM information_schema.tables WHERE TABLE_SCHEMA='taiwan_login' AND "
             "TABLE_NAME IN "
             "('cn12_event380_pool','cn12_event380_account','cn12_event380_daily','cn12_event380_"
             "entitlement','cn12_event380_attempt','cn12_event380_clear','cn12_event380_notice')",
             1) ||
      d->get_n_rows() != 7)
    return false;
  for (int i = 0; i < 7; ++i) {
    char e[16] = {};
    if (!d->fetch() || !d->get_str(0, e, 16) || std::strcmp(e, "InnoDB"))
      return false;
  }
  return true;
}


bool ReadPool(MySQL* d, Message& m, bool lock, bool create) {
  if (create &&
      (!IsRewardItem(m.initial_item) ||
       !Sql(d,
            "INSERT IGNORE INTO " + std::string(kPoolTable) + "(campaign_id,item_id) VALUES(" +
                Num(kCampaign) + "," + Num(m.initial_item) + ")")))
    return false;
  uint64_t item = 0, rev = 0;
  if (!Query(d,
             "SELECT item_id,revision FROM " + std::string(kPoolTable) + " WHERE " +
                 CampaignWhere() + (lock ? " FOR UPDATE" : ""),
             2) ||
      d->get_n_rows() != 1 || !d->fetch() || !ReadUnsigned(d, 0, UINT_MAX, item) ||
      !IsRewardItem(item) || !ReadUnsigned(d, 1, UINT64_MAX, rev) || !rev)
    return false;
  m.pool_item = item;
  m.pool_revision = rev;
  return true;
}


bool LockAccount(MySQL* d, Message& m, DatabaseTransaction& tx) {
  if (!Sql(d,
           "INSERT IGNORE INTO " + std::string(kAccountTable) + "(campaign_id,account_id) SELECT " +
               Num(kCampaign) + "," + Num(m.account_id) + " FROM DUAL WHERE " + tx.Guard()))
    return false;
  uint64_t seq = 0, pending = 0;
  if (!Query(d,
             "SELECT sequence_no,pending_id FROM " + std::string(kAccountTable) + " WHERE " +
                 AccountWhere(m) + " FOR UPDATE",
             2) ||
      !d->fetch() || !ReadUnsigned(d, 0, UINT64_MAX, seq) ||
      !ReadUnsigned(d, 1, UINT64_MAX, pending) || pending > seq || !tx.Same())
    return false;
  m.sequence = seq;
  m.pending_id = pending;
  return true;
}


bool ReadAttempt(MySQL* d, Message& m, uint64_t id) {
  uint64_t phase = 0;
  Plan p = {};
  if (!Query(d,
             "SELECT phase,plan FROM " + std::string(kAttemptTable) + " WHERE " +
                 AttemptWhere(m, id),
             2) ||
      d->get_n_rows() != 1 || !d->fetch() || !ReadUnsigned(d, 0, 3, phase) || phase < 1 ||
      !ReadBinary(d, 1, &p, sizeof(p)) || !ValidPlan(p) || p.account != m.account_id ||
      p.attempt_id != id)
    return false;
  m.phase = phase;
  m.plan = p;
  return true;
}


bool LoadDailyState(MySQL* d, Message& m, DatabaseTransaction& tx, bool login, uint32_t day) {
  if (!Sql(d,
           "INSERT IGNORE INTO " + std::string(kDailyTable) +
               "(campaign_id,account_id,day_key) SELECT " + Num(kCampaign) + "," +
               Num(m.account_id) + "," + Num(day) + " FROM DUAL WHERE " + tx.Guard()))
    return false;
  if (login) {
    if (!Sql(d,
             "INSERT IGNORE INTO " + std::string(kEntitlementTable) +
                 "(campaign_id,account_id,day_key,ordinal,server_group,character_id) SELECT " +
                 Num(kCampaign) + "," + Num(m.account_id) + "," + Num(day) + ",0," +
                 Num(m.server_group) + "," + Num(m.character_id) + " FROM DUAL WHERE " +
                 tx.Guard()) ||
        !Sql(d,
             "UPDATE " + std::string(kDailyTable) + " SET login_flag=1 WHERE " +
                 DailyWhere(m, day) + " AND " + tx.Guard()))
      return false;
  }
  uint64_t a = 0, b = 0, e = 0;
  if (!Query(d,
             "SELECT login_flag,proper_clears,clear_tickets FROM " + std::string(kDailyTable) +
                 " WHERE " + DailyWhere(m, day),
             3) ||
      !d->fetch() || !ReadUnsigned(d, 0, 1, a) || !ReadUnsigned(d, 1, 21, b) ||
      !ReadUnsigned(d, 2, 7, e) || e != b / 3)
    return false;
  m.login_flag = a;
  m.clear_count = b;
  m.clear_tickets = e;
  return true;
}


bool FindDueTicket(MySQL* d, Message& m) {
  m.due = 0;
  m.due_day = 0;
  m.due_ordinal = 0;
  uint64_t day = 0, n = 0;
  if (!Query(d,
             "SELECT day_key,ordinal FROM " + std::string(kEntitlementTable) + " WHERE " +
                 AccountWhere(m) + " AND assigned_attempt=0 ORDER BY day_key,ordinal LIMIT 1",
             2))
    return false;
  if (!d->get_n_rows())
    return true;
  if (!d->fetch() || !ReadUnsigned(d, 0, UINT_MAX, day) || !ReadUnsigned(d, 1, 7, n))
    return false;
  m.due = 1;
  m.due_day = day;
  m.due_ordinal = n;
  return true;
}


bool LoadNotices(MySQL* d, Message& m) {
  m.notice_count = 0;
  if (m.initial_poll) {
    return ReadScalar(d,
                      "SELECT COALESCE(MAX(id),0) FROM " + std::string(kNoticeTable) + " WHERE " +
                          CampaignWhere(),
                      m.cursor);
  }
  if (!Query(d,
             "SELECT id,item_id,winner_name FROM " + std::string(kNoticeTable) + " WHERE " +
                 CampaignWhere() + " AND id>" + Num(m.cursor) + " ORDER BY id LIMIT 4",
             3))
    return false;
  int count = d->get_n_rows();
  if (count < 0 || count > 4)
    return false;
  for (int i = 0; i < count; ++i) {
    uint64_t id = 0, item = 0;
    Notice& v = m.notices[i];
    std::memset(&v, 0, sizeof(v));
    if (!d->fetch() || !ReadUnsigned(d, 0, UINT64_MAX, id) || id <= m.cursor ||
        !ReadUnsigned(d, 1, UINT_MAX, item) || !IsRewardItem(item) || d->get_binary_length(2) < 1 ||
        d->get_binary_length(2) >= 30 || !d->get_str(2, v.name, 30))
      return false;
    v.id = id;
    v.item = item;
    m.cursor = id;
    ++m.notice_count;
  }
  return true;
}


bool Load(MySQL* d, Message& m) {
  uint32_t now = 0;
  bool open = false;
  if (!ReadDatabaseTime(d, now, open))
    return false;
  if (!open || !ReadCharacter(d, m)) {
    m.code = kUnavailable;
    return true;
  }
  m.day = BusinessDay(now);
  DatabaseTransaction tx(d);
  if (!tx.Begin() || !ReadPool(d, m, true, true) || !LockAccount(d, m, tx) ||
      !LoadDailyState(d, m, tx, true, m.day) || !FindDueTicket(d, m))
    return false;
  m.phase = kNone;
  if (m.pending_id) {
    if (!ReadAttempt(d, m, m.pending_id))
      return false;
    if (m.plan.origin_character != m.character_id || m.plan.origin_group != m.server_group) {
      m.code = kOtherCharacter;
      return tx.Commit();
    }
  }
  if (!tx.Commit())
    return false;
  m.code = kOk;
  return true;
}


bool HasPersistedInventoryImage(const Plan& p, bool after) {
  return inventory_mutation_barrier::HasExactPersistedInventoryImageAndEventCoin(
      p.origin_group, p.origin_character, after ? p.after_sha : p.before_sha, p.event_coin);
}


bool Prepare(MySQL* d, Message& m) {
  const Plan requested = m.plan;
  if (!ValidPlan(requested) || requested.account != m.account_id ||
      requested.origin_character != m.character_id || requested.origin_group != m.server_group) {
    m.code = kConflict;
    return true;
  }
  uint32_t now = 0;
  bool open = false;
  char name[30] = {};
  if (!ReadDatabaseTime(d, now, open))
    return false;
  if (!open || !ReadCharacter(d, m, name)) {
    m.code = kUnavailable;
    return true;
  }
  DatabaseTransaction tx(d);
  if (!tx.Begin() || !ReadPool(d, m, true, true) || !LockAccount(d, m, tx))
    return false;
  if (requested.attempt_id <= m.sequence) {
    if (!ReadAttempt(d, m, requested.attempt_id) ||
        std::memcmp(&m.plan, &requested, sizeof(requested))) {
      m.code = kConflict;
      return true;
    }
    m.code = kOk;
    return tx.Commit();
  }
  if (m.pending_id || m.sequence == UINT64_MAX || requested.attempt_id != m.sequence + 1) {
    m.code = kBusy;
    return true;
  }
  if (!HasPersistedInventoryImage(requested, false)) {
    m.code = kConflict;
    return true;
  }
  if (requested.kind == kPull) {
    if (requested.day != BusinessDay(now) || requested.rate != SuccessRate(now) ||
        uint64_t(now) + 30 < requested.utc_time || uint64_t(requested.utc_time) + 30 < now) {
      m.code = kUnavailable;
      return true;
    }
    if (requested.target_item != m.pool_item || requested.pool_revision != m.pool_revision) {
      m.code = kStaleTarget;
      return true;
    }
  } else {
    uint64_t assigned = 0;
    if (!Query(d,
               "SELECT assigned_attempt FROM " + std::string(kEntitlementTable) + " WHERE " +
                   DailyWhere(m, requested.day) + " AND ordinal=" + Num(requested.ordinal) +
                   " FOR UPDATE",
               1) ||
        d->get_n_rows() != 1 || !d->fetch() || !ReadUnsigned(d, 0, UINT64_MAX, assigned) ||
        assigned) {
      m.code = kConflict;
      return true;
    }
  }
  if (!Sql(d,
           "INSERT INTO " + std::string(kAttemptTable) +
               "(campaign_id,account_id,attempt_id,phase,plan,winner_name) SELECT " +
               Num(kCampaign) + "," + Num(m.account_id) + "," + Num(requested.attempt_id) +
               ",1,UNHEX('" + Hex(&requested, sizeof(requested)) + "'),UNHEX('" +
               Hex(name, std::strlen(name)) + "') FROM DUAL WHERE " + tx.Guard()))
    return false;
  if (!Sql(d,
           "UPDATE " + std::string(kAccountTable) +
               " SET sequence_no=" + Num(requested.attempt_id) +
               ",pending_id=" + Num(requested.attempt_id) + " WHERE " + AccountWhere(m) +
               " AND sequence_no=" + Num(m.sequence) + " AND pending_id=0 AND " + tx.Guard()) ||
      d->getAffectedRowCount() != 1)
    return false;
  if (requested.kind == kFreeTicket &&
      (!Sql(d,
            "UPDATE " + std::string(kEntitlementTable) + " SET assigned_attempt=" +
                Num(requested.attempt_id) + ",server_group=" + Num(m.server_group) +
                ",character_id=" + Num(m.character_id) + " WHERE " + DailyWhere(m, requested.day) +
                " AND ordinal=" + Num(requested.ordinal) + " AND assigned_attempt=0 AND " +
                tx.Guard()) ||
       d->getAffectedRowCount() != 1))
    return false;
  // The immutable win/debit obligation and next shared target commit together.
  // Only delivery finalization publishes the winner; no lost result is rerolled.
  if (requested.kind == kPull && requested.won) {
    if (m.pool_revision == UINT64_MAX ||
        !Sql(d,
             "UPDATE " + std::string(kPoolTable) + " SET item_id=" + Num(requested.next_item) +
                 ",revision=revision+1 WHERE " + CampaignWhere() +
                 " AND revision=" + Num(m.pool_revision) + " AND " + tx.Guard()) ||
        d->getAffectedRowCount() != 1)
      return false;
    m.pool_item = requested.next_item;
    ++m.pool_revision;
  }
  if (requested.via_mail && !event11_remaining_mail::Reserve(d, requested.envelope, tx.id, false))
    return false;
  if (!tx.Commit())
    return false;
  m.plan = requested;
  m.sequence = m.pending_id = requested.attempt_id;
  m.phase = kPrepared;
  m.code = kOk;
  return true;
}


bool Finalize(MySQL* d, Message& m) {
  const Plan wanted = m.plan;
  if (!ValidPlan(wanted) || wanted.account != m.account_id ||
      wanted.origin_character != m.character_id || wanted.origin_group != m.server_group) {
    m.code = kConflict;
    return true;
  }
  DatabaseTransaction tx(d);
  if (!tx.Begin() || !LockAccount(d, m, tx) || !ReadAttempt(d, m, wanted.attempt_id) ||
      std::memcmp(&wanted, &m.plan, sizeof(wanted))) {
    m.code = kConflict;
    return false;
  }
  if (m.phase == kDone) {
    m.code = kOk;
    return tx.Commit();
  }
  if (m.pending_id != wanted.attempt_id) {
    m.code = kConflict;
    return true;
  }
  if (m.phase == kPrepared) {
    if (!HasPersistedInventoryImage(wanted, true)) {
      m.code = kBusy;
      return true;
    }
    if (wanted.via_mail &&
        !event11_remaining_mail::ReleaseAfterInventory(d, wanted.envelope, tx.id))
      return false;
  }
  if (wanted.via_mail) {
    bool delivered = false;
    if (!event11_remaining_mail::Delivered(d, wanted.envelope, delivered))
      return false;
    if (!delivered) {
      if (!Sql(d,
               "UPDATE " + std::string(kAttemptTable) + " SET phase=3 WHERE " +
                   AttemptWhere(m, wanted.attempt_id) + " AND " + tx.Guard()) ||
          !tx.Commit())
        return false;
      m.phase = kWaitingMail;
      m.mail = wanted.envelope;
      m.mail_count = 1;
      m.code = kOk;
      return true;
    }
  }
  if (!Sql(d,
           "UPDATE " + std::string(kAttemptTable) + " SET phase=2 WHERE " +
               AttemptWhere(m, wanted.attempt_id) + " AND " + tx.Guard()) ||
      !Sql(d,
           "UPDATE " + std::string(kAccountTable) + " SET pending_id=0 WHERE " + AccountWhere(m) +
               " AND pending_id=" + Num(wanted.attempt_id) + " AND " + tx.Guard()) ||
      d->getAffectedRowCount() != 1)
    return false;
  if (wanted.kind == kPull && wanted.won &&
      !Sql(d,
           "INSERT IGNORE INTO " + std::string(kNoticeTable) +
               "(campaign_id,account_id,attempt_id,item_id,winner_name) SELECT "
               "campaign_id,account_id,attempt_id," +
               Num(wanted.target_item) + ",winner_name FROM " + std::string(kAttemptTable) +
               " WHERE " + AttemptWhere(m, wanted.attempt_id) + " AND " + tx.Guard()))
    return false;
  if (!tx.Commit())
    return false;
  m.phase = kDone;
  m.pending_id = 0;
  m.mail_count = 0;
  m.code = kOk;
  return ReadPool(d, m, false, false);
}


bool RecordClear(MySQL* d, Message& m) {
  uint32_t now = 0;
  bool open = false;
  if (!ReadDatabaseTime(d, now, open))
    return false;
  if (!m.run_key || !open || !ReadCharacter(d, m)) {
    m.code = kUnavailable;
    return true;
  }
  if (m.day != BusinessDay(now)) {
    m.code = kUnavailable;
    return true;
  }
  DatabaseTransaction tx(d);
  if (!tx.Begin() || !LockAccount(d, m, tx) || !LoadDailyState(d, m, tx, false, m.day))
    return false;
  if (!Sql(d,
           "INSERT IGNORE INTO " + std::string(kClearTable) +
               "(campaign_id,account_id,run_key) SELECT " + Num(kCampaign) + "," +
               Num(m.account_id) + "," + Num(m.run_key) + " FROM DUAL WHERE " + tx.Guard()))
    return false;
  bool fresh = d->getAffectedRowCount() == 1;
  if (fresh && m.clear_count < 21) {
    ++m.clear_count;
    m.clear_tickets = m.clear_count / 3;
    if (!Sql(d,
             "UPDATE " + std::string(kDailyTable) + " SET proper_clears=" + Num(m.clear_count) +
                 ",clear_tickets=" + Num(m.clear_tickets) + " WHERE " + DailyWhere(m, m.day) +
                 " AND " + tx.Guard()))
      return false;
    if (m.clear_count % 3 == 0 &&
        !Sql(d,
             "INSERT IGNORE INTO " + std::string(kEntitlementTable) +
                 "(campaign_id,account_id,day_key,ordinal,server_group,character_id) SELECT " +
                 Num(kCampaign) + "," + Num(m.account_id) + "," + Num(m.day) + "," +
                 Num(m.clear_tickets) + "," + Num(m.server_group) + "," + Num(m.character_id) +
                 " FROM DUAL WHERE " + tx.Guard()))
      return false;
  }
  if (!tx.Commit())
    return false;
  m.code = kOk;
  return true;
}


bool ValidateHeader(const Message& m) {
  if (m.magic != kMagic || m.version != kVersion || m.campaign != kCampaign || m.server_group < 0 ||
      m.server_group >= 18)
    return false;
  if (m.operation == kPoolInfo)
    return m.user_idx == -1 && m.initial_poll <= 1 && IsRewardItem(m.initial_item);
  return m.user_idx >= 0 && m.unique_id && m.account_id && m.character_id && m.session_token &&
         IsRewardItem(m.initial_item);
}


#ifndef EVENT380_DB_CORE_TEST


MySQL* StateDatabase(int group) {
  return GlobalData::s_db_mgr ? GlobalData::s_db_mgr->GetDBHandleExact(
                                    DB_HANDLE_FEATURE_DB2, static_cast<ENUM_SERVER_GROUP>(group))
                              : 0;
}


bool SendMessage(const Message& m, int queue) {
  StreamPool* p = GlobalData::stream_pool();
  MsgQueueMgr* q = GlobalData::msgq_mgr();
  if (!p || !q)
    return false;
  Stream* s = p->Acquire(__FILE__, __LINE__);
  if (!s)
    return false;
  CStreamGuard g(s, true);
  *g << int(kSignal);
  *g << ((queue == MsgQueueMgr::DISPATCH_Q && (m.operation == kClear || m.operation == kPoolInfo))
             ? -1
             : m.user_idx);
  Message* out = reinterpret_cast<Message*>(g.GetInBufferUntyped(sizeof(Message)));
  if (!out)
    return false;
  *out = m;
  return queue < 0 ? legacy_feature_fence::QueueAfterLegacy(
                         static_cast<legacy_feature_fence::FenceKind>(kFenceKind), g)
                   : q->put(static_cast<MsgQueueMgr::QUEUE_IDX>(queue), g) == 1;
}


#endif
} // namespace


bool HashPlan(Plan& p) {
  CNChecksumSha256 h;
  return h.MakeChecksumFromMemory(reinterpret_cast<const unsigned char*>(&p),
                                  offsetof(Plan, plan_sha),
                                  p.plan_sha,
                                  32) == CHECKSUM_RESULT_OK;
}


bool ValidPlan(const Plan& p) {
  if (p.kind > 1 || !p.day || !p.account || !p.origin_character || p.origin_group < 0 ||
      p.origin_group >= 18 || !p.attempt_id || p.via_mail > 1 || p.slot_count > 2 || p.won > 1)
    return false;
  const auto& r = event380_runtime::Config();
  uint32_t item = 0;
  std::memcpy(&item, p.reward + 2, 4);
  if (p.kind == kPull) {
    if (!IsRewardItem(p.target_item) || !IsRewardItem(p.next_item) || !p.pool_revision ||
        p.ordinal || p.roll >= 100 || (p.rate != 1 && p.rate != 2) || p.won != (p.roll < p.rate) ||
        p.ticket_slot >= oldsrv::config::kMainInventoryPrimaryItemCount || !p.slot_count ||
        item != (p.won ? p.target_item : r.failure_reward.item))
      return false;
  } else if (p.ordinal > 7 || p.target_item || p.next_item || p.won || p.roll || p.rate ||
             p.pool_revision || item != r.ticket.item || p.ticket_slot != UINT16_MAX)
    return false;
  if (!p.via_mail &&
      (p.reward_slot >= oldsrv::config::kMainInventoryPrimaryItemCount || !p.slot_count))
    return false;
  if (p.via_mail &&
      (!event11_remaining_mail::Valid(p.envelope) || p.envelope.feature != 380 ||
       p.envelope.campaign != kCampaign || p.envelope.account != p.account ||
       p.envelope.logical0 != p.attempt_id || p.envelope.logical1 != p.kind ||
       p.envelope.request.item_id != static_cast<int>(item) ||
       p.envelope.request.receiver_charac_no != static_cast<int>(p.origin_character) ||
       p.envelope.request.server_group != p.origin_group || p.reward_slot != UINT16_MAX))
    return false;
  int reward_value = 0;
  std::memcpy(&reward_value, p.reward + 7, sizeof(reward_value));
  if (p.via_mail && p.envelope.request.add_info != reward_value)
    return false;
  const event11_remaining_mail::Envelope empty_envelope = {};
  if (!p.via_mail && std::memcmp(&p.envelope, &empty_envelope, sizeof(empty_envelope)))
    return false;
  bool debit = p.kind == kFreeTicket, credit = p.via_mail;
  for (unsigned i = 0; i < p.slot_count; ++i) {
    const Slot& s = p.slots[i];
    if (s.reserved || s.index >= oldsrv::config::kMainInventoryPrimaryItemCount ||
        (i && s.index <= p.slots[i - 1].index) || !std::memcmp(s.before, s.after, 61))
      return false;
    if (s.index != p.ticket_slot && (p.via_mail || s.index != p.reward_slot))
      return false;
    if (p.kind == kPull && s.index == p.ticket_slot) {
      uint32_t id = 0, after = 0;
      int a = 0, b = 0;
      std::memcpy(&id, s.before + 2, 4);
      std::memcpy(&after, s.after + 2, 4);
      std::memcpy(&a, s.before + 7, 4);
      std::memcpy(&b, s.after + 7, 4);
      if (id != r.ticket.item || a < 1)
        return false;
      if (s.index == p.reward_slot) {
        if (a != 1 || after != item)
          return false;
      } else {
        if (a == 1 ? (after != 0 || b != 0) : (after != id || b != a - 1))
          return false;
        if (a > 1 &&
            (std::memcmp(s.before, s.after, 7) || std::memcmp(s.before + 11, s.after + 11, 50)))
          return false;
      }
      debit = true;
    }
    if (!p.via_mail && s.index == p.reward_slot) {
      uint32_t id = 0, before_id = 0;
      std::memcpy(&id, s.after + 2, 4);
      std::memcpy(&before_id, s.before + 2, 4);
      if (id != item)
        return false;
      if (s.index != p.ticket_slot && before_id) {
        int before_count = 0, after_count = 0;
        std::memcpy(&before_count, s.before + 7, 4);
        std::memcpy(&after_count, s.after + 7, 4);
        if (p.won || before_id != item || before_count < 1 || before_count == INT_MAX ||
            after_count != before_count + 1 || std::memcmp(s.before, s.after, 7) ||
            std::memcmp(s.before + 11, s.after + 11, 50))
          return false;
      }
      credit = true;
    }
  }
  if (!debit || !credit || ((p.slot_count == 0) != (!std::memcmp(p.before_sha, p.after_sha, 32))))
    return false;
  Plan c = p;
  return HashPlan(c) && !std::memcmp(c.plan_sha, p.plan_sha, 32);
}


#ifndef EVENT380_DB_CORE_TEST


bool Queue(const Message& m) {
  return ValidateHeader(m) &&
         (m.operation == kLoad || m.operation == kClear || m.operation == kPoolInfo ||
          m.operation == kReceipt) &&
         SendMessage(m, MsgQueueMgr::FEATURE_DB_Q);
}


bool QueueFenced(const Message& m) {
  return ValidateHeader(m) && (m.operation == kPrepare || m.operation == kFinalize) &&
         ValidPlan(m.plan) && SendMessage(m, -1);
}


bool ValidateFenceEnvelope(const uint8_t* b, size_t n) {
  if (!b || n != sizeof(Message) + 8)
    return false;
  int signal = 0, uid = 0;
  Message m;
  std::memcpy(&signal, b, 4);
  std::memcpy(&uid, b + 4, 4);
  std::memcpy(&m, b + 8, sizeof(m));
  return signal == kSignal && uid == m.user_idx && ValidateHeader(m) && m.code == kOk &&
         (m.operation == kPrepare || m.operation == kFinalize) && ValidPlan(m.plan) &&
         m.plan.account == m.account_id && m.plan.origin_group == m.server_group &&
         m.plan.origin_character == m.character_id;
}


bool Database::dispatch(int signal, int uid, Stream* s) {
  if (signal != kSignal || !s || !DBDispatcher::dispatch(signal, uid, s) ||
      s->length() != sizeof(Message))
    return false;
  Message m;
  std::memcpy(&m, s->get_buffer(), sizeof(m));
  if (uid != m.user_idx || !ValidateHeader(m))
    return false;
  MySQL* d = StateDatabase(m.server_group);
  m.code = kDatabaseError;
  bool done = false;
  if (d && SchemaReady(d)) {
    switch (m.operation) {
    case kLoad:
      done = Load(d, m);
      break;
    case kPrepare:
      done = Prepare(d, m);
      break;
    case kFinalize:
    case kReceipt:
      done = ValidPlan(m.plan) && Finalize(d, m);
      break;
    case kClear:
      done = RecordClear(d, m);
      break;
    case kPoolInfo:
      done = ReadPool(d, m, false, true) && LoadNotices(d, m);
      if (done)
        m.code = kOk;
      break;
    }
  } else if (d) {
    m.code = kSchemaUnavailable;
    done = true;
  }
  if (!done)
    m.code = kDatabaseError;
  return SendMessage(m, MsgQueueMgr::DISPATCH_Q);
}


int Reply::dispatch_sig(CUser* u, char* b, int n) {
  if (b && n == sizeof(Message)) {
    Message m;
    std::memcpy(&m, b, n);
    event380_runtime::OnDatabaseResult(u, m);
  }
  return 0;
}


#endif
} // namespace event380_db
