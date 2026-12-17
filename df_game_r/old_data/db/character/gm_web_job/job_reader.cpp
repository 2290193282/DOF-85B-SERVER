#include "old_data/db/character/gm_web_job/job_reader.h"
#include "old_data/db/character/gm_web_job/job_discovery.h"

#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/core/mysql.h"
#include "old_data/db/core/db_legacy_feature_fence.h"

#include <cstdio>
#include <cstring>

namespace gm_web_job_db {
namespace {

Configuration configuration;
bool configured = false;

bool Nonzero(const uint8_t* value, size_t count) {
  for (size_t index = 0; index < count; ++index)
    if (value[index]) return true;
  return false;
}


gm_web_job::Digest DigestOf(const uint8_t* value) {
  gm_web_job::Digest result;
  std::memcpy(result.bytes, value, sizeof(result.bytes));
  return result;
}


std::string Literal(const gm_web_job::Digest& digest) {
  static const char hex[] = "0123456789abcdef";
  std::string result("UNHEX('");
  for (size_t index = 0; index < sizeof(digest.bytes); ++index) {
    result += hex[digest.bytes[index] >> 4u];
    result += hex[digest.bytes[index] & 15u];
  }
  return result + "')";
}


bool Columns(MySQL* database, int count) {
  return database && count > 0 && database->is_valid_col(count - 1) && !database->is_valid_col(count);
}


bool Sql(MySQL* database, const std::string& sql) {
  return database && sql.size() < 24576u && database->set_query("%s", sql.c_str()) && database->exec_redacted();
}


bool SchemaReady(MySQL* database) {
  unsigned long long count = 0;
  char primary_key[128] = {};
  return Sql(database, "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() "
      "AND table_name='cn12_gm_web_job_request' AND engine='InnoDB'") && Columns(database, 1) &&
      database->get_n_rows() == 1 && database->fetch() && database->get_ulonglong(0, count) && count == 1u &&
      Sql(database, "SELECT COUNT(*) FROM information_schema.columns WHERE table_schema=DATABASE() AND "
      "table_name='cn12_gm_web_job_request' AND is_nullable='NO' AND ((column_name IN "
      "('job_key','request_hash','pvf_hash','rule_hash') AND data_type='binary' AND character_maximum_length=32) OR "
      "(column_name='request_blob' AND data_type='blob') OR "
      "(column_name='authenticated_uid' AND data_type='bigint' AND LOCATE('unsigned',column_type)>0) OR "
      "(column_name='charac_no' AND data_type='int' AND LOCATE('unsigned',column_type)>0) OR "
      "(column_name='server_group' AND data_type='int' AND LOCATE('unsigned',column_type)=0) OR "
      "(column_name='encoding_version' AND data_type='smallint' AND LOCATE('unsigned',column_type)>0))") &&
      Columns(database, 1) && database->get_n_rows() == 1 && database->fetch() &&
      database->get_ulonglong(0, count) && count == 9u &&
      Sql(database, "SELECT GROUP_CONCAT(column_name ORDER BY seq_in_index SEPARATOR ',') "
      "FROM information_schema.statistics WHERE table_schema=DATABASE() AND table_name='cn12_gm_web_job_request' "
      "AND index_name='PRIMARY' AND non_unique=0 GROUP BY index_name") && Columns(database, 1) &&
      database->get_n_rows() == 1 && database->fetch() && database->get_str(0, primary_key, sizeof(primary_key)) &&
      std::strcmp(primary_key, "job_key") == 0 &&
      Sql(database, "SELECT job_key,request_hash,request_blob,authenticated_uid,charac_no,server_group,"
      "pvf_hash,rule_hash,encoding_version FROM cn12_gm_web_job_request LIMIT 0") && Columns(database, 9);
}


bool OwnerSchemaReady(MySQL* database) {
  unsigned long long count = 0;
  char key[128] = {};
  return Sql(database, "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() "
      "AND table_name IN ('cn12_gm_reward_owner','cn12_gm_reward_step') AND engine='InnoDB'") && Columns(database, 1) &&
      database->get_n_rows() == 1 && database->fetch() && database->get_ulonglong(0, count) && count == 2u &&
      Sql(database, "SELECT COUNT(*) FROM information_schema.columns WHERE table_schema=DATABASE() AND "
      "((table_name='cn12_gm_reward_owner' AND ((column_name='server_group' AND data_type='int' AND "
      "is_nullable='NO' AND LOCATE('unsigned',column_type)=0) OR (column_name='owner_kind' AND "
      "data_type='tinyint' AND is_nullable='NO' AND LOCATE('unsigned',column_type)>0) OR "
      "(column_name='owner_id' AND data_type='int' AND is_nullable='NO' AND LOCATE('unsigned',column_type)>0) OR "
      "(column_name='revision' AND data_type='bigint' AND is_nullable='NO' AND LOCATE('unsigned',column_type)>0) OR "
      "(column_name='pending_key' AND data_type='binary' AND is_nullable='YES' AND character_maximum_length=32))) OR "
      "(table_name='cn12_gm_reward_step' AND is_nullable='NO' AND ((column_name='entitlement_key' AND "
      "data_type='binary' AND character_maximum_length=32) OR (column_name='authenticated_uid' AND data_type='bigint' "
      "AND LOCATE('unsigned',column_type)>0) OR (column_name IN ('m_id','charac_no') AND data_type='int' "
      "AND LOCATE('unsigned',column_type)>0) OR (column_name='server_group' AND data_type='int' "
      "AND LOCATE('unsigned',column_type)=0))))") && Columns(database, 1) &&
      database->get_n_rows() == 1 && database->fetch() && database->get_ulonglong(0, count) && count == 10u &&
      Sql(database, "SELECT GROUP_CONCAT(column_name ORDER BY seq_in_index SEPARATOR ',') FROM "
      "information_schema.statistics WHERE table_schema=DATABASE() AND table_name='cn12_gm_reward_owner' "
      "AND index_name='PRIMARY' AND non_unique=0 AND sub_part IS NULL GROUP BY index_name") && Columns(database, 1) &&
      database->get_n_rows() == 1 && database->fetch() && database->get_str(0, key, sizeof(key)) &&
      std::strcmp(key, "server_group,owner_kind,owner_id") == 0 &&
      Sql(database, "SELECT GROUP_CONCAT(column_name ORDER BY seq_in_index SEPARATOR ',') FROM "
      "information_schema.statistics WHERE table_schema=DATABASE() AND table_name='cn12_gm_reward_step' "
      "AND index_name='PRIMARY' AND non_unique=0 AND sub_part IS NULL GROUP BY index_name") && Columns(database, 1) &&
      database->get_n_rows() == 1 && database->fetch() && database->get_str(0, key, sizeof(key)) &&
      std::strcmp(key, "entitlement_key") == 0;
}


bool EntitlementSchemaReady(MySQL* database) {
  unsigned long long count = 0;
  char key[128] = {};
  return OwnerSchemaReady(database) &&
      Sql(database, "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() "
      "AND table_name IN ('cn12_gm_reward_chunk','cn12_gm_reward_receipt') AND engine='InnoDB'") && Columns(database, 1) &&
      database->get_n_rows() == 1 && database->fetch() && database->get_ulonglong(0, count) && count == 2u &&
      Sql(database, "SELECT COUNT(*) FROM information_schema.columns WHERE table_schema=DATABASE() AND is_nullable='NO' AND "
      "((table_name='cn12_gm_reward_step' AND ((column_name='payload_hash' AND data_type='binary' AND character_maximum_length=32) OR "
      "(column_name='payload_size' AND data_type='int' AND LOCATE('unsigned',column_type)>0) OR "
      "(column_name IN ('status','released') AND data_type='tinyint' AND LOCATE('unsigned',column_type)>0) OR "
      "(column_name='expected_revision' AND data_type='bigint' AND LOCATE('unsigned',column_type)>0))) OR "
      "(table_name='cn12_gm_reward_chunk' AND ((column_name='entitlement_key' AND data_type='binary' AND character_maximum_length=32) OR "
      "(column_name='ordinal' AND data_type='int' AND LOCATE('unsigned',column_type)>0) OR (column_name='payload' AND data_type='blob'))) OR "
      "(table_name='cn12_gm_reward_receipt' AND ((column_name IN ('entitlement_key','payload_hash') AND data_type='binary' AND "
      "character_maximum_length=32) OR (column_name='receipt_kind' AND data_type='tinyint' AND LOCATE('unsigned',column_type)>0) OR "
      "(column_name='ordinal' AND data_type='int' AND LOCATE('unsigned',column_type)>0))))") && Columns(database, 1) &&
      database->get_n_rows() == 1 && database->fetch() && database->get_ulonglong(0, count) && count == 12u &&
      Sql(database, "SELECT GROUP_CONCAT(column_name ORDER BY seq_in_index SEPARATOR ',') FROM information_schema.statistics "
      "WHERE table_schema=DATABASE() AND table_name='cn12_gm_reward_chunk' AND index_name='PRIMARY' "
      "AND non_unique=0 AND sub_part IS NULL GROUP BY index_name") && Columns(database, 1) && database->get_n_rows() == 1 &&
      database->fetch() && database->get_str(0, key, sizeof(key)) && std::strcmp(key, "entitlement_key,ordinal") == 0 &&
      Sql(database, "SELECT GROUP_CONCAT(column_name ORDER BY seq_in_index SEPARATOR ',') FROM information_schema.statistics "
      "WHERE table_schema=DATABASE() AND table_name='cn12_gm_reward_receipt' AND index_name='PRIMARY' "
      "AND non_unique=0 AND sub_part IS NULL GROUP BY index_name") && Columns(database, 1) && database->get_n_rows() == 1 &&
      database->fetch() && database->get_str(0, key, sizeof(key)) && std::strcmp(key, "entitlement_key,receipt_kind,ordinal") == 0;
}


bool EntitlementSelector(const Message& request, gm_web_job::Digest& job_hash, std::string& period) {
  if (request.operation != kReadEntitlementState || request.chunk_size < 36u || request.chunk_size > 164u ||
      (request.chunk[32] != 1u && request.chunk[32] != 2u) ||
      (request.chunk[33] != 1u && request.chunk[33] != 2u) ||
      (request.chunk[32] == 2u && request.chunk[33] != 1u)) return false;
  const uint16_t size = request.chunk[34] | static_cast<uint16_t>(request.chunk[35] << 8u);
  if (size > 128u || request.chunk_size != 36u + size ||
      Nonzero(request.chunk + request.chunk_size, kChunkBytes - request.chunk_size)) return false;
  job_hash = DigestOf(request.chunk);
  period.assign(reinterpret_cast<const char*>(request.chunk + 36u), size);
  gm_web_job::Digest expected;
  return Nonzero(job_hash.bytes, 32) && gm_reward_owner::EntitlementKey(gm_reward_db::DecodeIdentity(request.identity),
      request.chunk[32], request.chunk[33], request.domain, period, expected) && expected == DigestOf(request.entitlement_key);
}


void Number(gm_web_job::Bytes& bytes, uint64_t value, unsigned count) {
  for (unsigned index = 0; index < count; ++index)
    bytes.push_back(static_cast<uint8_t>(value >> (index * 8u)));
}


bool Take(const gm_web_job::Bytes& bytes, size_t& offset, unsigned count, uint64_t& value) {
  if (count > 8u || offset > bytes.size() || count > bytes.size() - offset) return false;
  value = 0;
  for (unsigned index = 0; index < count; ++index)
    value |= static_cast<uint64_t>(bytes[offset++]) << (index * 8u);
  return true;
}


MySQL* Database(int group) {
  // Never share a legacy DB_Q socket. Reader operations are FEATURE_DB_Q only.
  return DBMgr::IsFeatureDBThreadContext() && GlobalData::s_db_mgr ?
      GlobalData::s_db_mgr->GetDBHandle(DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(group)) : 0;
}


bool Send(const Message& message, MsgQueueMgr::QUEUE_IDX queue, bool fenced = false) {
  if (!GlobalData::msgq_mgr() || !GlobalData::s_stream_pool) return false;
  CStreamGuard guard(GlobalData::s_stream_pool->Acquire("gm_web_job_reader", 0), true);
  if (!guard.Get()) return false;
  guard << static_cast<int>(kSignal);
  guard << message.identity.routing_user;
  if (guard.put_binary(const_cast<Message*>(&message), sizeof(message)) != 1) return false;
  return fenced ? legacy_feature_fence::QueueAfterLegacy(
      static_cast<legacy_feature_fence::FenceKind>(kSnapshotFenceKind), guard) :
      GlobalData::msgq_mgr()->put(queue, guard) == 1;
}


gm_web_job::Result ReadPayload(const Message& request, gm_web_job::Bytes& payload) {
  using namespace gm_reward_owner;
  if ((request.operation == kReadDomain || request.operation == kReadOwnerState ||
       request.operation == kReadEntitlementState) &&
      (!configuration.snapshot_gate ||
       !configuration.snapshot_gate->AuthorizeSnapshotRead(request)))
    return kIdentityMismatch;
  const Identity identity = gm_reward_db::DecodeIdentity(request.identity);
  MySQL* database = Database(identity.server_group);
  if (!database || !VerifyAuthority(database, identity))
    return kIdentityMismatch;
  if (request.operation == kDiscoverJob) {
    DiscoveryFacts facts;
    const Result result =
        DiscoverJob(database, identity, configuration, facts, DigestOf(request.entitlement_key));
    if (result != kReady)
      return result;
    return EncodeDiscovery(facts, payload) ? kReady : kInvalid;
  }
  if (request.operation == kReadJob) {
    gm_web_job::Request job;
    const Result result = ReadAndAuthorizeJob(database,
                                              identity,
                                              DigestOf(request.job_key),
                                              DigestOf(request.payload_hash),
                                              configuration,
                                              job);
    if (result != kReady)
      return result;
    return gm_web_job::EncodeRequest(job, payload) ? kReady : kInvalid;
  }
  if (request.operation == kReadOwnerState) {
    gm_web_job::Request job;
    const Result authorized = ReadAndAuthorizeJob(database,
                                                  identity,
                                                  DigestOf(request.job_key),
                                                  DigestOf(request.entitlement_key),
                                                  configuration,
                                                  job);
    if (authorized != kReady)
      return authorized;
    OwnerStateFacts facts;
    const Result result = ReadOwnerState(database, identity, facts);
    if (result != kReady)
      return result;
    return EncodeOwnerState(facts, payload) ? kReady : kInvalid;
  }
  if (request.operation == kReadEntitlementState) {
    Digest job_hash;
    std::string period;
    if (!EntitlementSelector(request, job_hash, period))
      return kInvalid;
    gm_web_job::Request job;
    const Result authorized = ReadAndAuthorizeJob(
        database, identity, DigestOf(request.job_key), job_hash, configuration, job);
    if (authorized != kReady)
      return authorized;
    EntitlementFacts facts;
    const Result result = ReadEntitlementState(database,
                                               identity,
                                               request.domain,
                                               period,
                                               DigestOf(request.entitlement_key),
                                               facts,
                                               request.chunk[33],
                                               request.chunk[32]);
    if (result != kReady)
      return result;
    return EncodeEntitlementState(facts, payload) ? kReady : kInvalid;
  }
  gm_reward_db::MySQLRewardStore store(identity.server_group, configuration.reward_integration);
  if (request.operation == kReadAcceptedIntent) {
    Intent intent;
    Digest hash;
    const Result result = store.Load(identity, DigestOf(request.entitlement_key), intent, hash);
    if (result != kReady && result != kCompleted)
      return result;
    if (hash != DigestOf(request.payload_hash) ||
        (Nonzero(request.job_key, 32) && intent.job_key != DigestOf(request.job_key)))
      return kConflict;
    // The original accepted identity and bytes remain immutable across login.
    return Encode(intent, payload) ? kReady : kInvalid;
  }
  std::vector<Cell> cells;
  const Result result = store.ReadDomain(identity, request.domain, cells);
  if (result != kReady)
    return result;
  return EncodeCells(cells, payload) ? kReady : kInvalid;
}


}  // namespace

Configuration::Configuration() : explicit_authenticated_self_policy(false), registry_781_verified(false),
    immutable_request_schema_verified(false), reward_integration(), snapshot_gate(0) {}


SnapshotReadGate::~SnapshotReadGate() {}


OwnerFact::OwnerFact() : present(false), revision(0), pending(false) {}


OwnerStateFacts::OwnerStateFacts() : pending_character_no(0), foreign_account_pending(false) {}


bool OwnerStateFacts::CanPrepare() const {
  return owner.authenticated_uid && owner.member_id && owner.character_no && owner.server_group >= 0 &&
      owner.server_group < 18 && !account.pending && !character.pending && !foreign_account_pending &&
      character.revision != static_cast<uint64_t>(-1) && account.revision != static_cast<uint64_t>(-1);
}


EntitlementFacts::EntitlementFacts() : node_id(0), node_kind(1), scope(1), accepted_character_no(0), state(kEntitlementAbsent), completed_revision(0) {}


bool EntitlementFacts::RewardConfirmed() const {
  if (scope == 2u) return state == kEntitlementReleased && completed_revision != 0u;
  return (state == kEntitlementCompletedFenced || state == kEntitlementReleased) && completed_revision != 0u;
}


bool ValidMessage(const Message& message, int routed_user, bool reply) {
  using namespace gm_reward_owner;
  if (message.magic != kMagic || message.version != kVersion || !message.nonce ||
      message.identity.routing_user != routed_user ||
      !ValidIdentity(gm_reward_db::DecodeIdentity(message.identity)) ||
      message.operation < kReadJob || message.operation > kDiscoverJob ||
      (message.operation != kReadAcceptedIntent && message.operation != kDiscoverJob &&
       !Nonzero(message.job_key, 32)) ||
      message.chunk_offset % kChunkBytes ||
      (message.operation == kReadDomain
           ? message.domain < kWallet || message.domain > kAccountQuestState
       : message.operation == kReadEntitlementState ? !message.domain || message.domain >= 30000u
                                                    : message.domain != 0u) ||
      (message.operation == kReadAcceptedIntent || message.operation == kReadOwnerState ||
               message.operation == kReadEntitlementState
           ? !Nonzero(message.entitlement_key, 32)
       : message.operation == kDiscoverJob ? false
                                           : Nonzero(message.entitlement_key, 32)))
    return false;
  if (!reply) {
    if (message.operation == kDiscoverJob)
      return message.result == 0u && message.payload_size == 0u && message.chunk_offset == 0u &&
             message.chunk_size == 0u && !Nonzero(message.job_key, 32) &&
             !Nonzero(message.payload_hash, 32) && !Nonzero(message.chunk, kChunkBytes);
    gm_web_job::Digest job_hash;
    std::string period;
    const bool selector = message.operation == kReadEntitlementState
                              ? EntitlementSelector(message, job_hash, period)
                              : message.chunk_size == 0u && !Nonzero(message.chunk, kChunkBytes);
    return message.result == 0u && message.payload_size == 0u && selector &&
           message.chunk_offset < gm_reward_db::kMaximumPlanBytes &&
           ((message.operation == kReadDomain || message.operation == kReadOwnerState ||
             message.operation == kReadEntitlementState) &&
                    message.chunk_offset == 0u
                ? !Nonzero(message.payload_hash, 32)
                : Nonzero(message.payload_hash, 32));
  }
  if (message.result < kReady + 1u || message.result > kReleased + 1u)
    return false;
  if (message.result != kReady + 1u)
    return message.payload_size == 0u && message.chunk_size == 0u &&
           !Nonzero(message.chunk, kChunkBytes);
  if ((message.operation != kDiscoverJob && !Nonzero(message.job_key, 32)) ||
      !message.payload_size || message.payload_size > gm_reward_db::kMaximumPlanBytes ||
      message.chunk_offset >= message.payload_size || !Nonzero(message.payload_hash, 32))
    return false;
  const uint32_t remaining = message.payload_size - message.chunk_offset;
  const uint32_t count = remaining < kChunkBytes ? remaining : kChunkBytes;
  return message.chunk_size == count && !Nonzero(message.chunk + count, kChunkBytes - count);
}


bool Configure(const Configuration& input) {
  if (configured || !input.explicit_authenticated_self_policy || !input.registry_781_verified ||
      !input.immutable_request_schema_verified || !input.snapshot_gate || !Nonzero(input.pvf_hash.bytes, 32) ||
      !Nonzero(input.rule_hash.bytes, 32)) return false;
  configuration = input;
  configured = true;
  return true;
}


bool Queue(const Message& message) {
  return !((message.operation == kReadDomain || message.operation == kReadOwnerState || message.operation == kReadEntitlementState) && message.chunk_offset == 0u) &&
      ValidMessage(message, message.identity.routing_user, false) &&
      Send(message, MsgQueueMgr::FEATURE_DB_Q);
}


bool ValidateSnapshotFenceEnvelope(const uint8_t* bytes, uint32_t size) {
  if (!bytes || size != sizeof(Message) + 8u) return false;
  int signal = 0, user = 0;
  Message message;
  std::memcpy(&signal, bytes, 4u);
  std::memcpy(&user, bytes + 4u, 4u);
  std::memcpy(&message, bytes + 8u, sizeof(message));
  return signal == kSignal && (message.operation == kReadDomain || message.operation == kReadOwnerState || message.operation == kReadEntitlementState) && message.chunk_offset == 0u &&
      ValidMessage(message, user, false);
}


bool QueueSnapshotAfterLegacy(const Message& message) {
  return (message.operation == kReadDomain || message.operation == kReadOwnerState || message.operation == kReadEntitlementState) && message.chunk_offset == 0u &&
      ValidMessage(message, message.identity.routing_user, false) &&
      Send(message, MsgQueueMgr::FEATURE_DB_Q, true);
}


bool RecordSnapshotFenceDrained(const uint8_t* bytes, uint32_t size) {
  if (!configured || !configuration.snapshot_gate || !ValidateSnapshotFenceEnvelope(bytes, size)) return false;
  Message message;
  std::memcpy(&message, bytes + 8u, sizeof(message));
  return configuration.snapshot_gate->RecordLegacyDrained(message);
}


bool EncodeCells(const std::vector<gm_reward_owner::Cell>& cells, gm_web_job::Bytes& output) {
  using namespace gm_reward_owner;
  output.clear();
  if (cells.empty() || cells.size() > 64u) return false;
  Number(output, cells.size(), 4);
  for (size_t index = 0; index < cells.size(); ++index) {
    const Cell& cell = cells[index];
    if (cell.kind < kUnsigned || cell.kind > kNull || cell.binary.size() > 65536u ||
        (cell.kind == kBinary ? cell.number != 0u : !cell.binary.empty()) ||
        (cell.kind == kNull && cell.number != 0u)) return false;
    Number(output, cell.kind, 1);
    Number(output, cell.number, 8);
    Number(output, cell.binary.size(), 4);
    output.insert(output.end(), cell.binary.begin(), cell.binary.end());
    if (output.size() > gm_reward_db::kMaximumPlanBytes) return false;
  }
  return true;
}


bool DecodeCells(const gm_web_job::Bytes& bytes, std::vector<gm_reward_owner::Cell>& output) {
  using namespace gm_reward_owner;
  if (bytes.empty() || bytes.size() > gm_reward_db::kMaximumPlanBytes) return false;
  size_t offset = 0;
  uint64_t count = 0;
  if (!Take(bytes, offset, 4, count) || !count || count > 64u) return false;
  std::vector<Cell> cells;
  for (size_t index = 0; index < count; ++index) {
    uint64_t kind = 0, number = 0, size = 0;
    if (!Take(bytes, offset, 1, kind) || !Take(bytes, offset, 8, number) ||
        !Take(bytes, offset, 4, size) || size > 65536u || size > bytes.size() - offset) return false;
    Cell cell;
    cell.kind = static_cast<uint8_t>(kind);
    cell.number = number;
    cell.binary.assign(bytes.begin() + offset, bytes.begin() + offset + size);
    offset += size;
    cells.push_back(cell);
  }
  Bytes canonical;
  if (offset != bytes.size() || !EncodeCells(cells, canonical) || canonical != bytes) return false;
  output = cells;
  return true;
}


bool EncodeOwnerState(const OwnerStateFacts& facts, gm_web_job::Bytes& output) {
  if (!facts.owner.authenticated_uid || !facts.owner.member_id || !facts.owner.character_no ||
      facts.owner.server_group < 0 || facts.owner.server_group >= 18) return false;
  output.clear();
  Number(output, 0x31534f47u, 4);
  Number(output, 1, 2);
  Number(output, facts.owner.authenticated_uid, 8);
  Number(output, facts.owner.member_id, 4);
  Number(output, facts.owner.character_no, 4);
  Number(output, static_cast<uint32_t>(facts.owner.server_group), 4);
  Number(output, facts.pending_character_no, 4);
  Number(output, facts.foreign_account_pending ? 1u : 0u, 1);
  const OwnerFact* rows[] = {&facts.account, &facts.character};
  for (unsigned index = 0; index < 2; ++index) {
    const OwnerFact& row = *rows[index];
    if ((!row.present && (row.revision || row.pending)) ||
        row.pending != Nonzero(row.pending_key.bytes, 32)) return false;
    Number(output, index + 1u, 1);
    Number(output, row.present ? 1u : 0u, 1);
    Number(output, row.pending ? 1u : 0u, 1);
    Number(output, row.revision, 8);
    output.insert(output.end(), row.pending_key.bytes, row.pending_key.bytes + 32);
  }
  if (facts.account.pending) {
    if (!facts.pending_character_no || facts.foreign_account_pending !=
        (facts.pending_character_no != facts.owner.character_no)) return false;
    if (facts.foreign_account_pending ? facts.character.pending :
        (!facts.character.pending || facts.character.pending_key != facts.account.pending_key)) return false;
  } else if (facts.pending_character_no || facts.foreign_account_pending || facts.character.pending) return false;
  return true;
}


bool DecodeOwnerState(const gm_web_job::Bytes& bytes, OwnerStateFacts& output) {
  size_t offset = 0;
  uint64_t magic = 0, version = 0, value = 0;
  OwnerStateFacts facts;
  if (!Take(bytes, offset, 4, magic) || magic != 0x31534f47u || !Take(bytes, offset, 2, version) || version != 1u ||
      !Take(bytes, offset, 8, facts.owner.authenticated_uid) || !Take(bytes, offset, 4, value)) return false;
  facts.owner.member_id = static_cast<uint32_t>(value);
  if (!Take(bytes, offset, 4, value)) return false;
  facts.owner.character_no = static_cast<uint32_t>(value);
  if (!Take(bytes, offset, 4, value)) return false;
  facts.owner.server_group = static_cast<int32_t>(value);
  if (!Take(bytes, offset, 4, value)) return false;
  facts.pending_character_no = static_cast<uint32_t>(value);
  if (!Take(bytes, offset, 1, value) || value > 1u) return false;
  facts.foreign_account_pending = value != 0u;
  OwnerFact* rows[] = {&facts.account, &facts.character};
  for (unsigned index = 0; index < 2; ++index) {
    OwnerFact& row = *rows[index];
    if (!Take(bytes, offset, 1, value) || value != index + 1u ||
        !Take(bytes, offset, 1, value) || value > 1u) return false;
    row.present = value != 0u;
    if (!Take(bytes, offset, 1, value) || value > 1u || !Take(bytes, offset, 8, row.revision) ||
        sizeof(row.pending_key.bytes) > bytes.size() - offset) return false;
    row.pending = value != 0u;
    std::memcpy(row.pending_key.bytes, &bytes[offset], 32);
    offset += 32;
  }
  gm_web_job::Bytes canonical;
  if (offset != bytes.size() || !EncodeOwnerState(facts, canonical) || canonical != bytes) return false;
  output = facts;
  return true;
}


gm_web_job::Result ReadOwnerState(MySQL* database, const gm_web_job::Identity& identity, OwnerStateFacts& output) {
  using namespace gm_reward_owner;
  if (!VerifyAuthority(database, identity)) return kIdentityMismatch;
  if (!OwnerSchemaReady(database)) return kUnsupported;
  if (!database->set_query("SELECT server_group,owner_kind,owner_id,revision,pending_key FROM cn12_gm_reward_owner "
      "WHERE server_group=%d AND ((owner_kind=1 AND owner_id=%u) OR (owner_kind=2 AND owner_id=%u)) "
      "ORDER BY owner_kind LIMIT 3", identity.server_group, identity.member_id, identity.character_no) ||
      !database->exec_redacted() || !Columns(database, 5)) return kRetry;
  const int count = database->get_n_rows();
  if (count < 0 || count > 2) return kInvalid;
  OwnerStateFacts facts;
  facts.owner = identity;
  for (int index = 0; index < count; ++index) {
    int group = -1;
    unsigned int kind = 0, owner = 0;
    unsigned long long revision = 0;
    if (!database->fetch() || !database->get_int(0, group) || !database->get_uint(1, kind) ||
        !database->get_uint(2, owner) || !database->get_ulonglong(3, revision) ||
        group != identity.server_group || (kind != 1u && kind != 2u) ||
        owner != (kind == 1u ? identity.member_id : identity.character_no)) return kIdentityMismatch;
    OwnerFact& row = kind == 1u ? facts.account : facts.character;
    if (row.present) return kInvalid;
    row.present = true;
    row.revision = revision;
    row.pending = database->is_valid_data(4);
    if (row.pending && (database->get_binary_length(4) != 32 ||
        !database->get_binary(4, row.pending_key.bytes, 32) || !Nonzero(row.pending_key.bytes, 32))) return kInvalid;
  }
  if (facts.account.pending) {
    if (!Sql(database, "SELECT authenticated_uid,m_id,charac_no,server_group FROM cn12_gm_reward_step WHERE "
        "entitlement_key=" + Literal(facts.account.pending_key) + " LIMIT 2") || !Columns(database, 4) ||
        database->get_n_rows() != 1 || !database->fetch()) return kRetry;
    unsigned long long uid = 0;
    unsigned int member = 0, character = 0;
    int group = -1;
    if (!database->get_ulonglong(0, uid) || !database->get_uint(1, member) || !database->get_uint(2, character) ||
        !database->get_int(3, group) || uid != identity.authenticated_uid || member != identity.member_id ||
        group != identity.server_group || !character) return kIdentityMismatch;
    facts.pending_character_no = character;
    facts.foreign_account_pending = character != identity.character_no;
  }
  Bytes canonical;
  if (!EncodeOwnerState(facts, canonical)) return kConflict;
  output = facts;
  return kReady;
}


bool EncodeEntitlementState(const EntitlementFacts& facts, gm_web_job::Bytes& output) {
  if (!facts.owner.authenticated_uid || !facts.owner.member_id || !facts.owner.character_no ||
      facts.owner.server_group < 0 || facts.owner.server_group >= 18 || !facts.node_id || facts.node_id >= 30000u ||
      (facts.scope != 1u && facts.scope != 2u) || (facts.scope == 2u && facts.node_kind != 1u) ||
      (facts.node_kind != 1u && facts.node_kind != 2u) || facts.period.size() > 128u ||
      facts.state > kEntitlementReleased || !Nonzero(facts.entitlement_key.bytes, 32)) return false;
  const bool found = facts.state != kEntitlementAbsent;
  if ((facts.scope == 1u && facts.accepted_character_no) ||
      (facts.scope == 2u && found != (facts.accepted_character_no != 0u))) return false;
  if (found != Nonzero(facts.payload_hash.bytes, 32) || found != Nonzero(facts.accepted_job_key.bytes, 32) ||
      (facts.state >= kEntitlementCompletedFenced ? !facts.completed_revision : facts.completed_revision != 0u)) return false;
  output.clear();
  Number(output, 0x31534547u, 4); Number(output, facts.scope == 2u ? 3u : facts.node_kind == 1u ? 1u : 2u, 2);
  Number(output, facts.owner.authenticated_uid, 8); Number(output, facts.owner.member_id, 4);
  Number(output, facts.owner.character_no, 4); Number(output, static_cast<uint32_t>(facts.owner.server_group), 4);
  Number(output, facts.node_id, 2);
  if (facts.scope == 2u) {
    Number(output, facts.scope, 1); Number(output, facts.node_kind, 1);
    Number(output, facts.accepted_character_no, 4);
  } else if (facts.node_kind == 2u) Number(output, facts.node_kind, 1);
  Number(output, facts.period.size(), 2);
  output.insert(output.end(), facts.period.begin(), facts.period.end()); Number(output, facts.state, 1);
  output.insert(output.end(), facts.entitlement_key.bytes, facts.entitlement_key.bytes + 32);
  output.insert(output.end(), facts.payload_hash.bytes, facts.payload_hash.bytes + 32);
  output.insert(output.end(), facts.accepted_job_key.bytes, facts.accepted_job_key.bytes + 32);
  Number(output, facts.completed_revision, 8);
  return true;
}


bool DecodeEntitlementState(const gm_web_job::Bytes& bytes, EntitlementFacts& output) {
  size_t offset = 0;
  uint64_t value = 0, version = 0;
  EntitlementFacts facts;
  if (!Take(bytes, offset, 4, value) || value != 0x31534547u || !Take(bytes, offset, 2, version) || (version != 1u && version != 2u && version != 3u) ||
      !Take(bytes, offset, 8, facts.owner.authenticated_uid) || !Take(bytes, offset, 4, value)) return false;
  facts.owner.member_id = static_cast<uint32_t>(value);
  if (!Take(bytes, offset, 4, value)) return false; facts.owner.character_no = static_cast<uint32_t>(value);
  if (!Take(bytes, offset, 4, value)) return false; facts.owner.server_group = static_cast<int32_t>(value);
  if (!Take(bytes, offset, 2, value)) return false; facts.node_id = static_cast<uint16_t>(value);
  if (version == 3u) {
    if (!Take(bytes, offset, 1, value) || value != 2u) return false; facts.scope = 2;
    if (!Take(bytes, offset, 1, value) || value != 1u) return false; facts.node_kind = 1;
    if (!Take(bytes, offset, 4, value)) return false; facts.accepted_character_no = static_cast<uint32_t>(value);
  } else if (version == 2u) {
    if (!Take(bytes, offset, 1, value) || value != 2u) return false;
    facts.node_kind = 2;
  }
  if (!Take(bytes, offset, 2, value) || value > 128u || value > bytes.size() - offset) return false;
  facts.period.assign(reinterpret_cast<const char*>(bytes.data() + offset), value); offset += value;
  if (!Take(bytes, offset, 1, value) || value > kEntitlementReleased || 96u > bytes.size() - offset) return false;
  facts.state = static_cast<uint8_t>(value);
  std::memcpy(facts.entitlement_key.bytes, &bytes[offset], 32); offset += 32;
  std::memcpy(facts.payload_hash.bytes, &bytes[offset], 32); offset += 32;
  std::memcpy(facts.accepted_job_key.bytes, &bytes[offset], 32); offset += 32;
  if (!Take(bytes, offset, 8, facts.completed_revision)) return false;
  gm_web_job::Bytes canonical;
  if (offset != bytes.size() || !EncodeEntitlementState(facts, canonical) || canonical != bytes) return false;
  output = facts;
  return true;
}


gm_web_job::Result ReadEntitlementState(MySQL* database, const gm_web_job::Identity& identity,
    uint16_t node, const std::string& period, const gm_web_job::Digest& key, EntitlementFacts& output, uint8_t node_kind, uint8_t scope) {
  using namespace gm_reward_owner;
  Digest expected_key;
  if (!VerifyAuthority(database, identity) || (scope != 1u && scope != 2u) || (scope == 2u && node_kind != 1u) ||
      (node_kind != 1u && node_kind != 2u) || !EntitlementKey(identity, scope, node_kind, node, period, expected_key) || expected_key != key)
    return kIdentityMismatch;
  if (!EntitlementSchemaReady(database)) return kUnsupported;
  if (!Sql(database, "SELECT payload_hash,payload_size,status,released,expected_revision,authenticated_uid,m_id,charac_no,server_group "
      "FROM cn12_gm_reward_step WHERE entitlement_key=" + Literal(key) + " LIMIT 2") || !Columns(database, 9)) return kRetry;
  EntitlementFacts facts;
  facts.owner = identity; facts.node_id = node; facts.node_kind = node_kind; facts.scope = scope; facts.period = period; facts.entitlement_key = key;
  const int rows = database->get_n_rows();
  if (rows == 0) { output = facts; return kReady; }
  if (rows != 1 || !database->fetch()) return kInvalid;
  unsigned long long size = 0, expected_revision = 0, uid = 0;
  unsigned int status = 0, released = 0, member = 0, character = 0;
  int group = -1;
  if (database->get_binary_length(0) != 32 || !database->get_binary(0, facts.payload_hash.bytes, 32) ||
      !database->get_ulonglong(1, size) || !size || size > gm_reward_db::kMaximumPlanBytes ||
      !database->get_uint(2, status) || status > 1u || !database->get_uint(3, released) || released > 1u ||
      (released && !status) || !database->get_ulonglong(4, expected_revision) || expected_revision == static_cast<uint64_t>(-1) ||
      !database->get_ulonglong(5, uid) || !database->get_uint(6, member) || !database->get_uint(7, character) ||
      !database->get_int(8, group) || uid != identity.authenticated_uid || member != identity.member_id ||
      !character || (scope == 1u && character != identity.character_no) || group != identity.server_group) return kIdentityMismatch;
  if (scope == 2u) facts.accepted_character_no = character;
  if (!Sql(database, "SELECT ordinal,payload FROM cn12_gm_reward_chunk WHERE entitlement_key=" + Literal(key) +
      " ORDER BY ordinal LIMIT 129") || !Columns(database, 2) ||
      database->get_n_rows() != static_cast<int>((size + 8191u) / 8192u)) return kInvalid;
  Bytes bytes;
  for (uint32_t index = 0; bytes.size() < size; ++index) {
    unsigned int ordinal = 0;
    const uint32_t remaining = static_cast<uint32_t>(size - bytes.size());
    const uint32_t count = remaining < 8192u ? remaining : 8192u;
    if (!database->fetch() || !database->get_uint(0, ordinal) || ordinal != index ||
        database->get_binary_length(1) != static_cast<int>(count)) return kInvalid;
    Bytes chunk(count);
    if (!database->get_binary(1, &chunk[0], count)) return kInvalid;
    bytes.insert(bytes.end(), chunk.begin(), chunk.end());
  }
  Digest actual;
  Intent intent;
  if (!Hash(bytes, actual) || actual != facts.payload_hash || !Decode(bytes, intent) || Validate(intent) != kReady ||
      (scope == 1u ? !SameOwner(identity, intent.accepted_identity) :
       intent.accepted_identity.authenticated_uid != identity.authenticated_uid ||
       intent.accepted_identity.member_id != identity.member_id || intent.accepted_identity.server_group != identity.server_group ||
       intent.accepted_identity.character_no != character) ||
      intent.entitlement_key != key || intent.scope != scope || intent.node_kind != node_kind ||
      intent.node_id != node || intent.period != period || intent.expected_owner_revision != expected_revision) return kInvalid;
  // Another character may observe only an already RELEASED permanent
  // account entitlement. Its prepared/fenced wallet belongs to the original
  // character and must never enter this character's recovery pipeline.
  if (scope == 2u && character != identity.character_no && (!status || !released)) return kConflict;
  facts.accepted_job_key = intent.job_key;
  facts.state = kEntitlementPrepared;
  if (status) {
    const size_t required = intent.domains.size() + intent.mails.size() + intent.effects.size();
    if (!Sql(database, "SELECT receipt_kind,ordinal,payload_hash FROM cn12_gm_reward_receipt WHERE entitlement_key=" +
        Literal(key) + " ORDER BY receipt_kind,ordinal LIMIT 4616") || !Columns(database, 3) ||
        database->get_n_rows() != static_cast<int>(required)) return kInvalid;
    const size_t counts[] = {intent.domains.size(), intent.mails.size(), intent.effects.size()};
    for (unsigned kind = 1; kind <= 3; ++kind) {
      for (uint32_t ordinal = 0; ordinal < counts[kind - 1u]; ++ordinal) {
        unsigned int stored_kind = 0, stored_ordinal = 0;
        Digest receipt_hash;
        if (!database->fetch() || !database->get_uint(0, stored_kind) || !database->get_uint(1, stored_ordinal) ||
            stored_kind != kind || stored_ordinal != ordinal || database->get_binary_length(2) != 32 ||
            !database->get_binary(2, receipt_hash.bytes, 32) || receipt_hash != actual) return kInvalid;
      }
    }
    facts.state = released ? kEntitlementReleased : kEntitlementCompletedFenced;
    facts.completed_revision = expected_revision + 1u;
  }
  Bytes canonical;
  if (!EncodeEntitlementState(facts, canonical)) return kInvalid;
  output = facts;
  return kReady;
}


bool VerifyAuthority(MySQL* database, const gm_web_job::Identity& identity) {
  if (!gm_reward_owner::ValidIdentity(identity) || !database) return false;
  unsigned long long uid = 0;
  unsigned int member = 0, character = 0;
  return database->set_query("SELECT a.UID,m.m_id,c.charac_no FROM d_taiwan.accounts a "
      "JOIN d_taiwan.member_info m ON BINARY m.user_id=BINARY CAST(a.UID AS CHAR) AND m.hangame_flag=0 "
      "JOIN charac_info c ON c.m_id=m.m_id WHERE a.UID=%llu AND c.charac_no=%u "
      "AND c.delete_flag=0 AND c.cn12_creation_ready=1 LIMIT 2",
      static_cast<unsigned long long>(identity.authenticated_uid), identity.character_no) &&
      database->exec_redacted() && Columns(database, 3) && database->get_n_rows() == 1 && database->fetch() &&
      database->get_ulonglong(0, uid) && database->get_uint(1, member) && database->get_uint(2, character) &&
      uid == identity.authenticated_uid && member == identity.member_id && character == identity.character_no;
}


bool RequestSchemaReady(MySQL* database) {
  return SchemaReady(database);
}


gm_web_job::Result ReadAndAuthorizeJob(MySQL* database, const gm_web_job::Identity& identity,
    const gm_web_job::Digest& key, const gm_web_job::Digest& expected_hash,
    const Configuration& input, gm_web_job::Request& output) {
  using namespace gm_reward_owner;
  if (!input.explicit_authenticated_self_policy || !input.registry_781_verified ||
      !input.immutable_request_schema_verified) return kUnsupported;
  if (!VerifyAuthority(database, identity)) return kIdentityMismatch;
  if (!SchemaReady(database)) return kUnsupported;
  if (!Sql(database, "SELECT job_key,request_hash,request_blob,authenticated_uid,charac_no,server_group,"
      "pvf_hash,rule_hash,encoding_version FROM cn12_gm_web_job_request WHERE job_key=" + Literal(key) + " LIMIT 2") ||
      !Columns(database, 9) || database->get_n_rows() != 1 || !database->fetch()) return kInvalid;
  Digest stored_key, hash, pvf, rule;
  unsigned long long uid = 0;
  unsigned int character = 0, version = 0;
  int group = -1;
  const int size = database->get_binary_length(2);
  Bytes bytes(size > 0 && size <= gm_web_job::kMaximumRequestBytes ? size : 0);
  if (bytes.empty() || database->get_binary_length(0) != 32 || database->get_binary_length(1) != 32 ||
      database->get_binary_length(6) != 32 || database->get_binary_length(7) != 32 ||
      !database->get_binary(0, stored_key.bytes, 32) || !database->get_binary(1, hash.bytes, 32) ||
      !database->get_binary(2, &bytes[0], size) || !database->get_ulonglong(3, uid) ||
      !database->get_uint(4, character) || !database->get_int(5, group) ||
      !database->get_binary(6, pvf.bytes, 32) || !database->get_binary(7, rule.bytes, 32) ||
      !database->get_uint(8, version)) return kInvalid;
  gm_web_job::Request request;
  Digest actual;
  if (stored_key != key || hash != expected_hash || !Hash(bytes, actual) || actual != hash ||
      !gm_web_job::DecodeRequest(bytes, request) || request.job_key != key ||
      request.authenticated_uid != uid || request.character_no != character || request.server_group != group ||
      request.pvf_hash != pvf || request.rule_hash != rule || request.version != version ||
      !gm_web_job::SameRequestedOwner(request, identity)) return kIdentityMismatch;
  if (pvf != input.pvf_hash || rule != input.rule_hash) return kConflict;
  output = request;
  return kReady;
}


DB_GmWebJobReader::DB_GmWebJobReader() : DBDispatcher() {}


DB_GmWebJobReader::~DB_GmWebJobReader() {}


bool DB_GmWebJobReader::dispatch(int signal, int user_idx, Stream* stream) {
  Message request;
  if (signal != kSignal || !stream || stream->length() != sizeof(request) ||
      stream->get_binary(&request, sizeof(request)) != 1 || stream->length() != 0 ||
      !ValidMessage(request, user_idx, false)) return false;
  Message reply = request;
  gm_web_job::Bytes payload;
  gm_web_job::Result result = configured ? ReadPayload(request, payload) : gm_reward_owner::kUnsupported;
  if (result == gm_reward_owner::kReady) {
    gm_web_job::Digest hash;
    if (payload.empty() || payload.size() > gm_reward_db::kMaximumPlanBytes ||
        request.chunk_offset >= payload.size() || !gm_reward_owner::Hash(payload, hash)) result = gm_reward_owner::kInvalid;
    else if ((request.operation == kReadDomain || request.operation == kReadOwnerState || request.operation == kReadEntitlementState) && request.chunk_offset != 0u &&
        hash != DigestOf(request.payload_hash)) result = gm_reward_owner::kConflict;
    else if ((request.operation == kReadDomain || request.operation == kReadOwnerState || request.operation == kReadEntitlementState) &&
        (!configuration.snapshot_gate || !configuration.snapshot_gate->BindSnapshotHash(request, hash, payload.size())))
      result = gm_reward_owner::kIdentityMismatch;
    else {
      reply.payload_size = static_cast<uint32_t>(payload.size());
      std::memset(reply.chunk, 0, sizeof(reply.chunk));
      std::memcpy(reply.payload_hash, hash.bytes, 32);
      if (request.operation == kReadAcceptedIntent) {
        gm_reward_owner::Intent accepted;
        if (!gm_reward_owner::Decode(payload, accepted)) result = gm_reward_owner::kInvalid;
        else std::memcpy(reply.job_key, accepted.job_key.bytes, 32);
      }
      if (request.operation == kDiscoverJob) {
        DiscoveryFacts found;
        if (!DecodeDiscovery(payload, found)) result = gm_reward_owner::kInvalid;
        else std::memcpy(reply.job_key, found.job_key.bytes, 32);
      }
      const uint32_t remaining = reply.payload_size - request.chunk_offset;
      reply.chunk_size = static_cast<uint16_t>(remaining < kChunkBytes ? remaining : kChunkBytes);
      std::memcpy(reply.chunk, &payload[request.chunk_offset], reply.chunk_size);
    }
  }
  if (result != gm_reward_owner::kReady) {
    // Recovery's initial job key can be unknown. An error echoes it exactly.
    reply.payload_size = 0;
    reply.chunk_size = 0;
    std::memset(reply.chunk, 0, sizeof(reply.chunk));
  }
  reply.result = static_cast<uint8_t>(result + 1u);
  return ValidMessage(reply, user_idx, true) && Send(reply, MsgQueueMgr::DISPATCH_Q);
}


}  // namespace gm_web_job_db
