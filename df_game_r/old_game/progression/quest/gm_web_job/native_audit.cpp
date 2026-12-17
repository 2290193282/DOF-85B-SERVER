#include "old_game/progression/quest/gm_web_job/native_audit.h"

#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "common/types/compressed_blob.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"
#include "old_data/db/character/gm_reward_owner/account_quest_consumer.h"
#include "old_game/progression/quest/gm_reward_owner/achievement_projector.h"

#include <cstdio>
#include <cstring>

namespace gm_web_job {
namespace {
using namespace gm_reward_owner;

gm_web_job_db::Configuration configuration;
NativeAuditGate* gate = 0;
bool configured = false;


std::string Number(uint64_t value) {
  char bytes[32];
  std::snprintf(bytes, sizeof(bytes), "%llu", static_cast<unsigned long long>(value));
  return bytes;
}


Digest Copy(const uint8_t* bytes) {
  Digest value;
  std::memcpy(value.bytes, bytes, 32u);
  return value;
}


bool Nonzero(const uint8_t* bytes, size_t size) {
  for (size_t i = 0; i < size; ++i)
    if (bytes[i])
      return true;
  return false;
}


std::string Literal(const uint8_t* bytes, size_t size = 32u) {
  const char digits[] = "0123456789abcdef";
  std::string result = "UNHEX('";
  for (size_t i = 0; i < size; ++i) {
    result += digits[bytes[i] >> 4];
    result += digits[bytes[i] & 15u];
  }
  return result + "')";
}


bool Sql(MySQL* db, const std::string& query) {
  return db && query.size() < 24576u && db->set_query("%s", query.c_str()) && db->exec_redacted();
}


bool Columns(MySQL* db, int count) {
  return db && db->is_valid_col(count - 1) && !db->is_valid_col(count);
}


bool Scalar(MySQL* db, const std::string& query, uint64_t& value) {
  unsigned long long result = 0;
  if (!Sql(db, query) || !Columns(db, 1) || db->get_n_rows() != 1 || !db->fetch() ||
      !db->get_ulonglong(0, result))
    return false;
  value = result;
  return true;
}


bool AuditKey(const Digest& job, uint16_t event, uint16_t node, Digest& output) {
  const uint8_t prefix[] = {'G', 'M', 'A', 'U', 'D', 'I', 'T', 1};
  Bytes bytes(prefix, prefix + sizeof(prefix));
  bytes.insert(bytes.end(), job.bytes, job.bytes + 32u);
  bytes.push_back(event & 255u);
  bytes.push_back(event >> 8);
  bytes.push_back(node & 255u);
  bytes.push_back(node >> 8);
  return Hash(bytes, output);
}


bool SchemaReady(MySQL* db) {
  uint64_t count = 0;
  if (!Scalar(
          db,
          "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() AND table_name='cn12_gm_web_job_audit' AND engine='InnoDB'",
          count) ||
      count != 1u)
    return false;
  if (!Scalar(
          db,
          "SELECT COUNT(*) FROM (SELECT INDEX_NAME FROM information_schema.statistics WHERE table_schema=DATABASE() AND table_name='cn12_gm_web_job_audit' AND non_unique=0 GROUP BY index_name HAVING GROUP_CONCAT(column_name ORDER BY seq_in_index)='job_key,audit_key' AND SUM(sub_part IS NOT NULL)=0) gm_audit_key",
          count) ||
      count != 1u)
    return false;
  if (!Scalar(
          db,
          "SELECT COUNT(*) FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='cn12_gm_web_job_audit'",
          count) ||
      count != 12u)
    return false;
  const char* digests[] = {
      "job_key", "audit_key", "request_hash", "entitlement_key", "payload_hash"};
  for (unsigned i = 0; i < 5; ++i)
    if (!Scalar(
            db,
            "SELECT COUNT(*) FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='cn12_gm_web_job_audit' AND column_name='" +
                std::string(digests[i]) +
                "' AND data_type='binary' AND character_maximum_length=32 AND is_nullable='NO'",
            count) ||
        count != 1u)
      return false;
  return true;
}


std::string RowKey(const NativeAuditMessage& message) {
  return "job_key=" + Literal(message.job_key) + " AND audit_key=" + Literal(message.audit_key);
}


std::string ExactPredicate(const NativeAuditMessage& message) {
  const Identity id = gm_reward_db::DecodeIdentity(message.current);
  return RowKey(message) + " AND request_hash=" + Literal(message.request_hash) +
         " AND entitlement_key=" + Literal(message.entitlement_key) +
         " AND payload_hash=" + Literal(message.payload_hash) +
         " AND authenticated_uid=" + Number(id.authenticated_uid) +
         " AND m_id=" + Number(id.member_id) + " AND charac_no=" + Number(id.character_no) +
         " AND server_group=" + Number(id.server_group) +
         " AND event_kind=" + Number(message.event_kind) +
         " AND completed_revision=" + Number(message.completed_revision);
}


bool Existing(MySQL* db, const NativeAuditMessage& message, bool& found) {
  uint64_t count = 0;
  found = false;
  if (!Scalar(db, "SELECT COUNT(*) FROM cn12_gm_web_job_audit WHERE " + RowKey(message), count) ||
      count > 1u)
    return false;
  if (!count)
    return true;
  if (!Scalar(db,
              "SELECT COUNT(*) FROM cn12_gm_web_job_audit WHERE " + ExactPredicate(message),
              count) ||
      count != 1u)
    return false;
  found = true;
  return true;
}


class Transaction {
public:


  explicit Transaction(MySQL* db) : db_(db), connection_(0), open_(false) {
  }


  bool Begin() {
    unsigned long long connection = 0, autocommit = 0;
    if (!Sql(db_, "SELECT CONNECTION_ID(),@@autocommit") || !Columns(db_, 2) ||
        db_->get_n_rows() != 1 || !db_->fetch() || !db_->get_ulonglong(0, connection) ||
        !db_->get_ulonglong(1, autocommit) || !connection || autocommit != 1u)
      return false;
    connection_ = connection;
    open_ = Sql(db_, "START TRANSACTION");
    return open_ && Stable();
  }


  bool Stable() const {
    uint64_t value = 0;
    return Scalar(db_, "SELECT CONNECTION_ID()", value) && value == connection_;
  }


  std::string Predicate() const {
    return "CONNECTION_ID()=" + Number(connection_);
  }


  bool Dml(const std::string& query) {
    return query.find(Predicate()) != std::string::npos && Stable() && Sql(db_, query) && Stable();
  }


  bool Commit() {
    if (!Stable())
      return false;
    const bool success = Sql(db_, "COMMIT") && Stable();
    if (!success && !Sql(db_, "ROLLBACK"))
      db_->reset_connection_redacted();
    open_ = false;
    return success;
  }


  ~Transaction() {
    if (open_ && (!Stable() || !Sql(db_, "ROLLBACK")))
      db_->reset_connection_redacted();
  }


private:
  MySQL* db_;
  uint64_t connection_;
  bool open_;
};


bool CompletedProof(MySQL* db, const NativeAuditMessage& message) {
  const Identity id = gm_reward_db::DecodeIdentity(message.current);
  gm_reward_db::MySQLRewardStore store(id.server_group, configuration.reward_integration);
  Intent intent;
  Digest hash;
  if (store.Load(id, Copy(message.entitlement_key), intent, hash) != kCompleted ||
      hash != Copy(message.payload_hash) || intent.job_key != Copy(message.job_key) ||
      intent.plan_hash != Copy(message.request_hash) || intent.node_id != message.node ||
      intent.expected_owner_revision == static_cast<uint64_t>(-1) ||
      intent.expected_owner_revision + 1u != message.completed_revision)
    return false;
  gm_web_job_db::EntitlementFacts facts;
  if (intent.scope == 2u) {
    uint8_t state = 0;
    uint64_t revision = 0;
    gm_account_quest_db::AccountEntitlementStatus account;
    return configuration.reward_integration.account_quest_owner_installed &&
           configuration.reward_integration.account_quest_gate &&
           ReadNativeJournalState(db, id, intent, hash, state, revision) == kReady &&
           state == gm_web_job_db::kEntitlementReleased && revision == message.completed_revision &&
           gm_account_quest_db::PriorEntitlement(
               db,
               id,
               intent.node_id,
               *configuration.reward_integration.account_quest_gate,
               account) == kCompleted &&
           account.original_reward_receiver == id.character_no &&
           account.entitlement_key == intent.entitlement_key && account.payload_hash == hash;
  }
  return gm_web_job_db::ReadEntitlementState(db,
                                             id,
                                             message.node,
                                             intent.period,
                                             intent.entitlement_key,
                                             facts,
                                             intent.node_kind) == kReady &&
         facts.state == gm_web_job_db::kEntitlementReleased && facts.RewardConfirmed() &&
         facts.payload_hash == hash && facts.accepted_job_key == intent.job_key &&
         facts.completed_revision == message.completed_revision;
}


bool HistoricalProof(const NativeAuditMessage& message) {
  const Identity id = gm_reward_db::DecodeIdentity(message.current);
  gm_reward_db::MySQLRewardStore store(id.server_group, configuration.reward_integration);
  std::vector<Cell> cells;
  Bytes clear(30000u);
  unsigned size = clear.size();
  if (store.ReadDomain(id, kCharacterQuest, cells) != kReady || cells.size() != 43u ||
      cells[0].kind != kBinary || cells[0].binary.empty() ||
      uncompress_zip(reinterpret_cast<char*>(&clear[0]),
                     size,
                     reinterpret_cast<const char*>(&cells[0].binary[0]),
                     cells[0].binary.size()) != 1 ||
      size != clear.size())
    return false;
  for (size_t i = 0; i < clear.size(); ++i)
    if (clear[i] > 1u)
      return false;
  if (clear[message.node] == 1u)
    return true;
  cells.clear();
  if (store.ReadDomain(id, kAchievement, cells) == kReady &&
      HasLegacyAchievementCompletion(cells, message.node))
    return true;
  if (!configuration.reward_integration.account_quest_owner_installed ||
      !configuration.reward_integration.account_quest_gate)
    return false;
  cells.clear();
  gm_reward_owner::AccountQuestImage account;
  if (store.ReadDomain(id, kAccountQuestState, cells) != kReady ||
      !DecodeAccountQuestImage(cells, account))
    return false;
  for (size_t index = 0; index < account.states.size(); ++index)
    if (account.states[index].quest == message.node && account.states[index].state == 2u)
      return true;
  return false;
}


Result ReadCanonicalForAudit(MySQL* database, const NativeAuditMessage& message, Request& output) {
  gm_web_job_db::Configuration input = configuration;
  if (message.event_kind == kAuditRejected) {
    // A canonical OWN job from an older PVF/rule can be permanently rejected.
    // Only the rejection audit adopts its stored immutable metadata; no
    // reward, snapshot, Complete or Finished capability is relaxed here.
    if (!Sql(database,
             "SELECT pvf_hash,rule_hash FROM cn12_gm_web_job_request WHERE job_key=" +
                 Literal(message.job_key) + " LIMIT 2") ||
        !Columns(database, 2) || database->get_n_rows() != 1 || !database->fetch() ||
        database->get_binary_length(0) != 32 || database->get_binary_length(1) != 32 ||
        !database->get_binary(0, input.pvf_hash.bytes, 32u) ||
        !database->get_binary(1, input.rule_hash.bytes, 32u))
      return kInvalid;
  }
  return gm_web_job_db::ReadAndAuthorizeJob(database,
                                            gm_reward_db::DecodeIdentity(message.current),
                                            Copy(message.job_key),
                                            Copy(message.request_hash),
                                            input,
                                            output);
}


bool Send(const NativeAuditMessage& message, MsgQueueMgr::QUEUE_IDX queue) {
  if (!GlobalData::msgq_mgr() || !GlobalData::s_stream_pool)
    return false;
  CStreamGuard stream(GlobalData::s_stream_pool->Acquire("gm_native_audit", 0), true);
  if (!stream.Get())
    return false;
  stream << static_cast<int>(kNativeAuditSignal);
  stream << message.current.routing_user;
  return stream.put_binary(const_cast<NativeAuditMessage*>(&message), sizeof(message)) == 1 &&
         GlobalData::msgq_mgr()->put(queue, stream) == 1;
}


} // namespace


NativeAuditGate::~NativeAuditGate() {
}


bool HasLegacyAchievementCompletion(const std::vector<gm_reward_owner::Cell>& cells,
                                    uint16_t node) {
  if (!node || node >= 30000u || ValidateAchievementSnapshotRow(kAchievement, cells) != kReady ||
      !cells[0].number)
    return false;
  Bytes raw(6144u);
  unsigned size = raw.size();
  if (uncompress_zip(reinterpret_cast<char*>(&raw[0]),
                     size,
                     reinterpret_cast<const char*>(&cells[1].binary[0]),
                     cells[1].binary.size()) != 1 ||
      size != raw.size())
    return false;
  for (size_t index = 0; index < 512u; ++index) {
    uint32_t id = 0;
    std::memcpy(&id, &raw[index * 12u], sizeof(id));
    if (id != node)
      continue;
    for (unsigned offset = 4u; offset < 10u; ++offset)
      if (raw[index * 12u + offset])
        return false;
    return true;
  }
  return false;
}


Result ReadNativeJournalState(MySQL* database,
                              const Identity& current,
                              const Intent& accepted,
                              const Digest& hash,
                              uint8_t& state,
                              uint64_t& completed_revision) {
  state = gm_web_job_db::kEntitlementAbsent;
  completed_revision = 0;
  Bytes expected;
  Digest expected_hash;
  if (!ValidIdentity(current) || !SameOwner(current, accepted.accepted_identity) ||
      Validate(accepted) != kReady || !Encode(accepted, expected) ||
      !Hash(expected, expected_hash) || expected_hash != hash ||
      !gm_web_job_db::VerifyAuthority(database, current))
    return kIdentityMismatch;
  if (!Sql(
          database,
          "SELECT payload_hash,payload_size,status,released,expected_revision,authenticated_uid,m_id,charac_no,server_group,character_unique,domain_count,mail_count FROM cn12_gm_reward_step WHERE entitlement_key=" +
              Literal(accepted.entitlement_key.bytes) + " LIMIT 2") ||
      !Columns(database, 12) || database->get_n_rows() != 1 || !database->fetch())
    return kRetry;
  Digest stored;
  unsigned long long values[11] = {};
  if (database->get_binary_length(0) != 32 || !database->get_binary(0, stored.bytes, 32u) ||
      stored != hash)
    return kConflict;
  for (int column = 1; column < 12; ++column)
    if (!database->get_ulonglong(column, values[column - 1]))
      return kInvalid;
  if (values[0] != expected.size() || values[1] > 1u || values[2] > values[1] ||
      values[3] != accepted.expected_owner_revision || values[3] == static_cast<uint64_t>(-1) ||
      values[4] != current.authenticated_uid || values[5] != current.member_id ||
      values[6] != current.character_no ||
      values[7] != static_cast<uint64_t>(current.server_group) ||
      values[8] != accepted.accepted_identity.character_unique ||
      values[9] != accepted.domains.size() || values[10] != accepted.mails.size())
    return kIdentityMismatch;
  if (!Sql(database,
           "SELECT ordinal,payload FROM cn12_gm_reward_chunk WHERE entitlement_key=" +
               Literal(accepted.entitlement_key.bytes) + " ORDER BY ordinal LIMIT 129") ||
      !Columns(database, 2) ||
      database->get_n_rows() != static_cast<int>((expected.size() + 8191u) / 8192u))
    return kInvalid;
  Bytes actual;
  for (uint32_t index = 0; actual.size() < expected.size(); ++index) {
    const size_t remaining = expected.size() - actual.size();
    const unsigned count = remaining < 8192u ? remaining : 8192u;
    unsigned ordinal = 0;
    if (!database->fetch() || !database->get_uint(0, ordinal) || ordinal != index ||
        database->get_binary_length(1) != static_cast<int>(count))
      return kInvalid;
    Bytes chunk(count);
    if (!database->get_binary(1, &chunk[0], count))
      return kInvalid;
    actual.insert(actual.end(), chunk.begin(), chunk.end());
  }
  if (actual != expected)
    return kConflict;
  state = gm_web_job_db::kEntitlementPrepared;
  if (!values[1])
    return kReady;
  const size_t required = accepted.domains.size() + accepted.mails.size() + accepted.effects.size();
  if (!Sql(
          database,
          "SELECT receipt_kind,ordinal,payload_hash FROM cn12_gm_reward_receipt WHERE entitlement_key=" +
              Literal(accepted.entitlement_key.bytes) +
              " ORDER BY receipt_kind,ordinal LIMIT 4616") ||
      !Columns(database, 3) || database->get_n_rows() != static_cast<int>(required))
    return kInvalid;
  const size_t counts[] = {accepted.domains.size(), accepted.mails.size(), accepted.effects.size()};
  for (unsigned kind = 1; kind <= 3; ++kind) {
    for (unsigned ordinal = 0; ordinal < counts[kind - 1]; ++ordinal) {
      unsigned stored_kind = 0, stored_ordinal = 0;
      Digest receipt;
      if (!database->fetch() || !database->get_uint(0, stored_kind) || stored_kind != kind ||
          !database->get_uint(1, stored_ordinal) || stored_ordinal != ordinal ||
          database->get_binary_length(2) != 32 || !database->get_binary(2, receipt.bytes, 32u) ||
          receipt != hash)
        return kInvalid;
    }
  }
  completed_revision = accepted.expected_owner_revision + 1u;
  state =
      values[2] ? gm_web_job_db::kEntitlementReleased : gm_web_job_db::kEntitlementCompletedFenced;
  return kReady;
}


bool ConfigureNativeAudit(const gm_web_job_db::Configuration& input,
                          bool registry_783_verified,
                          NativeAuditGate& input_gate) {
  if (configured || !registry_783_verified || !input.explicit_authenticated_self_policy ||
      !input.registry_781_verified || !input.immutable_request_schema_verified ||
      !input.reward_integration.access)
    return false;
  configuration = input;
  gate = &input_gate;
  configured = true;
  return true;
}


bool ValidateNativeAudit(const NativeAuditMessage& message, bool reply) {
  Digest key;
  if (message.magic != kNativeAuditMagic || message.version != kNativeAuditVersion ||
      message.reserved || !message.nonce ||
      !ValidIdentity(gm_reward_db::DecodeIdentity(message.current)) ||
      !Nonzero(message.job_key, 32u) || !Nonzero(message.request_hash, 32u) ||
      !AuditKey(Copy(message.job_key), message.event_kind, message.node, key) ||
      key != Copy(message.audit_key))
    return false;
  if (message.event_kind == kAuditCompletedStep) {
    if (!message.node || message.node >= 30000u || !message.completed_revision ||
        !Nonzero(message.entitlement_key, 32u) || !Nonzero(message.payload_hash, 32u))
      return false;
  } else {
    if (message.completed_revision || Nonzero(message.entitlement_key, 32u) ||
        Nonzero(message.payload_hash, 32u))
      return false;
    if (message.event_kind == kAuditHistorical) {
      if (!message.node || message.node >= 30000u)
        return false;
    } else if ((message.event_kind != kAuditFinished && message.event_kind != kAuditRejected) ||
               message.node)
      return false;
  }
  return reply ? message.result >= kReady + 1u && message.result <= kReleased + 1u
               : message.result == 0;
}


bool MakeNativeAudit(const Identity& id,
                     const Digest& job,
                     const Digest& request_hash,
                     const Digest& key,
                     const Digest& hash,
                     uint16_t event,
                     uint16_t node,
                     uint64_t revision,
                     uint64_t nonce,
                     NativeAuditMessage& output) {
  NativeAuditMessage message = {};
  Digest audit;
  message.magic = kNativeAuditMagic;
  message.version = kNativeAuditVersion;
  message.current = gm_reward_db::EncodeIdentity(id);
  message.nonce = nonce;
  std::memcpy(message.job_key, job.bytes, 32u);
  std::memcpy(message.request_hash, request_hash.bytes, 32u);
  std::memcpy(message.entitlement_key, key.bytes, 32u);
  std::memcpy(message.payload_hash, hash.bytes, 32u);
  message.event_kind = event;
  message.node = node;
  message.completed_revision = revision;
  if (!AuditKey(job, event, node, audit))
    return false;
  std::memcpy(message.audit_key, audit.bytes, 32u);
  if (!ValidateNativeAudit(message, false))
    return false;
  output = message;
  return true;
}


bool QueueNativeAudit(const NativeAuditMessage& message) {
  return configured && gate && ValidateNativeAudit(message, false) &&
         gate->AuthorizeAudit(message) && Send(message, MsgQueueMgr::FEATURE_DB_Q);
}


bool AppendNativeAudit(MySQL* database, const NativeAuditMessage& message) {
  if (!configured || !gate || !DBMgr::IsFeatureDBThreadContext() ||
      !ValidateNativeAudit(message, false) || !gate->AuthorizeAudit(message))
    return false;
  const Identity id = gm_reward_db::DecodeIdentity(message.current);
  if (!GlobalData::s_db_mgr ||
      GlobalData::s_db_mgr->GetDBHandle(
          DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(id.server_group)) != database)
    return false;
  Request request;
  if (!SchemaReady(database) || ReadCanonicalForAudit(database, message, request) != kReady)
    return false;
  if (message.event_kind == kAuditCompletedStep && !CompletedProof(database, message))
    return false;
  bool found = false;
  if (!Existing(database, message, found))
    return false;
  if (found)
    return true;
  bool committed = false;
  {
    Transaction transaction(database);
    if (!transaction.Begin() ||
        !Sql(database,
             "SELECT job_key FROM cn12_gm_web_job_request WHERE job_key=" +
                 Literal(message.job_key) + " AND " + transaction.Predicate() + " FOR UPDATE") ||
        database->get_n_rows() != 1 || !transaction.Stable() || !Existing(database, message, found))
      return false;
    if (found)
      return transaction.Commit();
    uint64_t terminal = 0;
    if (!Scalar(database,
                "SELECT COUNT(*) FROM cn12_gm_web_job_audit WHERE job_key=" +
                    Literal(message.job_key) + " AND event_kind IN(100,101)",
                terminal) ||
        terminal)
      return false;
    if (message.event_kind == kAuditCompletedStep) {
      if (!CompletedProof(database, message))
        return false;
    } else if (message.event_kind == kAuditHistorical) {
      if (!HistoricalProof(message))
        return false;
    } else if (message.event_kind == kAuditFinished || message.event_kind == kAuditRejected) {
      gm_web_job_db::OwnerStateFacts owner;
      uint64_t incomplete = 0;
      if (gm_web_job_db::ReadOwnerState(database, id, owner) != kReady || !owner.CanPrepare() ||
          !Scalar(
              database,
              "SELECT COUNT(*) FROM cn12_gm_reward_step s JOIN cn12_gm_reward_chunk c ON c.entitlement_key=s.entitlement_key AND c.ordinal=0 WHERE s.authenticated_uid=" +
                  Number(id.authenticated_uid) + " AND s.m_id=" + Number(id.member_id) +
                  " AND s.charac_no=" + Number(id.character_no) + " AND s.server_group=" +
                  Number(id.server_group) + " AND (s.status<>1 OR s.released<>1)",
              incomplete) ||
          incomplete)
        return false;
    }
    const std::string values =
        Literal(message.job_key) + "," + Literal(message.audit_key) + "," +
        Literal(message.request_hash) + "," + Literal(message.entitlement_key) + "," +
        Literal(message.payload_hash) + "," + Number(id.authenticated_uid) + "," +
        Number(id.member_id) + "," + Number(id.character_no) + "," + Number(id.server_group) + "," +
        Number(message.event_kind) + "," + Number(message.completed_revision) + ",NOW()";
    if (!transaction.Dml(
            "INSERT INTO cn12_gm_web_job_audit(job_key,audit_key,request_hash,entitlement_key,payload_hash,authenticated_uid,m_id,charac_no,server_group,event_kind,completed_revision,created_at) SELECT " +
            values + " FROM DUAL WHERE " + transaction.Predicate()))
      return false;
    committed = transaction.Commit();
  }
  // COMMIT acknowledgement may be lost. Read only after rollback/cleanup,
  // so an uncommitted row on this connection cannot masquerade as durable.
  return Existing(database, message, found) && found &&
         (committed || gate->AuthorizeAudit(message));
}


bool DBNativeAudit::dispatch(int signal, int user_idx, Stream* stream) {
  NativeAuditMessage request;
  if (signal != kNativeAuditSignal || !stream || stream->length() != sizeof(request) ||
      stream->get_binary(&request, sizeof(request)) != 1 || stream->length() ||
      request.current.routing_user != user_idx || !ValidateNativeAudit(request, false))
    return false;
  MySQL* database =
      DBMgr::IsFeatureDBThreadContext() && GlobalData::s_db_mgr
          ? GlobalData::s_db_mgr->GetDBHandle(
                DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(request.current.server_group))
          : 0;
  NativeAuditMessage reply = request;
  reply.result = (AppendNativeAudit(database, request) ? kCompleted : kRetry) + 1u;
  return ValidateNativeAudit(reply, true) && Send(reply, MsgQueueMgr::DISPATCH_Q);
}


int InterNativeAudit::dispatch_sig(CUser* user, char* payload, int size) {
  if (!configured || !gate || !user || !payload ||
      size != static_cast<int>(sizeof(NativeAuditMessage)))
    return 0;
  NativeAuditMessage reply;
  std::memcpy(&reply, payload, sizeof(reply));
  if (ValidateNativeAudit(reply, true))
    (void)gate->AcceptAuditReply(user, reply);
  return 0;
}


} // namespace gm_web_job
