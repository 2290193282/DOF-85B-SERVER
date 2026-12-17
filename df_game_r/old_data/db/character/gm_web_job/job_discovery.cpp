#include "old_data/db/character/gm_web_job/job_discovery.h"
#include "old_data/db/core/mysql.h"

#include <cstring>
#include <cstdio>
#include <string>

namespace gm_web_job_db {
namespace {

bool Nonzero(const gm_web_job::Digest& hash) {
  for (unsigned index = 0; index < 32; ++index) if (hash.bytes[index]) return true;
  return false;
}


bool Columns(MySQL* database, int count) {
  return database && database->is_valid_col(count - 1) && !database->is_valid_col(count);
}


bool Sql(MySQL* database, const char* sql) {
  return database && database->set_query("%s", sql) && database->exec_redacted();
}


bool AuditReady(MySQL* database) {
  unsigned long long count = 0;
  char key[128] = {};
  return Sql(database, "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() AND "
      "table_name='cn12_gm_web_job_audit' AND engine='InnoDB'") && Columns(database, 1) &&
      database->get_n_rows() == 1 && database->fetch() && database->get_ulonglong(0, count) && count == 1u &&
      Sql(database, "SELECT COUNT(*) FROM information_schema.columns WHERE table_schema=DATABASE() AND "
      "table_name='cn12_gm_web_job_audit' AND is_nullable='NO' AND ((column_name IN ('job_key','audit_key','request_hash') "
      "AND data_type='binary' AND character_maximum_length=32) OR (column_name='event_kind' AND data_type='smallint' "
      "AND LOCATE('unsigned',column_type)>0) OR (column_name='authenticated_uid' AND data_type='bigint' "
      "AND LOCATE('unsigned',column_type)>0) OR (column_name IN ('m_id','charac_no') AND data_type='int' "
      "AND LOCATE('unsigned',column_type)>0) OR (column_name='server_group' AND data_type='int' "
      "AND LOCATE('unsigned',column_type)=0))") && Columns(database, 1) && database->get_n_rows() == 1 &&
      database->fetch() && database->get_ulonglong(0, count) && count == 8u &&
      Sql(database, "SELECT GROUP_CONCAT(column_name ORDER BY seq_in_index SEPARATOR ',') FROM information_schema.statistics "
      "WHERE table_schema=DATABASE() AND table_name='cn12_gm_web_job_audit' AND index_name='PRIMARY' AND non_unique=0 "
      "AND sub_part IS NULL GROUP BY index_name") && Columns(database, 1) && database->get_n_rows() == 1 &&
      database->fetch() && database->get_str(0, key, sizeof(key)) && std::strcmp(key, "job_key,audit_key") == 0;
}


void Number(gm_web_job::Bytes& bytes, uint64_t value, unsigned count) {
  for (unsigned index = 0; index < count; ++index) bytes.push_back(static_cast<uint8_t>(value >> (index * 8u)));
}


uint64_t Value(const gm_web_job::Bytes& bytes, size_t offset, unsigned count) {
  uint64_t result = 0;
  for (unsigned index = 0; index < count; ++index) result |= static_cast<uint64_t>(bytes[offset + index]) << (index * 8u);
  return result;
}

}  // namespace

DiscoveryFacts::DiscoveryFacts() : found(false) {}


gm_web_job::Result DiscoverJob(MySQL* database,
                               const gm_web_job::Identity& identity,
                               const Configuration& configuration,
                               DiscoveryFacts& output,
                               const gm_web_job::Digest& after) {
  using namespace gm_reward_owner;
  if (!configuration.explicit_authenticated_self_policy || !configuration.registry_781_verified ||
      !configuration.immutable_request_schema_verified)
    return kUnsupported;
  if (!VerifyAuthority(database, identity))
    return kIdentityMismatch;
  if (!RequestSchemaReady(database) || !AuditReady(database))
    return kUnsupported;
  char pvf[65] = {}, rule[65] = {}, cursor[65] = {}, cursor_time[20] = {};
  for (unsigned index = 0; index < 32; ++index) {
    std::snprintf(pvf + index * 2u, 3, "%02x", configuration.pvf_hash.bytes[index]);
    std::snprintf(rule + index * 2u, 3, "%02x", configuration.rule_hash.bytes[index]);
    std::snprintf(cursor + index * 2u, 3, "%02x", after.bytes[index]);
  }
  if (Nonzero(after)) {
    if (!database->set_query(
            "SELECT DATE_FORMAT(created_at,'%%Y-%%m-%%d %%H:%%i:%%s') "
            "FROM cn12_gm_web_job_request WHERE job_key=UNHEX('%s') AND authenticated_uid=%llu "
            "AND charac_no=%u AND server_group=%d LIMIT 2",
            cursor,
            static_cast<unsigned long long>(identity.authenticated_uid),
            identity.character_no,
            identity.server_group) ||
        !database->exec_redacted() || !Columns(database, 1))
      return kRetry;
    if (database->get_n_rows() != 1)
      return kInvalid;
    if (!database->fetch() || database->get_binary_length(0) != 19 ||
        !database->get_str(0, cursor_time, sizeof(cursor_time)))
      return kInvalid;
    for (unsigned index = 0; index < 19; ++index) {
      const char expected = index == 4 || index == 7     ? '-'
                            : index == 10                ? ' '
                            : index == 13 || index == 16 ? ':'
                                                         : 0;
      if (expected ? cursor_time[index] != expected
                   : cursor_time[index] < '0' || cursor_time[index] > '9')
        return kInvalid;
    }
  }
  const std::string continuation =
      Nonzero(after) ? " AND (r.created_at>'" + std::string(cursor_time) + "' OR (r.created_at='" +
                           cursor_time + "' AND r.job_key>UNHEX('" + cursor + "')))"
                     : "";
  // Cross-UID rows and finished/rejected requests never become native ingress.
  // Gather only 16 immutable selectors before any nested schema/row query.
  if (!database->set_query(
          "SELECT r.job_key,r.request_hash FROM cn12_gm_web_job_request r "
          "WHERE r.authenticated_uid=%llu AND r.charac_no=%u AND r.server_group=%d "
          "AND r.pvf_hash=UNHEX('%s') AND r.rule_hash=UNHEX('%s') AND NOT EXISTS "
          "(SELECT 1 FROM cn12_gm_web_job_audit a WHERE a.job_key=r.job_key AND a.request_hash=r.request_hash "
          "AND a.authenticated_uid=r.authenticated_uid AND a.charac_no=r.charac_no AND a.server_group=r.server_group AND a.m_id=%u "
          "AND a.event_kind IN (100,101))%s ORDER BY r.created_at,r.job_key LIMIT 16",
          static_cast<unsigned long long>(identity.authenticated_uid),
          identity.character_no,
          identity.server_group,
          pvf,
          rule,
          identity.member_id,
          continuation.c_str()) ||
      !database->exec_redacted() || !Columns(database, 2) || database->get_n_rows() < 0 ||
      database->get_n_rows() > kDiscoveryCandidates)
    return kRetry;
  std::vector<std::pair<Digest, Digest>> candidates;
  const int rows = database->get_n_rows();
  for (int index = 0; index < rows; ++index) {
    Digest key, hash;
    if (!database->fetch() || database->get_binary_length(0) != 32 ||
        database->get_binary_length(1) != 32 || !database->get_binary(0, key.bytes, 32) ||
        !database->get_binary(1, hash.bytes, 32) || !Nonzero(key) || !Nonzero(hash))
      return kInvalid;
    candidates.push_back(std::make_pair(key, hash));
  }
  DiscoveryFacts facts;
  facts.owner = identity;
  for (size_t index = 0; index < candidates.size(); ++index) {
    gm_web_job::Request job;
    const Result authorized = ReadAndAuthorizeJob(
        database, identity, candidates[index].first, candidates[index].second, configuration, job);
    if (authorized == kRetry || authorized == kUnsupported)
      return authorized;
    // Invalid/stale rows are also surfaced as OWN selectors so the normal
    // reader can emit an audited rejection. No reward plan is accepted here.
    facts.found = true;
    facts.job_key = candidates[index].first;
    facts.request_hash = candidates[index].second;
    output = facts;
    return kReady;
  }
  output = facts;
  return kReady;
}


bool EncodeDiscovery(const DiscoveryFacts& facts, gm_web_job::Bytes& bytes) {
  if (!facts.owner.authenticated_uid || !facts.owner.member_id || !facts.owner.character_no ||
      facts.owner.server_group < 0 || facts.owner.server_group >= 18 || facts.found != Nonzero(facts.job_key) ||
      facts.found != Nonzero(facts.request_hash)) return false;
  bytes.clear();
  Number(bytes, 0x31445347u, 4); Number(bytes, 1, 2);
  Number(bytes, facts.owner.authenticated_uid, 8); Number(bytes, facts.owner.member_id, 4);
  Number(bytes, facts.owner.character_no, 4); Number(bytes, static_cast<uint32_t>(facts.owner.server_group), 4);
  Number(bytes, facts.found ? 1u : 0u, 1);
  bytes.insert(bytes.end(), facts.job_key.bytes, facts.job_key.bytes + 32);
  bytes.insert(bytes.end(), facts.request_hash.bytes, facts.request_hash.bytes + 32);
  return true;
}


bool DecodeDiscovery(const gm_web_job::Bytes& bytes, DiscoveryFacts& output) {
  if (bytes.size() != 91u || Value(bytes, 0, 4) != 0x31445347u || Value(bytes, 4, 2) != 1u || bytes[26] > 1u) return false;
  DiscoveryFacts facts;
  facts.owner.authenticated_uid = Value(bytes, 6, 8); facts.owner.member_id = Value(bytes, 14, 4);
  facts.owner.character_no = Value(bytes, 18, 4); facts.owner.server_group = static_cast<int32_t>(Value(bytes, 22, 4));
  facts.found = bytes[26] != 0u;
  std::memcpy(facts.job_key.bytes, &bytes[27], 32); std::memcpy(facts.request_hash.bytes, &bytes[59], 32);
  gm_web_job::Bytes canonical;
  if (!EncodeDiscovery(facts, canonical) || canonical != bytes) return false;
  output = facts;
  return true;
}


}  // namespace gm_web_job_db
