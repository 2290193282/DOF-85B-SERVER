#include "old_game/progression/quest/gm_reward_owner/normal_exp_effect.h"
#include "old_game/progression/quest/gm_reward_owner/normal_level_effect.h"
#include "old_data/db/core/mysql.h"

#ifndef GM_NORMAL_EXP_EFFECT_TEST
#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "infra/security/policy/hades_public_abi.h"
#include "old_game/player/core/cuser.h"
#else
extern MySQL* GmNormalExpEffectTestDatabase(int);
extern bool GmNormalExpEffectTestStorage(MySQL*, bool);
#endif

#include <climits>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <mutex>
#include <new>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32
#include "dnf/platform/windows_file_sync.hpp"
#endif

namespace gm_normal_exp_effect {
namespace {

const uint32_t kMagic = 0x31454e47u; // GNE1
const uint32_t kHadesConnectionOnly = 1u;
const uint32_t kNativeMemberStatistics = 2u;
const char kNativeTable[] = "`taiwan_login`.`member_play_info`";

struct Topology {
  std::string hostname;
  std::string datadir;
  std::string version;
  uint64_t port;
  uint64_t server_id;


  Topology() : port(0u), server_id(0u) {
  }


};

std::mutex topology_mutex;
Topology topology;


std::string Number(uint64_t value) {
  char bytes[32];
  std::snprintf(bytes, sizeof(bytes), "%llu", static_cast<unsigned long long>(value));
  return bytes;
}


std::string Hex(const uint8_t* bytes, size_t size) {
  const char digits[] = "0123456789abcdef";
  std::string value("X'");
  for (size_t i = 0u; i < size; ++i) {
    value += digits[bytes[i] >> 4u];
    value += digits[bytes[i] & 15u];
  }
  return value + "'";
}


bool Execute(MySQL* db, const std::string& sql) {
  return db && sql.size() < 24000u && db->set_query("%s", sql.c_str()) && db->exec_redacted();
}


bool Query(MySQL* db, const std::string& sql, int columns) {
  return Execute(db, sql) && db->is_valid_col(columns - 1) && !db->is_valid_col(columns);
}


bool ReadNumber(MySQL* db, int column, uint64_t& value) {
  unsigned long long actual = 0u;
  if (!db || !db->is_valid_data(column) || !db->get_ulonglong(column, actual))
    return false;
  value = actual;
  return true;
}


bool Text(MySQL* db, int column, size_t maximum, std::string& value) {
  if (!db || !db->is_valid_data(column))
    return false;
  const int size = db->get_binary_length(column);
  if (size < 1 || static_cast<size_t>(size) > maximum)
    return false;
  std::vector<char> bytes(size);
  if (!db->get_binary(column, &bytes[0], size))
    return false;
  value.assign(&bytes[0], size);
  return value.find('\0') == std::string::npos;
}


bool ReadHash(MySQL* db, int column, Digest& value) {
  return db && db->get_binary_length(column) == 32 && db->get_binary(column, value.bytes, 32);
}


bool SameEffect(const EffectIntent& a, const EffectIntent& b) {
  return a.kind == b.kind && a.business_key == b.business_key && a.payload_hash == b.payload_hash &&
         a.payload == b.payload && a.owner_projection_hash == b.owner_projection_hash &&
         a.owner_projection == b.owner_projection;
}


bool Contains(const Intent& intent, const EffectIntent& effect) {
  for (size_t i = 0u; i < intent.effects.size(); ++i)
    if (SameEffect(intent.effects[i], effect))
      return true;
  return false;
}


MySQL* Database(int group) {
#ifdef GM_NORMAL_EXP_EFFECT_TEST
  return GmNormalExpEffectTestDatabase(group);
#else
  if (!DBMgr::IsFeatureDBThreadContext() || !GlobalData::s_db_mgr || group < 0 || group >= 18)
    return 0;
  return GlobalData::s_db_mgr->GetDBHandle(static_cast<ENUM_DB_HANDLE_IDX>(2),
                                           static_cast<ENUM_SERVER_GROUP>(group));
#endif
}


bool TopologyRead(MySQL* db, Topology& output, std::string& schema) {
  Topology actual;
  if (!Query(db, "SELECT @@hostname,@@port,@@server_id,@@datadir,@@version,DATABASE()", 6) ||
      db->get_n_rows() != 1 || !db->fetch() || !Text(db, 0, 100u, actual.hostname) ||
      !ReadNumber(db, 1, actual.port) || !actual.port || actual.port > 65535u ||
      !ReadNumber(db, 2, actual.server_id) || !Text(db, 3, 1024u, actual.datadir) ||
      !Text(db, 4, 100u, actual.version) || !Text(db, 5, 29u, schema))
    return false;
  output = actual;
  return true;
}


bool SameTopology(const Topology& a, const Topology& b) {
  return a.port && a.port == b.port && a.server_id == b.server_id && a.hostname == b.hostname &&
         a.datadir == b.datadir && a.version == b.version;
}


bool VerifyTopology(MySQL* db) {
  Topology pinned;
  {
    std::lock_guard<std::mutex> lock(topology_mutex);
    pinned = topology;
  }
  Topology actual;
  std::string schema;
  return pinned.port && TopologyRead(db, actual, schema) && SameTopology(pinned, actual);
}


bool NativeSchema(MySQL* db, bool& myisam) {
  std::string engine;
  if (!Query(db,
             "SELECT ENGINE FROM information_schema.TABLES WHERE TABLE_SCHEMA='taiwan_login' "
             "AND TABLE_NAME='member_play_info' LIMIT 2",
             1) ||
      db->get_n_rows() != 1 || !db->fetch() || !Text(db, 0, 20u, engine) ||
      (engine != "MyISAM" && engine != "InnoDB"))
    return false;
  myisam = engine == "MyISAM";
  if (!Query(db,
             "SELECT COLUMN_NAME,COLUMN_TYPE,IS_NULLABLE FROM information_schema.COLUMNS "
             "WHERE TABLE_SCHEMA='taiwan_login' AND TABLE_NAME='member_play_info' "
             "AND COLUMN_NAME IN ('occ_date','m_id','exp') ORDER BY COLUMN_NAME",
             3) ||
      db->get_n_rows() != 3)
    return false;
  const char* names[] = {"exp", "m_id", "occ_date"};
  const char* types[] = {"int(10) unsigned", "int(11)", "date"};
  for (unsigned i = 0u; i < 3u; ++i) {
    std::string name, type, nullable;
    if (!db->fetch() || !Text(db, 0, 30u, name) || !Text(db, 1, 50u, type) ||
        !Text(db, 2, 3u, nullable) || name != names[i] || type != types[i] || nullable != "NO")
      return false;
  }
  if (!Query(db,
             "SELECT COLUMN_NAME,SEQ_IN_INDEX,NON_UNIQUE FROM information_schema.STATISTICS "
             "WHERE TABLE_SCHEMA='taiwan_login' AND TABLE_NAME='member_play_info' "
             "AND INDEX_NAME='PRIMARY' ORDER BY SEQ_IN_INDEX",
             3) ||
      db->get_n_rows() != 2)
    return false;
  const char* keys[] = {"occ_date", "m_id"};
  for (unsigned i = 0u; i < 2u; ++i) {
    std::string key;
    uint64_t ordinal = 0u, non_unique = 1u;
    if (!db->fetch() || !Text(db, 0, 30u, key) || key != keys[i] || !ReadNumber(db, 1, ordinal) ||
        ordinal != i + 1u || !ReadNumber(db, 2, non_unique) || non_unique)
      return false;
  }
  return true;
}


bool ReceiptSchema(MySQL* db) {
  std::string engine;
  if (!Query(db,
             "SELECT ENGINE FROM information_schema.TABLES WHERE TABLE_SCHEMA=DATABASE() "
             "AND TABLE_NAME='cn12_gm_normal_exp_receipt' LIMIT 2",
             1) ||
      db->get_n_rows() != 1 || !db->fetch() || !Text(db, 0, 20u, engine) || engine != "InnoDB")
    return false;
  uint64_t flush = 0u, autocommit = 0u;
  bool active = false;
  if (!db->QueryTransactionState(active) || active ||
      !Query(db, "SELECT @@GLOBAL.innodb_flush_log_at_trx_commit,@@autocommit", 2) ||
      db->get_n_rows() != 1 || !db->fetch() || !ReadNumber(db, 0, flush) || flush != 1u ||
      !ReadNumber(db, 1, autocommit) || autocommit != 1u)
    return false;
  if (!Query(
          db,
          "SELECT COLUMN_NAME,COLUMN_TYPE,IS_NULLABLE FROM information_schema.COLUMNS "
          "WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME='cn12_gm_normal_exp_receipt' ORDER BY COLUMN_NAME",
          3) ||
      db->get_n_rows() != 16)
    return false;
  const char* names[] = {"authenticated_uid",
                         "business_key",
                         "charac_no",
                         "desired_exp",
                         "effect_kind",
                         "entitlement_key",
                         "expected_exists",
                         "expected_exp",
                         "journal_hash",
                         "m_id",
                         "native_postimage_hash",
                         "payload_hash",
                         "projection_hash",
                         "server_group",
                         "source_day",
                         "status"};
  const char* types[] = {"bigint(20) unsigned",
                         "binary(32)",
                         "int(10) unsigned",
                         "int(10) unsigned",
                         "smallint(5) unsigned",
                         "binary(32)",
                         "tinyint(3) unsigned",
                         "int(10) unsigned",
                         "binary(32)",
                         "int(10) unsigned",
                         "binary(32)",
                         "binary(32)",
                         "binary(32)",
                         "int(11)",
                         "int(10) unsigned",
                         "tinyint(3) unsigned"};
  for (unsigned i = 0u; i < 16u; ++i) {
    std::string name, type, nullable;
    if (!db->fetch() || !Text(db, 0, 30u, name) || name != names[i] || !Text(db, 1, 50u, type) ||
        type != types[i] || !Text(db, 2, 3u, nullable) || nullable != "NO")
      return false;
  }
  if (!Query(db,
             "SELECT COLUMN_NAME,NON_UNIQUE,SUB_PART FROM information_schema.STATISTICS "
             "WHERE TABLE_SCHEMA=DATABASE() AND TABLE_NAME='cn12_gm_normal_exp_receipt' "
             "AND INDEX_NAME='PRIMARY' ORDER BY SEQ_IN_INDEX",
             3) ||
      db->get_n_rows() != 1 || !db->fetch())
    return false;
  std::string primary;
  uint64_t non_unique = 1u;
  if (!Text(db, 0, 30u, primary) || primary != "business_key" || !ReadNumber(db, 1, non_unique) ||
      non_unique || db->is_valid_data(2))
    return false;
  return Query(
      db,
      "SELECT business_key,effect_kind,payload_hash,projection_hash,entitlement_key,journal_hash,"
      "authenticated_uid,m_id,charac_no,server_group,source_day,expected_exists,expected_exp,"
      "desired_exp,native_postimage_hash,status FROM cn12_gm_normal_exp_receipt LIMIT 0",
      16);
}


bool Owner(const Identity& identity, const EffectIntent& effect, Companion& companion) {
  return ValidIdentity(identity) && DecodeCompanion(effect, companion) &&
         companion.authenticated_uid == identity.authenticated_uid &&
         companion.member_id == identity.member_id &&
         companion.character_no == identity.character_no &&
         companion.server_group == identity.server_group;
}


Result LoadJournal(MySQL* db,
                   const Identity& authority,
                   const EffectIntent& effect,
                   Intent& intent,
                   Digest& journal_hash,
                   unsigned& status) {
  const std::string where = "s.authenticated_uid=" + Number(authority.authenticated_uid) +
                            " AND s.m_id=" + Number(authority.member_id) +
                            " AND s.charac_no=" + Number(authority.character_no) +
                            " AND s.server_group=" + Number(authority.server_group);
  if (!Query(
          db,
          "SELECT s.entitlement_key,s.payload_hash,s.payload_size,s.status,s.legacy_drained "
          "FROM cn12_gm_reward_effect e JOIN cn12_gm_reward_step s ON s.entitlement_key=e.entitlement_key "
          "WHERE " +
              where + " AND e.effect_kind=" + Number(effect.kind) +
              " AND e.business_key=" + Hex(effect.business_key.bytes, 32u) +
              " AND e.payload_hash=" + Hex(effect.payload_hash.bytes, 32u) +
              " AND e.owner_projection_hash=" + Hex(effect.owner_projection_hash.bytes, 32u) +
              " LIMIT 2",
          5) ||
      db->get_n_rows() != 1 || !db->fetch())
    return kRetry;
  Digest key;
  uint64_t size = 0u, raw_status = 0u, drained = 0u;
  if (!ReadHash(db, 0, key) || !ReadHash(db, 1, journal_hash) || !ReadNumber(db, 2, size) ||
      !size || size > 1048576u || !ReadNumber(db, 3, raw_status) || raw_status > 1u ||
      !ReadNumber(db, 4, drained) || drained != 1u)
    return kConflict;
  status = raw_status;
  if (!Query(db,
             "SELECT ordinal,payload FROM cn12_gm_reward_chunk WHERE entitlement_key=" +
                 Hex(key.bytes, 32u) + " ORDER BY ordinal",
             2) ||
      db->get_n_rows() != static_cast<int>((size + 8191u) / 8192u))
    return kRetry;
  Bytes bytes;
  for (uint64_t ordinal = 0u; bytes.size() < size; ++ordinal) {
    uint64_t actual = 0u;
    const size_t expected = size - bytes.size() > 8192u ? 8192u : size - bytes.size();
    if (!db->fetch() || !ReadNumber(db, 0, actual) || actual != ordinal ||
        db->get_binary_length(1) != static_cast<int>(expected))
      return kConflict;
    Bytes chunk(expected);
    if (!db->get_binary(1, &chunk[0], expected))
      return kRetry;
    bytes.insert(bytes.end(), chunk.begin(), chunk.end());
  }
  Digest actual_hash;
  if (!Hash(bytes, actual_hash) || actual_hash != journal_hash || !Decode(bytes, intent) ||
      Validate(intent) != kReady || intent.entitlement_key != key ||
      !SameOwner(authority, intent.accepted_identity) || !ValidExpEffectOwner(intent, effect) ||
      !Contains(intent, effect))
    return kConflict;
  if (!Query(db,
             "SELECT COUNT(*) FROM cn12_gm_reward_receipt WHERE entitlement_key=" +
                 Hex(key.bytes, 32u) + " AND payload_hash=" + Hex(journal_hash.bytes, 32u) +
                 " AND receipt_kind=1 AND ordinal<" + Number(intent.domains.size()),
             1) ||
      db->get_n_rows() != 1 || !db->fetch())
    return kRetry;
  uint64_t receipts = 0u;
  if (!ReadNumber(db, 0, receipts))
    return kRetry;
  return receipts == intent.domains.size() ? kReady : kFencePending;
}


bool Fences(MySQL* db, const Identity& owner, const Digest& entitlement) {
  if (!Query(db,
             "SELECT COUNT(*) FROM cn12_gm_reward_owner WHERE server_group=" +
                 Number(owner.server_group) + " AND pending_key=" + Hex(entitlement.bytes, 32u) +
                 " AND ((owner_kind=1 AND owner_id=" + Number(owner.member_id) +
                 ") OR (owner_kind=2 AND owner_id=" + Number(owner.character_no) + "))",
             1) ||
      db->get_n_rows() != 1 || !db->fetch())
    return false;
  uint64_t actual = 0u;
  return ReadNumber(db, 0, actual) && actual == 2u;
}


struct Stage {
  uint32_t day;
  bool existed;
  uint32_t before;
  uint32_t after;
  unsigned status;
  Digest postimage;


  Stage() : day(0u), existed(false), before(0u), after(0u), status(0u) {
  }


};


std::string NativeWhere(uint32_t day, uint32_t member) {
  return "occ_date=STR_TO_DATE('" + Number(day) + "','%Y%m%d') AND m_id=" + Number(member);
}


bool PostimageHash(const Companion& companion, const Stage& stage, Digest& output) {
  Bytes bytes;
  const char prefix[] = "GM-NATIVE-MEMBER-EXP-V1";
  bytes.insert(bytes.end(), prefix, prefix + sizeof(prefix) - 1u);
  const uint32_t values[] = {companion.kind,
                             companion.member_id,
                             stage.day,
                             stage.existed ? 1u : 0u,
                             stage.before,
                             stage.after,
                             companion.delta};
  for (unsigned i = 0u; i < sizeof(values) / sizeof(values[0]); ++i)
    for (unsigned j = 0u; j < 4u; ++j)
      bytes.push_back(static_cast<uint8_t>(values[i] >> (8u * j)));
  return Hash(bytes, output);
}


Result LoadStage(MySQL* db,
                 const Intent& intent,
                 const Digest& journal_hash,
                 const EffectIntent& effect,
                 const Companion& companion,
                 Stage& stage) {
  if (!Query(
          db,
          "SELECT effect_kind,payload_hash,projection_hash,entitlement_key,journal_hash,authenticated_uid,"
          "m_id,charac_no,server_group,source_day,expected_exists,expected_exp,desired_exp,native_postimage_hash,status "
          "FROM cn12_gm_normal_exp_receipt WHERE business_key=" +
              Hex(effect.business_key.bytes, 32u) + " LIMIT 2",
          15))
    return kRetry;
  if (!db->get_n_rows())
    return kNoPending;
  if (db->get_n_rows() != 1 || !db->fetch())
    return kConflict;
  uint64_t values[10] = {};
  Digest payload, projection, entitlement, journal, native;
  if (!ReadNumber(db, 0, values[0]) || values[0] != effect.kind || !ReadHash(db, 1, payload) ||
      payload != effect.payload_hash || !ReadHash(db, 2, projection) ||
      projection != effect.owner_projection_hash || !ReadHash(db, 3, entitlement) ||
      entitlement != intent.entitlement_key || !ReadHash(db, 4, journal) ||
      journal != journal_hash || !ReadNumber(db, 5, values[1]) ||
      values[1] != companion.authenticated_uid || !ReadNumber(db, 6, values[2]) ||
      values[2] != companion.member_id || !ReadNumber(db, 7, values[3]) ||
      values[3] != companion.character_no || !ReadNumber(db, 8, values[4]) ||
      values[4] != static_cast<uint32_t>(companion.server_group) || !ReadNumber(db, 9, values[5]) ||
      !ReadNumber(db, 10, values[6]) || values[6] > 1u || !ReadNumber(db, 11, values[7]) ||
      values[7] > UINT_MAX || !ReadNumber(db, 12, values[8]) || values[8] > UINT_MAX ||
      !ReadHash(db, 13, native) || !ReadNumber(db, 14, values[9]) || values[9] > 1u)
    return kConflict;
  stage.day = values[5];
  stage.existed = values[6] != 0u;
  stage.before = values[7];
  stage.after = values[8];
  stage.status = values[9];
  stage.postimage = native;
  Digest actual;
  if (!PostimageHash(companion, stage, actual) || actual != stage.postimage)
    return kConflict;
  if (effect.kind != kExpPlayStatistics)
    return !stage.day && !stage.existed && !stage.before && !stage.after ? kReady : kConflict;
  return stage.day >= 20000101u && stage.day <= 20991231u &&
                 static_cast<uint64_t>(stage.before) + companion.delta == stage.after &&
                 (stage.existed || !stage.before)
             ? kReady
             : kConflict;
}


bool NativeRead(
    MySQL* db, const Companion& companion, const Stage& stage, bool& exists, uint32_t& value) {
  if (!Query(db,
             "SELECT exp FROM " + std::string(kNativeTable) + " WHERE " +
                 NativeWhere(stage.day, companion.member_id) + " LIMIT 2",
             1) ||
      db->get_n_rows() > 1)
    return false;
  exists = db->get_n_rows() == 1;
  value = 0u;
  uint64_t actual = 0u;
  if (exists && (!db->fetch() || !ReadNumber(db, 0, actual) || actual > UINT_MAX))
    return false;
  value = actual;
  return true;
}


bool CreateStage(MySQL* db,
                 const Intent& intent,
                 const Digest& journal_hash,
                 const EffectIntent& effect,
                 const Companion& companion,
                 Stage& stage) {
  Stage next;
  if (effect.kind == kExpPlayStatistics) {
    uint64_t day = 0u;
    if (!Query(db, "SELECT DATE_FORMAT(CURDATE(),'%Y%m%d')", 1) || db->get_n_rows() != 1 ||
        !db->fetch() || !ReadNumber(db, 0, day) || day < 20000101u || day > 20991231u)
      return false;
    next.day = day;
    if (!NativeRead(db, companion, next, next.existed, next.before) ||
        static_cast<uint64_t>(next.before) + companion.delta > UINT_MAX)
      return false;
    next.after = next.before + companion.delta;
  }
  if (!PostimageHash(companion, next, next.postimage))
    return false;
  const std::string values =
      Hex(effect.business_key.bytes, 32u) + "," + Number(effect.kind) + "," +
      Hex(effect.payload_hash.bytes, 32u) + "," + Hex(effect.owner_projection_hash.bytes, 32u) +
      "," + Hex(intent.entitlement_key.bytes, 32u) + "," + Hex(journal_hash.bytes, 32u) + "," +
      Number(companion.authenticated_uid) + "," + Number(companion.member_id) + "," +
      Number(companion.character_no) + "," + Number(companion.server_group) + "," +
      Number(next.day) + "," + Number(next.existed ? 1u : 0u) + "," + Number(next.before) + "," +
      Number(next.after) + "," + Hex(next.postimage.bytes, 32u) + ",0";
  if (!Execute(db, "START TRANSACTION") ||
      !Execute(
          db,
          "INSERT INTO cn12_gm_normal_exp_receipt(business_key,effect_kind,payload_hash,projection_hash,"
          "entitlement_key,journal_hash,authenticated_uid,m_id,charac_no,server_group,source_day,"
          "expected_exists,expected_exp,desired_exp,native_postimage_hash,status) VALUES(" +
              values + ")") ||
      db->getAffectedRowCount() != 1u || !Execute(db, "COMMIT"))
    return false;
  stage = next;
  return true;
}


class File {
public:


  explicit File(int value) : value_(value) {
  }


  ~File() {
    if (value_ >= 0)
      ::close(value_);
  }


  int get() const {
    return value_;
  }


  void replace(int next) {
    if (value_ >= 0)
      ::close(value_);
    value_ = next;
  }


private:
  File(const File&);
  File& operator=(const File&);
  int value_;
};


bool SyncNativeFiles(const std::string& path) {
#ifdef _WIN32
  return dnf::platform::SyncClosedWindowsFiles(path,"taiwan_login",{"member_play_info.MYD","member_play_info.MYI"});
#else
  if (path.empty() || path[0] != '/' || path.size() > 1024u || path.find('\0') != std::string::npos)
    return false;
  File directory(::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (directory.get() < 0)
    return false;
  for (size_t start = 1u; start < path.size();) {
    const size_t slash = path.find('/', start),
                 stop = slash == std::string::npos ? path.size() : slash;
    const std::string component = path.substr(start, stop - start);
    if (component.empty() || component == "." || component == "..")
      return false;
    const int next = ::openat(
        directory.get(), component.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (next < 0)
      return false;
    directory.replace(next);
    start = stop + 1u;
  }
  File schema(
      ::openat(directory.get(), "taiwan_login", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
  struct stat original, after, named;
  if (schema.get() < 0 || ::fstat(schema.get(), &original) || !S_ISDIR(original.st_mode))
    return false;
  const char* names[] = {"member_play_info.MYD", "member_play_info.MYI"};
  for (unsigned i = 0u; i < 2u; ++i) {
    File file(::openat(schema.get(), names[i], O_RDONLY | O_NOFOLLOW | O_CLOEXEC));
    struct stat before, now, entry;
    if (file.get() < 0 || ::fstat(file.get(), &before) || !S_ISREG(before.st_mode) ||
        ::fsync(file.get()) || ::fstat(file.get(), &now) ||
        ::fstatat(schema.get(), names[i], &entry, AT_SYMLINK_NOFOLLOW) || !S_ISREG(now.st_mode) ||
        !S_ISREG(entry.st_mode) || before.st_dev != now.st_dev || before.st_ino != now.st_ino ||
        now.st_dev != entry.st_dev || now.st_ino != entry.st_ino)
      return false;
  }
  return !::fsync(schema.get()) && !::fstat(schema.get(), &after) &&
         !::fstatat(directory.get(), "taiwan_login", &named, AT_SYMLINK_NOFOLLOW) &&
         S_ISDIR(named.st_mode) && original.st_dev == after.st_dev &&
         original.st_ino == after.st_ino && after.st_dev == named.st_dev &&
         after.st_ino == named.st_ino;
#endif
}


bool Storage(MySQL* db, bool myisam) {
#ifdef GM_NORMAL_EXP_EFFECT_TEST
  return GmNormalExpEffectTestStorage(db, myisam);
#else
  if (!myisam)
    return VerifyTopology(db);
  if (!db || !db->is_configured_loopback_endpoint())
    return false;
  Topology pinned;
  {
    std::lock_guard<std::mutex> lock(topology_mutex);
    pinned = topology;
  }
  if (!pinned.port || pinned.version != "5.5.27")
    return false;
  std::unique_ptr<MySQL> flush(new (std::nothrow) MySQL);
  if (!flush || !db->clone_local_connection(*flush, pinned.port) || !VerifyTopology(flush.get()) ||
      !Execute(flush.get(), "SET SESSION lock_wait_timeout=2") ||
      !Execute(flush.get(), "FLUSH NO_WRITE_TO_BINLOG TABLES `taiwan_login`.`member_play_info`") ||
      !VerifyTopology(flush.get()) || !SyncNativeFiles(pinned.datadir))
    return false;
  return VerifyTopology(db);
#endif
}


class Pin {
public:


  Pin(MySQL* db, uint32_t member)
      : db_(db), name_("cn12-gm-native-exp-" + Number(member)), pinned_(false), locked_(false) {
  }


  bool Begin() {
    if (!db_ || !db_->BeginPinnedLegacyExecution())
      return false;
    pinned_ = true;
    uint64_t acquired = 0u;
    locked_ = Query(db_, "SELECT GET_LOCK('" + name_ + "',2)", 1) && db_->get_n_rows() == 1 &&
              db_->fetch() && ReadNumber(db_, 0, acquired) && acquired == 1u;
    return locked_ && db_->LegacyExecutionPinIntact();
  }


  bool End() {
    if (!pinned_)
      return true;
    bool good = Execute(db_, "ROLLBACK");
    if (locked_) {
      uint64_t released = 0u;
      good = Query(db_, "SELECT RELEASE_LOCK('" + name_ + "')", 1) && db_->get_n_rows() == 1 &&
             db_->fetch() && ReadNumber(db_, 0, released) && released == 1u && good;
    }
    good = db_->EndPinnedLegacyExecution() && good;
    pinned_ = locked_ = false;
    if (!good)
      db_->reset_connection_redacted();
    return good;
  }


  ~Pin() {
    End();
  }


private:
  Pin(const Pin&);
  Pin& operator=(const Pin&);
  MySQL* db_;
  std::string name_;
  bool pinned_;
  bool locked_;
};


Result Process(MySQL* db,
               const Intent& intent,
               const Digest& journal_hash,
               unsigned journal_status,
               const EffectIntent& effect,
               const Companion& companion) {
  Stage stage;
  Result loaded = LoadStage(db, intent, journal_hash, effect, companion, stage);
  if (loaded != kReady && loaded != kNoPending)
    return loaded;
  if (loaded == kReady && stage.status == 1u)
    return kReady;
  if (journal_status == 1u)
    return kConflict;
  if (!Fences(db, intent.accepted_identity, intent.entitlement_key))
    return kFencePending;
  if (loaded == kNoPending) {
    if (!CreateStage(db, intent, journal_hash, effect, companion, stage))
      return kRetry;
    loaded = LoadStage(db, intent, journal_hash, effect, companion, stage);
    if (loaded != kReady)
      return loaded;
  }
  if (!db->LegacyExecutionPinIntact() ||
      !Fences(db, intent.accepted_identity, intent.entitlement_key))
    return kFencePending;
  if (effect.kind == kExpPlayStatistics) {
    bool myisam = false, exists = false;
    uint32_t actual = 0u;
    if (!VerifyTopology(db) || !NativeSchema(db, myisam) ||
        !NativeRead(db, companion, stage, exists, actual))
      return kRetry;
    if (!(exists && actual == stage.after)) {
      if (exists != stage.existed || actual != stage.before)
        return kConflict;
      std::string sql;
      if (exists)
        sql = "UPDATE " + std::string(kNativeTable) + " SET exp=" + Number(stage.after) +
              " WHERE " + NativeWhere(stage.day, companion.member_id) +
              " AND exp=" + Number(stage.before);
      else
        sql = "INSERT INTO " + std::string(kNativeTable) +
              "(occ_date,m_id,exp) VALUES(STR_TO_DATE('" + Number(stage.day) + "','%Y%m%d')," +
              Number(companion.member_id) + "," + Number(stage.after) + ")";
      if (!Execute(db, sql) || db->getAffectedRowCount() != 1u)
        return kRetry;
    }
    if (!db->LegacyExecutionPinIntact() || !Storage(db, myisam) ||
        !NativeRead(db, companion, stage, exists, actual) || !exists || actual != stage.after)
      return kRetry;
  }
  // Hades source policy has no durable EXP credit. Its receipt records this
  // exact implementation contract; Main performs the idempotent needLogin.
  if (!Fences(db, intent.accepted_identity, intent.entitlement_key) ||
      !db->LegacyExecutionPinIntact())
    return kFencePending;
  if (!Execute(db, "START TRANSACTION") ||
      !Execute(db,
               "UPDATE cn12_gm_normal_exp_receipt SET status=1 WHERE business_key=" +
                   Hex(effect.business_key.bytes, 32u) +
                   " AND payload_hash=" + Hex(effect.payload_hash.bytes, 32u) +
                   " AND projection_hash=" + Hex(effect.owner_projection_hash.bytes, 32u) +
                   " AND native_postimage_hash=" + Hex(stage.postimage.bytes, 32u) +
                   " AND status=0") ||
      db->getAffectedRowCount() != 1u || !Execute(db, "COMMIT"))
    return kRetry;
  loaded = LoadStage(db, intent, journal_hash, effect, companion, stage);
  return loaded == kReady && stage.status == 1u ? kReady : kRetry;
}


} // namespace

#ifndef GM_NORMAL_EXP_EFFECT_TEST
class CUserAccess {
public:


  static uint32_t Dungeon(CUser* user) {
    return user->character_.dungeon_exp_;
  }


  static uint32_t Reason(CUser* user) {
    return user->character_.reason_one_or_two_exp_;
  }


  static void Apply(CUser* user, const Companion& value) {
    user->character_.dungeon_exp_ = value.dungeon_after;
    user->character_.reason_one_or_two_exp_ = value.reason_after;
  }


};
#endif


bool Bind(EffectIntent& effect, const Identity& identity, uint32_t dungeon, uint32_t reason) {
  ExpEffectPayload payload;
  if (!ValidIdentity(identity) || !DecodeExpEffect(effect, payload) ||
      (effect.kind != kExpHades && effect.kind != kExpPlayStatistics) || payload.level ||
      !payload.effective_experience || payload.effective_experience > INT_MAX ||
      payload.cap_experience > payload.effective_experience ||
      payload.authenticated_uid != identity.authenticated_uid ||
      payload.member_id != identity.member_id || payload.character_no != identity.character_no ||
      payload.server_group != identity.server_group ||
      (effect.kind == kExpHades && payload.before_level >= 85u))
    return false;
  Companion value;
  std::memset(&value, 0, sizeof(value));
  value.magic = kMagic;
  value.version = 1u;
  value.kind = effect.kind;
  value.native_reason = 13u;
  value.source_policy = effect.kind == kExpHades ? kHadesConnectionOnly : kNativeMemberStatistics;
  value.delta = effect.kind == kExpHades ? payload.effective_experience - payload.cap_experience
                                         : payload.effective_experience;
  if (effect.kind == kExpPlayStatistics) {
    value.dungeon_before = dungeon;
    value.dungeon_after = dungeon + value.delta;
    value.reason_before = value.reason_after = reason;
  }
  value.routing_user = identity.routing_user;
  value.session_increment = identity.session_increment;
  value.character_unique = identity.character_unique;
  value.character_epoch = identity.character_epoch;
  value.authenticated_uid = identity.authenticated_uid;
  value.member_id = identity.member_id;
  value.character_no = identity.character_no;
  value.server_group = identity.server_group;
  Bytes bytes(sizeof(value));
  std::memcpy(&bytes[0], &value, sizeof(value));
  return BindEffectProjection(effect, bytes);
}


bool DecodeCompanion(const EffectIntent& effect, Companion& output) {
  ExpEffectPayload payload;
  Digest hash;
  if (!DecodeExpEffect(effect, payload) ||
      (effect.kind != kExpHades && effect.kind != kExpPlayStatistics) ||
      effect.owner_projection.size() != sizeof(output) || !Hash(effect.owner_projection, hash) ||
      hash != effect.owner_projection_hash)
    return false;
  std::memcpy(&output, &effect.owner_projection[0], sizeof(output));
  if (output.magic != kMagic || output.version != 1u || output.kind != effect.kind ||
      output.native_reason != 13u ||
      output.source_policy !=
          (effect.kind == kExpHades ? kHadesConnectionOnly : kNativeMemberStatistics))
    return false;
  Identity identity;
  identity.authenticated_uid = output.authenticated_uid;
  identity.member_id = output.member_id;
  identity.character_no = output.character_no;
  identity.server_group = output.server_group;
  identity.routing_user = output.routing_user;
  identity.session_increment = output.session_increment;
  identity.character_unique = output.character_unique;
  identity.character_epoch = output.character_epoch;
  EffectIntent canonical = effect;
  return Bind(canonical, identity, output.dungeon_before, output.reason_before) &&
         canonical.owner_projection == effect.owner_projection;
}


bool Supports(const Intent& intent, const EffectIntent& effect) {
  Companion companion;
  return (effect.kind == kExpHades || effect.kind == kExpPlayStatistics) &&
         Owner(intent.accepted_identity, effect, companion) &&
         ValidExpEffectOwner(intent, effect) && Contains(intent, effect);
}


Result Capture(CUser* user, Intent& intent) {
#ifdef GM_NORMAL_EXP_EFFECT_TEST
  (void)user;
  (void)intent;
  return kUnsupported;
#else
  if (!user || !ValidIdentity(intent.accepted_identity) ||
      user->get_acc_id() != static_cast<int>(intent.accepted_identity.member_id) ||
      user->getCurCharacNo() != static_cast<int>(intent.accepted_identity.character_no) ||
      user->GetUID() != intent.accepted_identity.routing_user)
    return kIdentityMismatch;
  for (size_t i = 0u; i < intent.effects.size(); ++i) {
    EffectIntent& effect = intent.effects[i];
    if (effect.kind != kExpHades && effect.kind != kExpPlayStatistics)
      continue;
    if (!effect.owner_projection.empty()) {
      Companion existing;
      if (!DecodeCompanion(effect, existing))
        return kConflict;
      continue;
    }
    if (!Bind(effect,
              intent.accepted_identity,
              CUserAccess::Dungeon(user),
              CUserAccess::Reason(user)))
      return kInvalid;
  }
  return kReady;
#endif
}


Result PreflightLive(CUser* user, const Identity& current, const EffectIntent& effect) {
  Companion companion;
  if (!user || !Owner(current, effect, companion))
    return kIdentityMismatch;
#ifdef GM_NORMAL_EXP_EFFECT_TEST
  return kUnsupported;
#else
  if (user->get_acc_id() != static_cast<int>(current.member_id) ||
      user->getCurCharacNo() != static_cast<int>(current.character_no) ||
      user->GetUID() != current.routing_user)
    return kIdentityMismatch;
  if (effect.kind == kExpHades)
    return user->getHades() ? kReady : kRetry;
  Identity accepted = current;
  accepted.routing_user = companion.routing_user;
  accepted.session_increment = companion.session_increment;
  accepted.character_unique = companion.character_unique;
  accepted.character_epoch = companion.character_epoch;
  // Dungeon counters describe the old session. A recovered permanent native
  // credit must never overwrite or increment a newly selected session.
  if (!SameSession(current, accepted))
    return kReady;
  const uint32_t dungeon = CUserAccess::Dungeon(user), reason = CUserAccess::Reason(user);
  return ((dungeon == companion.dungeon_before && reason == companion.reason_before) ||
          (dungeon == companion.dungeon_after && reason == companion.reason_after))
             ? kReady
             : kConflict;
#endif
}


Result ApplyLive(CUser* user, const Identity& current, const EffectIntent& effect) {
  const Result ready = PreflightLive(user, current, effect);
  if (ready != kReady)
    return ready;
#ifdef GM_NORMAL_EXP_EFFECT_TEST
  return kUnsupported;
#else
  Companion companion;
  if (!DecodeCompanion(effect, companion))
    return kInvalid;
  if (effect.kind == kExpHades) {
    user->getHades()->ExpUp(companion.delta);
    return kReady;
  }
  Identity accepted = current;
  accepted.routing_user = companion.routing_user;
  accepted.session_increment = companion.session_increment;
  accepted.character_unique = companion.character_unique;
  accepted.character_epoch = companion.character_epoch;
  if (SameSession(current, accepted))
    CUserAccess::Apply(user, companion);
  return kReady;
#endif
}


Result RegisterStatisticsTopology(MySQL* exact_native6) {
  Topology captured;
  std::string schema;
  bool myisam = false;
  if (!TopologyRead(exact_native6, captured, schema) || schema != "taiwan_login" ||
      !NativeSchema(exact_native6, myisam))
    return kUnsupported;
  if (myisam && (!exact_native6->is_configured_loopback_endpoint() || captured.version != "5.5.27"))
    return kUnsupported;
  std::lock_guard<std::mutex> lock(topology_mutex);
  if (topology.port)
    return SameTopology(topology, captured) ? kReady : kConflict;
  topology = captured;
  return kReady;
}


Result Preflight(const Intent& intent, const EffectIntent& effect) {
  Companion companion;
  if (Validate(intent) != kReady || !Contains(intent, effect) ||
      !ValidExpEffectOwner(intent, effect) || !Owner(intent.accepted_identity, effect, companion))
    return kInvalid;
  MySQL* db = Database(intent.accepted_identity.server_group);
  if (!db || !ReceiptSchema(db))
    return kUnsupported;
  if (effect.kind == kExpHades)
    return kReady;
  bool myisam = false;
  if (!VerifyTopology(db) || !NativeSchema(db, myisam))
    return kUnsupported;
  Bytes canonical;
  Digest journal_hash;
  Stage stage;
  if (!Encode(intent, canonical) || !Hash(canonical, journal_hash))
    return kInvalid;
  const Result existing = LoadStage(db, intent, journal_hash, effect, companion, stage);
  if (existing == kReady) {
    if (stage.status == 1u)
      return kReady;
    bool exists = false;
    uint32_t actual = 0u;
    if (!NativeRead(db, companion, stage, exists, actual))
      return kRetry;
    return (exists && actual == stage.after) || (exists == stage.existed && actual == stage.before)
               ? kReady
               : kConflict;
  }
  if (existing != kNoPending)
    return existing;
  if (!Query(db,
             "SELECT exp FROM " + std::string(kNativeTable) +
                 " WHERE occ_date=CURDATE() AND m_id=" + Number(companion.member_id) + " LIMIT 2",
             1) ||
      db->get_n_rows() > 1)
    return kRetry;
  uint64_t actual = 0u;
  if (db->get_n_rows() && (!db->fetch() || !ReadNumber(db, 0, actual)))
    return kRetry;
  return actual <= UINT_MAX && companion.delta <= UINT_MAX - actual ? kReady : kUnsupported;
}


Result Confirmed(const Identity& current, const EffectIntent& effect) {
  Companion companion;
  if (!Owner(current, effect, companion))
    return kIdentityMismatch;
  MySQL* db = Database(current.server_group);
  if (!db || !ReceiptSchema(db))
    return kUnsupported;
  if (effect.kind == kExpPlayStatistics && !VerifyTopology(db))
    return kUnsupported;
  Intent intent;
  Digest journal_hash;
  unsigned status = 0u;
  const Result loaded = LoadJournal(db, current, effect, intent, journal_hash, status);
  if (loaded != kReady)
    return loaded;
  Pin pin(db, current.member_id);
  if (!pin.Begin())
    return kRetry;
  const Result result = Process(db, intent, journal_hash, status, effect, companion);
  return pin.End() ? result : kRetry;
}


Result PreflightLevelPolicy(const Intent& intent, const EffectIntent& effect) {
  if (Validate(intent) != kReady || !gm_normal_level_effect::Supports(intent, effect))
    return kInvalid;
  MySQL* db = Database(intent.accepted_identity.server_group);
  return db && ReceiptSchema(db) ? kReady : kUnsupported;
}


Result ConfirmedLevelPolicy(const Identity& current, const EffectIntent& effect) {
  gm_normal_level_effect::Companion policy;
  ExpEffectPayload payload;
  if (!ValidIdentity(current) || !gm_normal_level_effect::DecodeCompanion(effect, policy) ||
      !DecodeExpEffect(effect, payload) || payload.authenticated_uid != current.authenticated_uid ||
      payload.member_id != current.member_id || payload.character_no != current.character_no ||
      payload.server_group != current.server_group)
    return kIdentityMismatch;
  MySQL* db = Database(current.server_group);
  if (!db || !ReceiptSchema(db))
    return kUnsupported;
  Intent intent;
  Digest hash;
  unsigned status = 0u;
  const Result loaded = LoadJournal(db, current, effect, intent, hash, status);
  if (loaded != kReady)
    return loaded;
  if (!gm_normal_level_effect::Supports(intent, effect))
    return kConflict;
  Companion receipt;
  std::memset(&receipt, 0, sizeof(receipt));
  receipt.kind = effect.kind;
  receipt.authenticated_uid = current.authenticated_uid;
  receipt.member_id = current.member_id;
  receipt.character_no = current.character_no;
  receipt.server_group = current.server_group;
  Pin pin(db, current.member_id);
  if (!pin.Begin())
    return kRetry;
  const Result result = Process(db, intent, hash, status, effect, receipt);
  return pin.End() ? result : kRetry;
}


bool LegacyStatisticsAllowed(MySQL* exact_native2, int group, uint32_t member) {
  if (!exact_native2 || group < 0 || group >= 18 || !member || member > INT_MAX)
    return false;
  if (!Query(exact_native2,
             "SELECT COUNT(*) FROM cn12_gm_reward_owner WHERE server_group=" + Number(group) +
                 " AND owner_kind=1 AND owner_id=" + Number(member) +
                 " AND pending_key IS NOT NULL",
             1) ||
      exact_native2->get_n_rows() != 1 || !exact_native2->fetch())
    return false;
  uint64_t pending = 0u;
  return ReadNumber(exact_native2, 0, pending) && !pending;
}


} // namespace gm_normal_exp_effect
