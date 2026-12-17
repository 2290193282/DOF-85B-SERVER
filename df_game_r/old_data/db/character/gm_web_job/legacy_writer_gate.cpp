#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"
#include "old_data/db/character/gm_reward_owner/mysql_reward_store.h"

#include "common/manager/global_data.h"
#include "core/config/env/environment.h"
#include "old_data/db/core/db_mgr.h"
#include "old_data/db/core/mysql.h"

#include <cstring>
#include <cstdio>
#include <limits>

namespace gm_web_job_legacy {
namespace {

bool enabled = false;
const RecoveryLoadGate* recovery_load_gate = 0;

bool SchemaReady(MySQL* database) {
  unsigned long long count = 0;
  char key[128] = {};
  return database &&
         database->set_query(
             "SELECT COUNT(*) FROM information_schema.tables WHERE "
             "table_schema=DATABASE() AND table_name='cn12_gm_reward_owner' AND engine='InnoDB'") &&
         database->exec_redacted() && database->get_n_rows() == 1 && database->fetch() &&
         database->get_ulonglong(0, count) && count == 1u &&
         database->set_query(
             "SELECT COUNT(*) FROM information_schema.columns WHERE table_schema=DATABASE() "
             "AND table_name='cn12_gm_reward_owner' AND ((column_name='server_group' AND data_type='int' AND "
             "is_nullable='NO' AND LOCATE('unsigned',column_type)=0) OR (column_name='owner_kind' AND "
             "data_type='tinyint' AND is_nullable='NO' AND LOCATE('unsigned',column_type)>0) OR "
             "(column_name='owner_id' AND data_type='int' AND is_nullable='NO' AND LOCATE('unsigned',column_type)>0) OR "
             "(column_name='revision' AND data_type='bigint' AND is_nullable='NO' AND LOCATE('unsigned',column_type)>0) OR "
             "(column_name='pending_key' AND data_type='binary' AND is_nullable='YES' AND character_maximum_length=32))") &&
         database->exec_redacted() && database->get_n_rows() == 1 && database->fetch() &&
         database->get_ulonglong(0, count) && count == 5u &&
         database->set_query(
             "SELECT GROUP_CONCAT(column_name ORDER BY seq_in_index SEPARATOR ',') FROM information_schema.statistics "
             "WHERE table_schema=DATABASE() AND table_name='cn12_gm_reward_owner' AND index_name='PRIMARY' "
             "AND non_unique=0 AND sub_part IS NULL GROUP BY index_name") &&
         database->exec_redacted() && database->get_n_rows() == 1 && database->fetch() &&
         database->get_str(0, key, sizeof(key)) &&
         std::strcmp(key, "server_group,owner_kind,owner_id") == 0;
}


bool Owner(
    MySQL* database, uint32_t hint, uint32_t character, uint32_t& member, bool locking = false) {
  unsigned int stored = 0;
  if (!database || !character ||
      !database->set_query("SELECT m_id FROM charac_info WHERE "
                           "charac_no=%u AND delete_flag=0 AND cn12_creation_ready=1 LIMIT 2%s",
                           character,
                           locking ? " FOR UPDATE" : "") ||
      !database->exec_redacted() || database->get_n_rows() != 1 || !database->fetch() ||
      !database->is_valid_col(0) || database->is_valid_col(1) || !database->get_uint(0, stored) ||
      !stored || (hint && hint != stored))
    return false;
  member = stored;
  return true;
}


bool Sql(MySQL* database, const char* query) {
  return database && database->set_query("%s", query) && database->exec_redacted();
}


bool ExactRoute(MySQL* database, int group) {
  DBMgr* manager = GlobalData::s_db_mgr;
  if (!manager || !database || group < 0 || group >= 18)
    return false;
  if (!manager->isActiveGlobalDB() &&
      (!G_CEnvironment() || G_CEnvironment()->get_server_group() != group))
    return false;
  MySQL* expected =
      DBMgr::IsFeatureDBThreadContext()
          ? manager->GetDBHandle(DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(group))
          : manager->GetDBHandleExact(DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(group));
  return database == expected;
}


bool MapRoute(
    DBMgr* manager, int user, int local_group, uint32_t hint, uint32_t character, Route& output) {
  output = Route();
  if (!manager || DBMgr::IsFeatureDBThreadContext() || user < 0 || !character)
    return false;
  int group = local_group;
  uint32_t member = hint;
  if (manager->isActiveGlobalDB()) {
    DBMgr::stUserDBInfo_t mapping;
    if (!manager->CopyLegacyUserDBInfo(user, mapping) ||
        (mapping.charac_no && mapping.charac_no != character) || (hint && mapping.m_id != hint))
      return false;
    group = static_cast<int>(mapping.server_id);
    member = mapping.m_id;
  }
  if (group < 0 || group >= 18)
    return false;
  MySQL* exact = manager->GetDBHandleExact(DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(group));
  if (!exact || manager->GetDBHandle(DB_HANDLE_2, SERVER_GROUP_DEFAULT) != exact)
    return false;
  output.db2 = exact;
  output.group = group;
  output.member = member;
  output.character = character;
  return true;
}


}  // namespace

Coverage::Coverage()
    : canonical_writers_installed(false), load_and_publication_gates_installed(false),
      deletion_gate_installed(false), dirty_retry_producers_installed(false) {
}


Route::Route() : db2(0), group(-1), member(0), character(0) {
}


WriteGuard::WriteGuard()
    : db3_(0), connection_(0), attempted_(false), acquired_(false), owns_transaction_(false),
      finished_(false), pinned_db2_(false), pinned_db3_(false), finish_successful_(false) {
}


WriteGuard::~WriteGuard() {
  bool intact = true;
  if (owns_transaction_)
    intact = Cleanup(false) && intact;
  if (pinned_db3_)
    intact = db3_->EndPinnedLegacyExecution() && intact;
  if (pinned_db2_)
    intact = route_.db2->EndPinnedLegacyExecution() && intact;
  if (!intact) {
    if (db3_)
      (void)db3_->reset_connection_redacted();
    if (route_.db2 && route_.db2 != db3_)
      (void)route_.db2->reset_connection_redacted();
  }
}


const Route& WriteGuard::BoundRoute() const {
  return route_;
}


bool WriteGuard::CoversDatabase(const MySQL* actual) const {
  return !Enabled() || (acquired_ && actual && (actual == route_.db2 || actual == db3_) &&
                        route_.db2->LegacyExecutionPinIntact() && db3_->LegacyExecutionPinIntact());
}


bool WriteGuard::Stable() const {
  if (!acquired_ || !pinned_db2_ || !pinned_db3_ || !route_.db2 || !db3_ ||
      !route_.db2->LegacyExecutionPinIntact() || !db3_->LegacyExecutionPinIntact())
    return false;
  bool active = false;
  unsigned long long current = 0;
  return route_.db2->QueryTransactionState(active) && active &&
         Sql(route_.db2, "SELECT CONNECTION_ID()") && route_.db2->get_n_rows() == 1 &&
         route_.db2->fetch() && route_.db2->get_ulonglong(0, current) && current == connection_ &&
         route_.db2->LegacyExecutionPinIntact() && db3_->LegacyExecutionPinIntact();
}


bool WriteGuard::LockRows() {
  char query[512] = {};
  for (unsigned kind = 1; kind <= 2; ++kind) {
    const uint32_t owner = kind == 1 ? route_.member : route_.character;
    const int length = std::snprintf(
        query,
        sizeof(query),
        "INSERT IGNORE INTO cn12_gm_reward_owner(server_group,owner_kind,owner_id,revision) "
        "SELECT %d,%u,%u,0 FROM DUAL WHERE CONNECTION_ID()=%llu",
        route_.group,
        kind,
        owner,
        connection_);
    if (length < 0 || static_cast<size_t>(length) >= sizeof(query) || !Stable() ||
        !Sql(route_.db2, query) || !Stable())
      return false;
    const int selected =
        std::snprintf(query,
                      sizeof(query),
                      "SELECT revision,pending_key FROM cn12_gm_reward_owner WHERE server_group=%d "
                      "AND owner_kind=%u AND owner_id=%u AND CONNECTION_ID()=%llu FOR UPDATE",
                      route_.group,
                      kind,
                      owner,
                      connection_);
    if (selected < 0 || static_cast<size_t>(selected) >= sizeof(query) || !Sql(route_.db2, query) ||
        route_.db2->get_n_rows() != 1 || !route_.db2->fetch() || !route_.db2->is_valid_col(0) ||
        !route_.db2->is_valid_col(1) || route_.db2->is_valid_col(2) || route_.db2->is_valid_data(1))
      return false;
    unsigned long long revision = 0;
    if (!route_.db2->get_ulonglong(0, revision) ||
        revision == std::numeric_limits<unsigned long long>::max() || !Stable())
      return false;
  }
  // Current locking read, not an earlier REPEATABLE READ snapshot. A delete
  // or owner rebind that finished while we waited cannot retain authority.
  uint32_t member = 0;
  return Owner(route_.db2, route_.member, route_.character, member, true) && Stable() &&
         gm_reward_db::LegacySaveAllowed(
             route_.db2, route_.group, route_.member, route_.character) &&
         Stable();
}


bool WriteGuard::AcquireBound(
    MySQL* database, int group, uint32_t member, uint32_t character, bool allow_inference) {
  if (attempted_)
    return false;
  attempted_ = true;
  if (!Enabled()) {
    acquired_ = true;
    return true;
  }
  if ((!member && !allow_inference) || !character || !ExactRoute(database, group))
    return false;
  route_.db2 = database;
  route_.group = group;
  route_.member = member;
  route_.character = character;
  DBMgr* manager = GlobalData::s_db_mgr;
  db3_ = DBMgr::IsFeatureDBThreadContext()
             ? manager->GetDBHandle(DB_HANDLE_3, static_cast<ENUM_SERVER_GROUP>(group))
             : manager->GetDBHandleExact(DB_HANDLE_3, static_cast<ENUM_SERVER_GROUP>(group));
  if (!db3_ || !database->BeginPinnedLegacyExecution())
    return false;
  pinned_db2_ = true;
  if (!db3_->BeginPinnedLegacyExecution())
    return false;
  pinned_db3_ = true;
  bool active = false;
  unsigned long long autocommit = 0;
  // Pin and observe existing transaction BEFORE any authority/schema SELECT;
  // otherwise a reconnect could silently discard a caller's transaction.
  if (!database->QueryTransactionState(active) ||
      !Sql(database, "SELECT CONNECTION_ID(),@@autocommit") || database->get_n_rows() != 1 ||
      !database->fetch() || !database->get_ulonglong(0, connection_) || !connection_ ||
      !database->get_ulonglong(1, autocommit) || autocommit != 1u)
    return false;
  uint32_t actual_member = 0;
  if (!Owner(database, member, character, actual_member) || !SchemaReady(database))
    return false;
  route_.member = actual_member;
  if (!active) {
    owns_transaction_ = true;
    if (!Sql(database, "START TRANSACTION"))
      return false;
  }
  acquired_ = true;
  const bool locked = Stable() && LockRows();
  if (!locked)
    acquired_ = false;
  return locked;
}


bool WriteGuard::AcquireExact(MySQL* database, int group, uint32_t member, uint32_t character) {
  return AcquireBound(database, group, member, character, false);
}


bool WriteGuard::AcquireRouted(int user, uint32_t hint, uint32_t character) {
  if (!Enabled())
    return AcquireExact(0, 0, 0, 0);
  Route route;
  const int group = G_CEnvironment() ? G_CEnvironment()->get_server_group() : -1;
  return MapRoute(GlobalData::s_db_mgr, user, group, hint, character, route) &&
         AcquireBound(route.db2, route.group, route.member, route.character, true);
}


bool WriteGuard::AcquireForCharacter(int group, uint32_t character) {
  if (!Enabled())
    return AcquireExact(0, 0, 0, 0);
  DBMgr* manager = GlobalData::s_db_mgr;
  if (!manager || group < 0 || group >= 18 || !character)
    return false;
  MySQL* database =
      DBMgr::IsFeatureDBThreadContext()
          ? manager->GetDBHandle(DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(group))
          : manager->GetDBHandleExact(DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(group));
  return AcquireBound(database, group, 0, character, true);
}


bool WriteGuard::Cleanup(bool commit) {
  if (!owns_transaction_)
    return !commit || Stable();
  const bool intact = route_.db2 && pinned_db2_ && route_.db2->LegacyExecutionPinIntact();
  const bool result =
      intact && (!commit || Stable()) && Sql(route_.db2, commit ? "COMMIT" : "ROLLBACK");
  bool active = true;
  const bool closed = result && route_.db2->LegacyExecutionPinIntact() &&
                      route_.db2->QueryTransactionState(active) && !active &&
                      db3_->LegacyExecutionPinIntact();
  if (closed)
    owns_transaction_ = false;
  return closed;
}


bool WriteGuard::Finish(bool successful) {
  if (!attempted_ || !acquired_ || finished_)
    return false;
  if (!Enabled()) {
    finished_ = true;
    finish_successful_ = successful;
    return successful;
  }
  if (!successful || !Stable()) {
    (void)Cleanup(false);
    finished_ = true;
    return false;
  }
  // Joined transaction locks/pins remain until the caller's original commit
  // and guard destruction. Only our own transaction is committed here.
  const bool completed = !owns_transaction_ || Cleanup(true);
  finished_ = true;
  finish_successful_ = completed;
  return completed;
}


bool WriteGuard::StorageCommitted() const {
  if (!finished_ || !finish_successful_)
    return false;
  if (!Enabled())
    return true;
  bool db2_active = true, db3_active = true;
  return pinned_db2_ && pinned_db3_ && route_.db2 && db3_ &&
         route_.db2->LegacyExecutionPinIntact() && db3_->LegacyExecutionPinIntact() &&
         route_.db2->QueryTransactionState(db2_active) && !db2_active &&
         db3_->QueryTransactionState(db3_active) && !db3_active;
}


RecoveryLoadProof::RecoveryLoadProof() : permit_token(0), section(0) {
}


RecoveryLoadGate::~RecoveryLoadGate() {
}


bool ConfigureRecoveryLoadGate(const RecoveryLoadGate* gate) {
  if (recovery_load_gate || !gate)
    return false;
  recovery_load_gate = gate;
  return true;
}


bool Configure(const Coverage& coverage) {
  if (enabled || !coverage.canonical_writers_installed ||
      !coverage.load_and_publication_gates_installed || !coverage.deletion_gate_installed ||
      !coverage.dirty_retry_producers_installed)
    return false;
  enabled = true;
  return true;
}


bool Enabled() {
  return enabled;
}


bool Resolve(
    DBMgr* manager, int user, int local_group, uint32_t hint, uint32_t character, Route& output) {
  output = Route();
  if (!Enabled())
    return true;
  Route route;
  uint32_t member = 0;
  // GetDBHandle's legacy LOG fallback is never a native DB2 proof.
  if (!MapRoute(manager, user, local_group, hint, character, route) ||
      !Owner(route.db2, route.member, character, member))
    return false;
  output = route;
  output.member = member;
  output.character = character;
  return true;
}


bool AllowExact(MySQL* database, int group, uint32_t member, uint32_t character) {
  if (!Enabled())
    return true;
  uint32_t actual_member = 0;
  return member && character && ExactRoute(database, group) &&
         Owner(database, member, character, actual_member) && SchemaReady(database) &&
         gm_reward_db::LegacySaveAllowed(database, group, member, character);
}


bool AllowRouted(int user, uint32_t member_hint, uint32_t character) {
  if (!Enabled())
    return true;
  DBMgr* manager = GlobalData::s_db_mgr;
  const int local_group = G_CEnvironment() ? G_CEnvironment()->get_server_group() : -1;
  Route route;
  return Resolve(manager, user, local_group, member_hint, character, route) &&
         AllowExact(route.db2, route.group, route.member, route.character);
}


bool AllowOrdinaryLoad(int user, uint32_t member_hint, uint32_t character) {
  return AllowRouted(user, member_hint, character);
}


bool AllowPrivateRawLoad(int user, uint32_t hint, uint32_t character, uint8_t section) {
  if (!Enabled() || !recovery_load_gate || section < kCharacterBaseline ||
      section > kAccountBaseline)
    return false;
  Route route;
  const int local_group = G_CEnvironment() ? G_CEnvironment()->get_server_group() : -1;
  RecoveryLoadProof proof;
  if (!Resolve(GlobalData::s_db_mgr, user, local_group, hint, character, route) ||
      !recovery_load_gate->FindPrivateRawLoad(user, route, section, proof) || !proof.permit_token ||
      proof.section != section || !gm_reward_owner::ValidIdentity(proof.identity) ||
      proof.identity.routing_user != user || proof.identity.member_id != route.member ||
      proof.identity.character_no != route.character || proof.identity.server_group != route.group)
    return false;
  uint8_t key = 0, hash = 0;
  for (unsigned index = 0; index < 32; ++index) {
    key |= proof.entitlement_key.bytes[index];
    hash |= proof.payload_hash.bytes[index];
  }
  return key && hash && recovery_load_gate->AuthorizePrivateRawLoad(route.db2, route, proof);
}


}  // namespace gm_web_job_legacy
