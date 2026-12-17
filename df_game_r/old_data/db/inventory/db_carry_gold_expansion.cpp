#include "old_data/db/inventory/db_carry_gold_expansion.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"
#include "old_game/economy/inventory/carry_gold_expansion_policy.h"
#include "old_data/db/core/db_legacy_feature_fence.h"
#include "old_data/db/core/mysql.h"
#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"

#include <climits>
#include <cstring>
#include <sstream>
#include <string>

namespace carry_gold_db {
namespace {

// CARRY_GOLD_DB_CORE_BEGIN: verbatim extraction uses a private MySQL5.5 socket.


template <class T> std::string Number(T value) {
  std::ostringstream out;
  out << value;
  return out.str();
}


bool Sql(MySQL* db, const std::string& text) {
  return db && text.size() < 24000u && db->set_query("%s", text.c_str()) && db->exec_redacted();
}


struct Connection {
  MySQL* db;
  unsigned id;


  explicit Connection(MySQL* value) : db(value), id(0) {
  }


  bool current(unsigned& value) {
    unsigned autocommit = 0;
    return Sql(db, "SELECT CONNECTION_ID(),@@autocommit") && db->get_n_rows() == 1 && db->fetch() &&
           db->get_uint(0, value) && value && db->get_uint(1, autocommit) && autocommit == 1;
  }


  bool pin() {
    return current(id);
  }


  bool same() {
    unsigned value = 0;
    return id && current(value) && value == id;
  }


  std::string guard() const {
    return "CONNECTION_ID()=" + Number(id);
  }


};

struct Transaction {
  Connection& connection;
  bool active;


  explicit Transaction(Connection& value) : connection(value), active(false) {
  }


  bool begin() {
    if (!connection.same())
      return false;
    active = true;
    return Sql(connection.db, "START TRANSACTION") && connection.same();
  }


  bool commit() {
    if (!active || !connection.same() || !Sql(connection.db, "COMMIT"))
      return false;
    active = false;
    return connection.same();
  }


  ~Transaction() {
    if (active && !Sql(connection.db, "ROLLBACK"))
      (void)connection.db->reset_connection_redacted();
  }


};

struct CharacterLock {
  Connection& connection;
  std::string name;
  bool attempted;


  CharacterLock(Connection& c, int group, uint32_t character)
      : connection(c), name("cn12.goldcap." + Number(group) + "." + Number(character)),
        attempted(false) {
  }


  bool acquire() {
    if (!connection.same())
      return false;
    attempted = true;
    int held = 0;
    return Sql(connection.db, "SELECT GET_LOCK('" + name + "',0)") &&
           connection.db->get_n_rows() == 1 && connection.db->fetch() &&
           connection.db->get_int(0, held) && held == 1 && connection.same();
  }


  ~CharacterLock() {
    if (attempted && !Sql(connection.db, "DO RELEASE_LOCK('" + name + "')"))
      (void)connection.db->reset_connection_redacted();
  }


};


std::string Key(int group, uint32_t character) {
  return "server_group=" + Number(group) + " AND charac_no=" + Number(character);
}


int Schema(MySQL* db) {
  if (!Sql(db,
           "SELECT table_name,engine FROM information_schema.tables WHERE table_schema=DATABASE() "
           "AND table_name IN ('carry_gold_state_cn12','carry_gold_journal_cn12')"))
    return -1;
  if (db->get_n_rows() == 0)
    return 0;
  if (db->get_n_rows() != 2)
    return -1;
  for (int row = 0; row < 2; ++row) {
    char engine[16] = {};
    if (!db->fetch() || !db->get_str(1, engine, sizeof(engine)) || std::strcmp(engine, "InnoDB"))
      return -1;
  }

  struct Column {
    const char* table;
    const char* name;
    const char* type;
    bool nullable;
  };

  const Column columns[] = {
      {"carry_gold_state_cn12", "server_group", "smallint unsigned", false},
      {"carry_gold_state_cn12", "charac_no", "int unsigned", false},
      {"carry_gold_state_cn12", "account_id", "int unsigned", false},
      {"carry_gold_state_cn12", "stage", "tinyint unsigned", false},
      {"carry_gold_state_cn12", "pending_token", "bigint unsigned", true},
      {"carry_gold_state_cn12", "updated_at", "datetime", false},
      {"carry_gold_journal_cn12", "server_group", "smallint unsigned", false},
      {"carry_gold_journal_cn12", "charac_no", "int unsigned", false},
      {"carry_gold_journal_cn12", "target_stage", "tinyint unsigned", false},
      {"carry_gold_journal_cn12", "account_id", "int unsigned", false},
      {"carry_gold_journal_cn12", "operation_token", "bigint unsigned", false},
      {"carry_gold_journal_cn12", "before_stage", "tinyint unsigned", false},
      {"carry_gold_journal_cn12", "before_money", "int unsigned", false},
      {"carry_gold_journal_cn12", "after_money", "int unsigned", false},
      {"carry_gold_journal_cn12", "phase", "tinyint unsigned", false},
      {"carry_gold_journal_cn12", "updated_at", "datetime", false}};
  for (unsigned i = 0; i < sizeof(columns) / sizeof(columns[0]); ++i) {
    const Column& column = columns[i];
    char type[64] = {}, nullable[8] = {};
    if (!Sql(
            db,
            "SELECT CONCAT(data_type,IF(column_type LIKE '%unsigned%',' unsigned','')),is_nullable "
            "FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='" +
                std::string(column.table) + "' AND column_name='" + column.name + "'") ||
        db->get_n_rows() != 1 || !db->fetch() || !db->get_str(0, type, sizeof(type)) ||
        !db->get_str(1, nullable, sizeof(nullable)) || std::strcmp(type, column.type) ||
        std::strcmp(nullable, column.nullable ? "YES" : "NO"))
      return -1;
  }
  if (!Sql(db,
           "SELECT GROUP_CONCAT(column_name ORDER BY seq_in_index SEPARATOR ',') FROM "
           "information_schema.statistics WHERE table_schema=DATABASE() AND "
           "table_name='carry_gold_state_cn12' AND index_name='PRIMARY'") ||
      !db->fetch())
    return -1;
  char key[128] = {};
  if (!db->get_str(0, key, sizeof(key)) || std::strcmp(key, "server_group,charac_no"))
    return -1;
  if (!Sql(db,
           "SELECT GROUP_CONCAT(column_name ORDER BY seq_in_index SEPARATOR ',') FROM "
           "information_schema.statistics WHERE table_schema=DATABASE() AND "
           "table_name='carry_gold_journal_cn12' AND index_name='PRIMARY'") ||
      !db->fetch() || !db->get_str(0, key, sizeof(key)) ||
      std::strcmp(key, "server_group,charac_no,target_stage"))
    return -1;
  unsigned non_unique = 1;
  if (!Sql(db,
           "SELECT GROUP_CONCAT(column_name ORDER BY seq_in_index SEPARATOR ','),MIN(non_unique) "
           "FROM information_schema.statistics WHERE table_schema=DATABASE() AND "
           "table_name='carry_gold_journal_cn12' AND index_name='operation_identity'") ||
      !db->fetch() || !db->get_str(0, key, sizeof(key)) ||
      std::strcmp(key, "server_group,operation_token") || !db->get_uint(1, non_unique) ||
      non_unique)
    return -1;
  return 1;
}


bool Owner(MySQL* identity, uint32_t character, uint32_t& owner, unsigned& level) {
  int deleted = 1;
  return Sql(identity,
             "SELECT m_id,lev,delete_flag FROM charac_info WHERE cn12_creation_ready=1 AND "
             "charac_no=" +
                 Number(character) + " LIMIT 2") &&
         identity->get_n_rows() == 1 && identity->fetch() && identity->get_uint(0, owner) &&
         owner && identity->get_uint(1, level) && identity->get_int(2, deleted) && deleted == 0;
}


struct State {
  uint32_t account, stage;
  uint64_t pending;


  State() : account(0), stage(0), pending(0) {
  }


};


bool ReadState(
    Connection& c, int group, uint32_t character, State& state, bool& found, bool lock = false) {
  found = false;
  if (!c.same() ||
      !Sql(c.db,
           "SELECT account_id,stage,COALESCE(pending_token,0) FROM carry_gold_state_cn12 WHERE " +
               Key(group, character) + (lock ? " FOR UPDATE" : "")))
    return false;
  if (!c.db->get_n_rows())
    return c.same();
  unsigned long long pending = 0;
  if (c.db->get_n_rows() != 1 || !c.db->fetch() || !c.db->get_uint(0, state.account) ||
      !c.db->get_uint(1, state.stage) || state.stage > carry_gold::kMaximumStage ||
      !c.db->get_ulonglong(2, pending))
    return false;
  state.pending = pending;
  found = true;
  return c.same();
}


struct Journal {
  uint32_t account, before_stage, target_stage, before_money, after_money, phase;
  uint64_t token;


  Journal()
      : account(0), before_stage(0), target_stage(0), before_money(0), after_money(0), phase(0),
        token(0) {
  }


};


bool ReadJournal(Connection& c,
                 int group,
                 uint32_t character,
                 uint64_t token,
                 Journal& journal,
                 bool lock = false) {
  if (!c.same() ||
      !Sql(c.db,
           "SELECT "
           "account_id,before_stage,target_stage,before_money,after_money,phase,operation_token "
           "FROM carry_gold_journal_cn12 WHERE " +
               Key(group, character) + " AND operation_token=" + Number(token) +
               (lock ? " FOR UPDATE" : "")) ||
      c.db->get_n_rows() != 1 || !c.db->fetch())
    return false;
  unsigned long long loaded_token = 0;
  uint32_t* fields[] = {&journal.account,
                        &journal.before_stage,
                        &journal.target_stage,
                        &journal.before_money,
                        &journal.after_money,
                        &journal.phase};
  for (int i = 0; i < 6; ++i)
    if (!c.db->get_uint(i, *fields[i]))
      return false;
  uint32_t after = 0;
  if (!c.db->get_ulonglong(6, loaded_token) || loaded_token != token || journal.before_stage > 3 ||
      journal.target_stage > 4 || journal.phase > 2 ||
      !carry_gold::PlanPurchase(static_cast<uint8_t>(journal.before_stage),
                                static_cast<uint8_t>(journal.target_stage),
                                journal.before_money,
                                &after) ||
      after != journal.after_money)
    return false;
  journal.token = loaded_token;
  return c.same();
}


bool ReadMoney(Connection& c, uint32_t character, uint32_t& money) {
  return c.same() &&
         Sql(c.db,
             "SELECT money FROM inventory WHERE charac_no=" + Number(character) + " LIMIT 2") &&
         c.db->get_n_rows() == 1 && c.db->fetch() && c.db->get_uint(0, money) && money <= INT_MAX &&
         c.same();
}


bool Recover(Connection& c, int group, uint32_t character, uint32_t account) {
  gm_web_job_legacy::WriteGuard gm_guard;
  if (!gm_guard.AcquireForCharacter(group, character) || !gm_guard.CoversDatabase(c.db) ||
      (gm_web_job_legacy::Enabled() && gm_guard.BoundRoute().member != account))
    return false;
  State state;
  bool found = false;
  if (!ReadState(c, group, character, state, found) || (found && state.account != account))
    return false;
  if (!found || !state.pending) {
    unsigned unresolved = 0;
    return gm_guard.Finish(c.same() &&
                           Sql(c.db,
                               "SELECT COUNT(*) FROM carry_gold_journal_cn12 WHERE " +
                                   Key(group, character) + " AND phase<2") &&
                           c.db->fetch() && c.db->get_uint(0, unresolved) && unresolved == 0 &&
                           c.same());
  }
  Journal journal;
  if (!ReadJournal(c, group, character, state.pending, journal) || journal.account != account ||
      (state.stage != journal.before_stage && state.stage != journal.target_stage))
    return false;
  uint32_t money = 0;
  if (!ReadMoney(c, character, money))
    return false;
  if (journal.phase == 0) {
    // The durable prepared intent is committed BEFORE this MyISAM mutation.
    // Connection loss can then leave only before/after images, never an
    // orphan fee whose InnoDB intent was rolled back by the server.
    if (money == journal.before_money) {
      if (!c.same() ||
          !Sql(c.db,
               "UPDATE inventory SET money=" + Number(journal.after_money) +
                   " WHERE charac_no=" + Number(character) +
                   " AND money=" + Number(journal.before_money) + " AND " + c.guard()) ||
          c.db->getAffectedRowCount() != 1 || !c.same())
        return false;
    } else if (money != journal.after_money)
      return false;
    if (!ReadMoney(c, character, money) || money != journal.after_money)
      return false;
    Transaction transaction(c);
    if (!transaction.begin() ||
        !Sql(c.db,
             "UPDATE carry_gold_state_cn12 SET stage=" + Number(journal.target_stage) +
                 ",updated_at=NOW() WHERE " + Key(group, character) + " AND account_id=" +
                 Number(account) + " AND pending_token=" + Number(journal.token) +
                 " AND stage=" + Number(journal.before_stage) + " AND " + c.guard()) ||
        !Sql(c.db,
             "UPDATE carry_gold_journal_cn12 SET phase=1,updated_at=NOW() WHERE " +
                 Key(group, character) + " AND operation_token=" + Number(journal.token) +
                 " AND phase=0 AND " + c.guard()) ||
        !transaction.commit())
      return false;
    if (!ReadState(c, group, character, state, found) || !found ||
        state.stage != journal.target_stage ||
        !ReadJournal(c, group, character, journal.token, journal) || journal.phase != 1)
      return false;
  } else if (state.stage != journal.target_stage || money != journal.after_money)
    return false;
  return gm_guard.Finish(true);
}


bool Finalize(Connection& c, int group, uint32_t character, uint32_t account, uint64_t token) {
  State state;
  bool found = false;
  Journal journal;
  if (!ReadState(c, group, character, state, found) || !found || state.account != account ||
      !ReadJournal(c, group, character, token, journal) || journal.account != account ||
      journal.phase < 1 || state.stage < journal.target_stage)
    return false;
  if (!state.pending && journal.phase == 2)
    return true;
  if (state.pending != token || journal.phase != 1)
    return false;
  Transaction transaction(c);
  if (!transaction.begin() ||
      !Sql(c.db,
           "UPDATE carry_gold_state_cn12 SET pending_token=NULL,updated_at=NOW() WHERE " +
               Key(group, character) + " AND account_id=" + Number(account) +
               " AND pending_token=" + Number(token) + " AND " + c.guard()) ||
      !Sql(c.db,
           "UPDATE carry_gold_journal_cn12 SET phase=2,updated_at=NOW() WHERE " +
               Key(group, character) + " AND operation_token=" + Number(token) +
               " AND phase=1 AND " + c.guard()) ||
      !transaction.commit())
    return false;
  return ReadState(c, group, character, state, found) && found && !state.pending &&
         ReadJournal(c, group, character, token, journal) && journal.phase == 2;
}


uint32_t
Execute(MySQL* identity, MySQL* database, const Request& r, uint8_t& stage, uint32_t& money) {
  if (!ValidRequest(r))
    return kInvalid;
  uint32_t owner = 0;
  unsigned level = 0;
  if (!Owner(identity, r.charac_no, owner, level) || owner != r.account_id)
    return kConflict;
  const int schema = Schema(database);
  if (schema < 0)
    return kDatabaseFailure;
  if (!schema)
    return kNotInstalled;
  Connection c(database);
  if (!c.pin())
    return kDatabaseFailure;
  CharacterLock lock(c, r.server_group, r.charac_no);
  if (!lock.acquire())
    return kRecoveryPending;
  State state;
  bool found = false;
  if (!ReadState(c, r.server_group, r.charac_no, state, found) || (found && state.account != owner))
    return kDatabaseFailure;
  if (r.operation == kLoad) {
    if (!Recover(c, r.server_group, r.charac_no, owner))
      return kRecoveryPending;
    if (!ReadState(c, r.server_group, r.charac_no, state, found) ||
        !ReadMoney(c, r.charac_no, money))
      return kDatabaseFailure;
    if (found && state.pending && !Finalize(c, r.server_group, r.charac_no, owner, state.pending))
      return kRecoveryPending;
    stage = found ? static_cast<uint8_t>(state.stage) : 0u;
    return kSuccess;
  }
  if (r.operation == kFinalize) {
    if (!Finalize(c, r.server_group, r.charac_no, owner, r.token))
      return kRecoveryPending;
    if (!ReadState(c, r.server_group, r.charac_no, state, found) || !found ||
        !ReadMoney(c, r.charac_no, money))
      return kDatabaseFailure;
    stage = static_cast<uint8_t>(state.stage);
    return kSuccess;
  } else {
    if (level < carry_gold::kMinimumLevel)
      return kConflict;
    if (found && state.pending) {
      if (state.pending != r.token)
        return kRecoveryPending;
      Journal journal;
      if (!ReadJournal(c, r.server_group, r.charac_no, r.token, journal) ||
          journal.account != owner || journal.before_stage != r.before_stage ||
          journal.target_stage != r.target_stage || journal.before_money != r.before_money ||
          journal.after_money != r.after_money)
        return kDatabaseFailure;
    } else {
      if ((found ? state.stage : 0u) != r.before_stage || !ReadMoney(c, r.charac_no, money) ||
          money != r.before_money)
        return kConflict;
      Transaction transaction(c);
      if (!transaction.begin() ||
          !Sql(c.db,
               "INSERT IGNORE INTO "
               "carry_gold_state_cn12(server_group,charac_no,account_id,stage,pending_token,"
               "updated_at) VALUES(" +
                   Number(r.server_group) + "," + Number(r.charac_no) + "," + Number(owner) +
                   ",0,NULL,NOW())") ||
          !ReadState(c, r.server_group, r.charac_no, state, found, true) || !found ||
          state.account != owner || state.stage != r.before_stage || state.pending)
        return kConflict;
      if (!Sql(c.db,
               "INSERT INTO "
               "carry_gold_journal_cn12(server_group,charac_no,target_stage,account_id,operation_"
               "token,before_stage,before_money,after_money,phase,updated_at) SELECT " +
                   Number(r.server_group) + "," + Number(r.charac_no) + "," +
                   Number(unsigned(r.target_stage)) + "," + Number(owner) + "," + Number(r.token) +
                   "," + Number(unsigned(r.before_stage)) + "," + Number(r.before_money) + "," +
                   Number(r.after_money) + ",0,NOW() FROM DUAL WHERE " + c.guard()) ||
          c.db->getAffectedRowCount() != 1 ||
          !Sql(c.db,
               "UPDATE carry_gold_state_cn12 SET pending_token=" + Number(r.token) +
                   ",updated_at=NOW() WHERE " + Key(r.server_group, r.charac_no) +
                   " AND account_id=" + Number(owner) +
                   " AND stage=" + Number(unsigned(r.before_stage)) +
                   " AND pending_token IS NULL AND " + c.guard()) ||
          c.db->getAffectedRowCount() != 1 || !transaction.commit())
        return kRecoveryPending;
    }
    if (!Recover(c, r.server_group, r.charac_no, owner))
      return kRecoveryPending;
  }
  if (!ReadState(c, r.server_group, r.charac_no, state, found) || !found ||
      !ReadMoney(c, r.charac_no, money))
    return kDatabaseFailure;
  stage = static_cast<uint8_t>(state.stage);
  return stage == r.target_stage && money == r.after_money ? kSuccess : kRecoveryPending;
}


// CARRY_GOLD_DB_CORE_END


MySQL* Handle(int index, int group) {
  DBMgr* const manager = GlobalData::s_db_mgr;
  if (!manager || (index != 2 && index != 3))
    return 0;
  // Queue-6 owns dedicated connections 18/17. Exact legacy lookups bypass
  // its TLS remap and would mix transactions with the older DB_Q worker.
  if (DBMgr::IsFeatureDBThreadContext())
    return manager->GetDBHandle(static_cast<ENUM_DB_HANDLE_IDX>(index),
                                static_cast<ENUM_SERVER_GROUP>(group));
  return manager->isActiveGlobalDB()
             ? manager->GetDBHandleServerGroup(static_cast<ENUM_DB_HANDLE_IDX>(index),
                                               static_cast<ENUM_SERVER_GROUP>(group))
             : manager->GetDBHandleExact(static_cast<ENUM_DB_HANDLE_IDX>(index),
                                         static_cast<ENUM_SERVER_GROUP>(group));
}


bool PutResult(const Result& result) {
  StreamPool* const pool = GlobalData::stream_pool();
  MsgQueueMgr* const queues = GlobalData::msgq_mgr();
  Stream* const stream = pool ? pool->Acquire(__FILE__, __LINE__) : 0;
  if (!stream || !queues)
    return false;
  CStreamGuard guard(stream, true);
  *guard << kSignal;
  *guard << result.request.user_idx;
  void* const data = guard.GetInBufferUntyped(sizeof(result));
  if (!data)
    return false;
  std::memcpy(data, &result, sizeof(result));
  return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}


} // namespace


bool ValidRequest(const Request& r) {
  if (r.magic != kMagic || r.version != kVersion || !r.token || r.reserved || r.user_idx < 0 ||
      r.server_group < 0 || r.server_group >= 18 || !r.account_id || !r.charac_no ||
      r.charac_no > INT_MAX || !r.login_tick || !r.unique_id || !r.session_generation ||
      r.operation < kLoad || r.operation > kFinalize)
    return false;
  if (r.operation == kLoad)
    return !r.before_stage && !r.target_stage && !r.before_money && !r.after_money;
  uint32_t after = 0;
  return carry_gold::PlanPurchase(r.before_stage, r.target_stage, r.before_money, &after) &&
         after == r.after_money;
}


bool ValidateFenceEnvelope(const unsigned char* bytes, uint32_t size) {
  if (!bytes || size != 8u + sizeof(Request))
    return false;
  int32_t signal = -1, user = -1;
  Request request;
  std::memcpy(&signal, bytes, 4);
  std::memcpy(&user, bytes + 4, 4);
  std::memcpy(&request, bytes + 8, sizeof(request));
  return signal == kSignal && user == request.user_idx && ValidRequest(request);
}


bool Queue(const Request& request) {
  if (!ValidRequest(request))
    return false;
  StreamPool* const pool = GlobalData::stream_pool();
  Stream* const stream = pool ? pool->Acquire(__FILE__, __LINE__) : 0;
  if (!stream)
    return false;
  CStreamGuard target(stream, true);
  *target << kSignal;
  *target << request.user_idx;
  void* const data = target.GetInBufferUntyped(sizeof(request));
  if (!data)
    return false;
  std::memcpy(data, &request, sizeof(request));
  return legacy_feature_fence::QueueAfterLegacy(
      static_cast<legacy_feature_fence::FenceKind>(kFenceKind), target);
}


bool RecoverPendingForCharacter(int group, uint32_t character) {
  if (group < 0 || group >= 18 || !character || character > INT_MAX)
    return false;
  MySQL* const identity = Handle(2, group);
  MySQL* const database = Handle(3, group);
  const int schema = Schema(database);
  if (schema == 0)
    return true;
  if (schema < 0)
    return false;
  uint32_t owner = 0;
  unsigned level = 0;
  Connection connection(database);
  if (!Owner(identity, character, owner, level) || !connection.pin())
    return false;
  CharacterLock lock(connection, group, character);
  if (!lock.acquire() || !Recover(connection, group, character, owner))
    return false;
  State state;
  bool found = false;
  if (!ReadState(connection, group, character, state, found))
    return false;
  return !found || !state.pending || Finalize(connection, group, character, owner, state.pending);
}


bool CanSaveMoneySnapshot(int group, uint32_t character) {
  MySQL* const database = Handle(3, group);
  Connection connection(database);
  State state;
  bool found = false;
  if (!connection.pin())
    return false;
  if (!ReadState(connection, group, character, state, found))
    return Schema(database) == 0;
  if (found && state.pending)
    return false;
  unsigned unresolved = 0;
  return Sql(database,
             "SELECT COUNT(*) FROM carry_gold_journal_cn12 WHERE " + Key(group, character) +
                 " AND phase<2") &&
         database->fetch() && database->get_uint(0, unresolved) && unresolved == 0;
}


bool Database::dispatch(int signal, int user_idx, Stream* stream) {
  if (signal != kSignal || !stream || !stream->enable_out(sizeof(Request)) ||
      stream->length() != static_cast<int>(sizeof(Request)))
    return false;
  Request request;
  std::memcpy(&request, stream->get_buffer(), sizeof(request));
  if (request.user_idx != user_idx || !ValidRequest(request))
    return false;
  Result result = {};
  result.request = request;
  result.code = Execute(Handle(2, request.server_group),
                        Handle(3, request.server_group),
                        request,
                        result.stage,
                        result.money);
  return PutResult(result);
}


} // namespace carry_gold_db
