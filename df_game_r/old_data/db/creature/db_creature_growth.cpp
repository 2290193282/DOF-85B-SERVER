#include "old_data/db/creature/db_creature_growth.h"
#include "old_data/db/character/gm_web_job/legacy_writer_gate.h"
#include "old_game/appearance/pet/creature_growth_runtime.h"
#ifndef CREATURE_GROWTH_DB_CORE_TEST
#include "old_data/db/core/mysql.h"
#include "old_data/db/core/db_legacy_feature_fence.h"
#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "common/config.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_data/db/inventory/db_carry_gold_expansion.h"
#include "infra/security/policy/checksum.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#endif
#include <algorithm>
#include <climits>
#include <cstring>
#include <locale>
#include <sstream>
#include <string>
#include <vector>
#include <zlib.h>

namespace creature_growth_db {
namespace {

static_assert(sizeof(Inven_Item) == kNativeItemBytes, "native inventory row drift");
const char* const state_table = "creature_growth_state_cn12";
const char* const journal_table = "creature_growth_journal_cn12";

enum {
  kCreaturePersistenceFirst = 140,
  kCreaturePersistenceRows = 102
};


template <class V> std::string N(V value) {
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << value;
  return out.str();
}


std::string Hex(const void* data, size_t size) {
  const uint8_t* bytes = static_cast<const uint8_t*>(data);
  const char digits[] = "0123456789abcdef";
  std::string out;
  out.reserve(size * 2);
  for (size_t index = 0; index < size; ++index) {
    out += digits[bytes[index] >> 4];
    out += digits[bytes[index] & 15];
  }
  return out;
}


bool Sql(MySQL* db, const std::string& query) {
  return db && query.size() < 24000u && db->set_query("%s", query.c_str()) && db->exec_redacted();
}


bool Query(MySQL* db, const std::string& query, int count) {
  return Sql(db, query) && db->is_valid_col(count - 1) && !db->is_valid_col(count);
}


bool Hash(const void* data, size_t size, uint8_t out[32]) {
  CNChecksumSha256 checksum;
  return size <= INT_MAX && checksum.MakeChecksumFromMemory(static_cast<const unsigned char*>(data),
                                                            static_cast<int>(size),
                                                            out,
                                                            32) == CHECKSUM_RESULT_OK;
}


bool Bytes(MySQL* db, int column, std::string& out, size_t maximum) {
  const int size = db->get_binary_length(column);
  if (size <= 0 || static_cast<size_t>(size) > maximum)
    return false;
  std::string value(static_cast<size_t>(size), '\0');
  if (!db->get_binary(column, &value[0], size))
    return false;
  out.swap(value);
  return true;
}


bool Decode(const std::string& encoded, size_t count, std::string& raw) {
  const uLong size = static_cast<uLong>(count * sizeof(Inven_Item));
  if (encoded.size() < 4 || encoded.size() > compressBound(size) + 4u)
    return false;
  uint32_t header = 0;
  std::memcpy(&header, encoded.data(), 4);
  if ((header & 0x3fffffffu) != size)
    return false;
  std::string value(size, '\0');
  uLongf actual = size;
  if (uncompress(reinterpret_cast<Bytef*>(&value[0]),
                 &actual,
                 reinterpret_cast<const Bytef*>(encoded.data() + 4),
                 static_cast<uLong>(encoded.size() - 4)) != Z_OK ||
      actual != size)
    return false;
  raw.swap(value);
  return true;
}


bool Encode(const std::string& raw, const std::string& before, std::string& out) {
  if (before.size() < 4 || raw.empty())
    return false;
  uLongf size = compressBound(static_cast<uLong>(raw.size()));
  std::string value(static_cast<size_t>(size) + 4, '\0');
  std::memcpy(&value[0], before.data(), 4);
  if (compress2(reinterpret_cast<Bytef*>(&value[4]),
                &size,
                reinterpret_cast<const Bytef*>(raw.data()),
                static_cast<uLong>(raw.size()),
                Z_DEFAULT_COMPRESSION) != Z_OK)
    return false;
  value.resize(static_cast<size_t>(size) + 4);
  out.swap(value);
  return true;
}


bool Identity(MySQL* identity, uint32_t character, uint32_t account) {
  unsigned owner = 0;
  return Query(identity,
               "SELECT m_id FROM charac_info WHERE charac_no=" + N(character) +
                   " AND delete_flag=0 AND cn12_creation_ready=1 LIMIT 2",
               1) &&
         identity->get_n_rows() == 1 && identity->fetch() && identity->get_uint(0, owner) &&
         owner == account;
}


int Schema(MySQL* db) {
  if (!Query(
          db,
          "SELECT table_name,engine FROM information_schema.tables WHERE table_schema=DATABASE() "
          "AND table_name IN ('creature_growth_state_cn12','creature_growth_journal_cn12')",
          2))
    return -1;
  if (db->get_n_rows() == 0)
    return 0;
  if (db->get_n_rows() != 2)
    return -1;
  for (unsigned index = 0; index < 2; ++index) {
    char engine[16] = {};
    if (!db->fetch() || !db->get_str(1, engine, sizeof(engine)) || std::strcmp(engine, "InnoDB"))
      return -1;
  }

  struct Column {
    const char* table;
    const char* name;
    const char* type;
    unsigned length;
    bool nullable;
  };

  const Column columns[] = {{state_table, "server_group", "smallint unsigned", 0, false},
                            {state_table, "charac_no", "int unsigned", 0, false},
                            {state_table, "account_id", "int unsigned", 0, false},
                            {state_table, "pending_token", "bigint unsigned", 0, true},
                            {state_table, "schema_version", "tinyint unsigned", 0, false},
                            {state_table, "updated_at", "datetime", 0, false},
                            {journal_table, "server_group", "smallint unsigned", 0, false},
                            {journal_table, "charac_no", "int unsigned", 0, false},
                            {journal_table, "operation_token", "bigint unsigned", 0, false},
                            {journal_table, "account_id", "int unsigned", 0, false},
                            {journal_table, "request", "varbinary", sizeof(Request), false},
                            {journal_table, "payload_sha", "binary", 32, false},
                            {journal_table, "pre_inventory", "mediumblob", 0, false},
                            {journal_table, "post_inventory", "mediumblob", 0, false},
                            {journal_table, "pre_creature", "mediumblob", 0, false},
                            {journal_table, "post_creature", "mediumblob", 0, false},
                            {journal_table, "images_sha", "binary", 32, false},
                            {journal_table, "phase", "tinyint unsigned", 0, false},
                            {journal_table, "created_at", "datetime", 0, false},
                            {journal_table, "updated_at", "datetime", 0, false}};
  for (const auto& column : columns) {
    char type[64] = {}, nullable[8] = {};
    unsigned length = 0;
    if (!Query(db,
               "SELECT CONCAT(data_type,IF(column_type LIKE '%unsigned%',' unsigned','')),"
               "COALESCE(character_maximum_length,0),is_nullable FROM information_schema.columns "
               "WHERE table_schema=DATABASE() "
               "AND table_name='" +
                   std::string(column.table) + "' AND column_name='" + column.name + "'",
               3) ||
        db->get_n_rows() != 1 || !db->fetch() || !db->get_str(0, type, sizeof(type)) ||
        !db->get_uint(1, length) || !db->get_str(2, nullable, sizeof(nullable)) ||
        std::strcmp(type, column.type) || (column.length && length != column.length) ||
        std::strcmp(nullable, column.nullable ? "YES" : "NO"))
      return -1;
  }
  const char* keys[] = {"server_group,charac_no", "server_group,charac_no,operation_token"};
  const char* tables[] = {state_table, journal_table};
  for (unsigned index = 0; index < 2; ++index) {
    char key[128] = {};
    if (!Query(db,
               "SELECT GROUP_CONCAT(column_name ORDER BY seq_in_index SEPARATOR ',') "
               "FROM information_schema.statistics WHERE table_schema=DATABASE() AND table_name='" +
                   std::string(tables[index]) + "' AND index_name='PRIMARY'",
               1) ||
        db->get_n_rows() != 1 || !db->fetch() || !db->get_str(0, key, sizeof(key)) ||
        std::strcmp(key, keys[index]))
      return -1;
  }
  return 1;
}


struct Connection {
  MySQL* db;
  unsigned id;


  explicit Connection(MySQL* value) : db(value), id(0) {
  }


  bool current(unsigned& out) {
    unsigned autocommit = 0;
    return Query(db, "SELECT CONNECTION_ID(),@@autocommit", 2) && db->get_n_rows() == 1 &&
           db->fetch() && db->get_uint(0, out) && out && db->get_uint(1, autocommit) &&
           autocommit == 1;
  }


  bool pin() {
    return current(id);
  }


  bool same() {
    unsigned now = 0;
    return id && current(now) && now == id;
  }


  std::string guard() const {
    return "CONNECTION_ID()=" + N(id);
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
    if (active && connection.same() && !Sql(connection.db, "ROLLBACK"))
      connection.db->reset_connection_redacted();
  }


};

struct CharacterLock {
  Connection& connection;
  std::string name;
  bool attempted;


  CharacterLock(Connection& value, int group, uint32_t character)
      : connection(value), name("cn12.petgrowth." + N(group) + "." + N(character)),
        attempted(false) {
  }


  bool acquire() {
    int locked = 0;
    if (!connection.same())
      return false;
    attempted = true;
    return Query(connection.db, "SELECT GET_LOCK('" + name + "',0)", 1) &&
           connection.db->get_n_rows() == 1 && connection.db->fetch() &&
           connection.db->get_int(0, locked) && locked == 1 && connection.same();
  }


  ~CharacterLock() {
    if (attempted && connection.same() && !Sql(connection.db, "DO RELEASE_LOCK('" + name + "')"))
      connection.db->reset_connection_redacted();
  }


};


std::string CharacterKey(int group, uint32_t character) {
  return "server_group=" + N(group) + " AND charac_no=" + N(character);
}


std::string Key(const Request& request) {
  return CharacterKey(request.server_group, request.charac_no) +
         " AND operation_token=" + N(request.token);
}


struct State {
  uint32_t account;
  uint64_t pending;


  State() : account(0), pending(0) {
  }


};


bool ReadState(Connection& connection,
               int group,
               uint32_t character,
               State& state,
               bool& found,
               bool lock = false) {
  found = false;
  unsigned version = 0;
  unsigned long long token = 0;
  if (!connection.same() ||
      !Query(connection.db,
             "SELECT account_id,COALESCE(pending_token,0),schema_version FROM " +
                 std::string(state_table) + " WHERE " + CharacterKey(group, character) +
                 (lock ? " FOR UPDATE" : ""),
             3))
    return false;
  if (!connection.db->get_n_rows())
    return connection.same();
  if (connection.db->get_n_rows() != 1 || !connection.db->fetch() ||
      !connection.db->get_uint(0, state.account) || !state.account ||
      !connection.db->get_ulonglong(1, token) || !connection.db->get_uint(2, version) ||
      version != 1)
    return false;
  state.pending = token;
  found = true;
  return connection.same();
}


struct Journal {
  Request request;
  unsigned phase;
  std::string pre_inventory, post_inventory, pre_creature, post_creature;
  uint8_t image_sha[32];


  Journal() : phase(0) {
    std::memset(&request, 0, sizeof(request));
    std::memset(image_sha, 0, sizeof(image_sha));
  }


};


bool StageBinary(Connection& connection, const char* name, const std::string& value) {
  if (value.empty() || value.size() > 32768u || !connection.same())
    return false;
  for (size_t offset = 0; offset < value.size(); offset += 4096u) {
    const size_t count = std::min<size_t>(4096u, value.size() - offset);
    const std::string chunk = "UNHEX('" + Hex(value.data() + offset, count) + "')";
    const std::string expression =
        offset ? "CONCAT(@" + std::string(name) + "," + chunk + ")" : chunk;
    if (!Sql(connection.db, "SET @" + std::string(name) + "=" + expression) || !connection.same())
      return false;
  }
  std::string stored;
  return Query(connection.db, "SELECT @" + std::string(name), 1) &&
         connection.db->get_n_rows() == 1 && connection.db->fetch() &&
         Bytes(connection.db, 0, stored, 32768) && stored == value && connection.same();
}


bool StageImages(Connection& connection, const Journal& journal) {
  return StageBinary(connection, "cn12_pet_pre_inventory", journal.pre_inventory) &&
         StageBinary(connection, "cn12_pet_post_inventory", journal.post_inventory) &&
         StageBinary(connection, "cn12_pet_pre_creature", journal.pre_creature) &&
         StageBinary(connection, "cn12_pet_post_creature", journal.post_creature);
}


bool ImagesHash(const Journal& journal, uint8_t out[32]) {
  const std::string* images[] = {&journal.pre_inventory,
                                 &journal.post_inventory,
                                 &journal.pre_creature,
                                 &journal.post_creature};
  std::string seed;
  for (const auto image : images) {
    if (image->empty() || image->size() > UINT_MAX)
      return false;
    const uint32_t size = static_cast<uint32_t>(image->size());
    seed.append(reinterpret_cast<const char*>(&size), sizeof(size));
    seed += *image;
  }
  return Hash(seed.data(), seed.size(), out);
}


bool Transform(const Request& request,
               const std::string& pre_inventory,
               const std::string& pre_creature,
               std::string& inventory_raw,
               std::string& creature_raw,
               Result* result) {
  if (!Decode(pre_inventory, oldsrv::config::kMainInventoryPrimaryItemCount, inventory_raw) ||
      !Decode(pre_creature, kCreaturePersistenceRows, creature_raw))
    return false;
  const size_t material_offset = request.material_slot * sizeof(Inven_Item);
  const bool stored_pet_slot = request.pet_slot >= kCreaturePersistenceFirst;
  const size_t pet_offset =
      stored_pet_slot ? (request.pet_slot - kCreaturePersistenceFirst) * sizeof(Inven_Item) : 0;
  if (std::memcmp(
          inventory_raw.data() + material_offset, request.material_before, sizeof(Inven_Item)) ||
      (stored_pet_slot &&
       std::memcmp(creature_raw.data() + pet_offset, request.pet_before, sizeof(Inven_Item))))
    return false;
  Inven_Item material, pet;
  std::memcpy(&material, request.material_before, sizeof(material));
  std::memcpy(&pet, request.pet_before, sizeof(pet));
  if (material.get_add_info() < static_cast<int>(request.count))
    return false;
  material.add_info_ -= static_cast<int>(request.count);
  if (!material.add_info_)
    material.reset();
  pet.item_id_ = static_cast<int32_t>(request.target_item);
  std::memcpy(&inventory_raw[material_offset], &material, sizeof(material));
  if (stored_pet_slot)
    std::memcpy(&creature_raw[pet_offset], &pet, sizeof(pet));
  if (result) {
    std::memcpy(result->material_after, &material, sizeof(material));
    std::memcpy(result->pet_after, &pet, sizeof(pet));
  }
  return true;
}


bool JournalValid(const Journal& journal) {
  uint8_t hash[32];
  std::string inventory_raw, creature_raw, saved_inventory, saved_creature;
  return journal.phase <= 2 && ValidRequest(journal.request) &&
         journal.request.operation == kApply && ImagesHash(journal, hash) &&
         !std::memcmp(hash, journal.image_sha, 32) &&
         Transform(journal.request,
                   journal.pre_inventory,
                   journal.pre_creature,
                   inventory_raw,
                   creature_raw,
                   0) &&
         Decode(journal.post_inventory,
                oldsrv::config::kMainInventoryPrimaryItemCount,
                saved_inventory) &&
         Decode(journal.post_creature, kCreaturePersistenceRows, saved_creature) &&
         inventory_raw == saved_inventory && creature_raw == saved_creature;
}


bool ReadJournal(
    Connection& connection, int group, uint32_t character, uint64_t token, Journal& journal) {
  unsigned account = 0;
  uint8_t sha[32] = {}, wanted[32] = {};
  Request key = {};
  key.server_group = group;
  key.charac_no = character;
  key.token = token;
  if (!connection.same() ||
      !Query(connection.db,
             "SELECT request,payload_sha,pre_inventory,post_inventory,pre_creature,"
             "post_creature,images_sha,phase,account_id FROM " +
                 std::string(journal_table) + " WHERE " + Key(key) + " LIMIT 2",
             9) ||
      connection.db->get_n_rows() != 1 || !connection.db->fetch() ||
      connection.db->get_binary_length(0) != sizeof(Request) ||
      !connection.db->get_binary(0, &journal.request, sizeof(Request)) ||
      connection.db->get_binary_length(1) != 32 || !connection.db->get_binary(1, sha, 32) ||
      !Bytes(connection.db, 2, journal.pre_inventory, 32768) ||
      !Bytes(connection.db, 3, journal.post_inventory, 32768) ||
      !Bytes(connection.db, 4, journal.pre_creature, 32768) ||
      !Bytes(connection.db, 5, journal.post_creature, 32768) ||
      connection.db->get_binary_length(6) != 32 ||
      !connection.db->get_binary(6, journal.image_sha, 32) ||
      !connection.db->get_uint(7, journal.phase) || !connection.db->get_uint(8, account) ||
      account != journal.request.account_id || journal.request.server_group != group ||
      journal.request.charac_no != character || journal.request.token != token ||
      !Hash(&journal.request, sizeof(Request), wanted) || std::memcmp(sha, wanted, 32) ||
      !JournalValid(journal))
    return false;
  return connection.same();
}


bool ReadInventory(Connection& connection,
                   uint32_t character,
                   std::string& inventory,
                   std::string& creature) {
  return connection.same() &&
         Query(connection.db,
               "SELECT inventory,creature FROM inventory WHERE charac_no=" + N(character) +
                   " LIMIT 2",
               2) &&
         connection.db->get_n_rows() == 1 && connection.db->fetch() &&
         Bytes(connection.db, 0, inventory, 32768) && Bytes(connection.db, 1, creature, 32768) &&
         connection.same();
}


bool ReadPet(Connection& connection, const Request& request, uint32_t& item) {
  Inven_Item before;
  std::memcpy(&before, request.pet_before, sizeof(before));
  return connection.same() &&
         Query(connection.db,
               "SELECT it_id FROM creature_items WHERE ui_id=" + N(before.get_add_info()) +
                   " AND charac_no=" + N(request.charac_no) + " AND slot=" + N(request.pet_slot) +
                   " AND creature_type=1 AND item_lock_key=0 LIMIT 2",
               1) &&
         connection.db->get_n_rows() == 1 && connection.db->fetch() &&
         connection.db->get_uint(0, item) && connection.same();
}


bool Recover(Connection& connection, Journal& journal) {
  const Request& request = journal.request;
  gm_web_job_legacy::WriteGuard gm_guard;
  if (!gm_guard.AcquireForCharacter(request.server_group, request.charac_no) ||
      !gm_guard.CoversDatabase(connection.db) ||
      (gm_web_job_legacy::Enabled() && gm_guard.BoundRoute().member != request.account_id))
    return false;
  std::string inventory, creature;
  uint32_t pet = 0;
  Inven_Item source;
  std::memcpy(&source, request.pet_before, sizeof(source));
  if (!ReadInventory(connection, request.charac_no, inventory, creature) ||
      !ReadPet(connection, request, pet))
    return false;
  if (journal.phase == 0) {
    const bool known_inventory =
        inventory == journal.pre_inventory || inventory == journal.post_inventory;
    const bool known_creature =
        creature == journal.pre_creature || creature == journal.post_creature;
    if (!known_inventory || !known_creature)
      return false;
    if (inventory != journal.post_inventory || creature != journal.post_creature) {
      // The complete immutable InnoDB journal has committed before either MyISAM write.
      if (!StageImages(connection, journal) ||
          !Sql(connection.db,
               "UPDATE inventory SET "
               "inventory=@cn12_pet_post_inventory,creature=@cn12_pet_post_creature "
               "WHERE charac_no=" +
                   N(request.charac_no) + " AND inventory=@cn12_pet_" +
                   (inventory == journal.pre_inventory ? std::string("pre_inventory")
                                                       : std::string("post_inventory")) +
                   " AND creature=@cn12_pet_" +
                   (creature == journal.pre_creature ? std::string("pre_creature")
                                                     : std::string("post_creature")) +
                   " AND " + connection.guard()) ||
          !connection.same())
        return false;
    }
    if (!ReadInventory(connection, request.charac_no, inventory, creature) ||
        inventory != journal.post_inventory || creature != journal.post_creature)
      return false;
    if (pet == static_cast<uint32_t>(source.item_id_)) {
      if (!Sql(connection.db,
               "UPDATE creature_items SET it_id=" + N(request.target_item) + " WHERE ui_id=" +
                   N(source.get_add_info()) + " AND charac_no=" + N(request.charac_no) +
                   " AND slot=" + N(request.pet_slot) + " AND it_id=" + N(source.item_id_) +
                   " AND creature_type=1 AND item_lock_key=0 AND " + connection.guard()) ||
          !connection.same())
        return false;
    } else if (pet != request.target_item)
      return false;
    if (!ReadPet(connection, request, pet) || pet != request.target_item)
      return false;
    Transaction transaction(connection);
    if (!transaction.begin() ||
        !Sql(connection.db,
             "UPDATE " + std::string(journal_table) + " SET phase=1,updated_at=NOW() WHERE " +
                 Key(request) + " AND phase=0 AND " + connection.guard()) ||
        !transaction.commit())
      return false;
    Journal saved;
    if (!ReadJournal(connection, request.server_group, request.charac_no, request.token, saved) ||
        saved.phase != 1)
      return false;
    journal = saved;
  } else if (inventory != journal.post_inventory || creature != journal.post_creature ||
             pet != request.target_item)
    return false;
  return gm_guard.Finish(true);
}


bool Finalize(Connection& connection, const Request& request) {
  State state;
  bool found = false;
  Journal journal;
  if (!ReadState(connection, request.server_group, request.charac_no, state, found) || !found ||
      state.account != request.account_id ||
      !ReadJournal(connection, request.server_group, request.charac_no, request.token, journal) ||
      journal.phase < 1)
    return false;
  Request canonical = request;
  canonical.operation = kApply;
  if (std::memcmp(&canonical, &journal.request, sizeof(canonical)))
    return false;
  if (!state.pending && journal.phase == 2)
    return true;
  if (state.pending != request.token || journal.phase != 1 || !Recover(connection, journal))
    return false;
  Transaction transaction(connection);
  if (!transaction.begin() ||
      !Sql(connection.db,
           "UPDATE " + std::string(state_table) +
               " SET pending_token=NULL,updated_at=NOW() WHERE " +
               CharacterKey(request.server_group, request.charac_no) +
               " AND account_id=" + N(request.account_id) +
               " AND pending_token=" + N(request.token) + " AND " + connection.guard()) ||
      !Sql(connection.db,
           "UPDATE " + std::string(journal_table) + " SET phase=2,updated_at=NOW() WHERE " +
               Key(request) + " AND phase=1 AND " + connection.guard()) ||
      !transaction.commit())
    return false;
  return ReadState(connection, request.server_group, request.charac_no, state, found) && found &&
         !state.pending &&
         ReadJournal(connection, request.server_group, request.charac_no, request.token, journal) &&
         journal.phase == 2;
}


#ifndef CREATURE_GROWTH_DB_CORE_TEST


MySQL* Handle(int index, int group) {
  DBMgr* const manager = GlobalData::s_db_mgr;
  if (!manager || group < 0 || group >= 18)
    return 0;
  if (DBMgr::IsFeatureDBThreadContext())
    return manager->GetDBHandle(static_cast<ENUM_DB_HANDLE_IDX>(index),
                                static_cast<ENUM_SERVER_GROUP>(group));
  return manager->GetDBHandleExact(static_cast<ENUM_DB_HANDLE_IDX>(index),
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
  void* const bytes = guard.GetInBufferUntyped(sizeof(result));
  if (!bytes)
    return false;
  std::memcpy(bytes, &result, sizeof(result));
  return queues->put(MsgQueueMgr::DISPATCH_Q, guard) == 1;
}


#endif

} // namespace


bool ValidRequest(const Request& request) {
  if (request.magic != kMagic || request.version != kVersion || !request.token ||
      request.user_idx < 0 || request.server_group < 0 || request.server_group >= 18 ||
      !request.unique_id || !request.account_id || !request.charac_no ||
      request.charac_no > INT_MAX || !request.login_tick || request.operation < kLoad ||
      request.operation > kFinalize)
    return false;
  if (request.operation == kLoad) {
    const uint8_t zero[kNativeItemBytes] = {};
    return !request.material_slot && !request.pet_slot && !request.count && !request.target_item &&
           !std::memcmp(request.material_before, zero, sizeof(zero)) &&
           !std::memcmp(request.pet_before, zero, sizeof(zero));
  }
  if (request.material_slot >= oldsrv::config::kMainInventoryPrimaryItemCount ||
      request.pet_slot >= oldsrv::config::kCreatureInventoryEquipmentFirst || !request.count ||
      !request.target_item)
    return false;
  Inven_Item material, pet;
  std::memcpy(&material, request.material_before, sizeof(material));
  std::memcpy(&pet, request.pet_before, sizeof(pet));
  const creature_growth::Rule* const rule =
      creature_growth::FindRule(creature_growth::kMaterial, pet.item_id_);
  return rule && material.item_id_ == creature_growth::kMaterial &&
         material.get_add_info() >= static_cast<int>(request.count) && pet.item_category_ == 5 &&
         pet.get_add_info() > 0 && rule->count == request.count &&
         creature_growth::TargetAllowed(*rule, request.target_item);
}


bool ValidateFenceEnvelope(const unsigned char* bytes, uint32_t size) {
  if (!bytes || size != 8u + sizeof(Request))
    return false;
  int32_t signal = 0, user = -1;
  Request request;
  std::memcpy(&signal, bytes, 4);
  std::memcpy(&user, bytes + 4, 4);
  std::memcpy(&request, bytes + 8, sizeof(request));
  return signal == kSignal && user == request.user_idx && ValidRequest(request);
}


bool ProcessCore(MySQL* identity, MySQL* database, const Request& request, Result& result) {
  result = Result();
  result.request = request;
  result.code = kInvalid;
  if (!ValidRequest(request))
    return true;
  if (!Identity(identity, request.charac_no, request.account_id)) {
    result.code = kDatabaseFailure;
    return true;
  }
  const int schema = Schema(database);
  if (schema <= 0) {
    result.code =
        schema == 0 ? (request.operation == kLoad ? kSuccess : kNotInstalled) : kDatabaseFailure;
    return true;
  }
  Connection connection(database);
  if (!connection.pin()) {
    result.code = kDatabaseFailure;
    return true;
  }
  CharacterLock lock(connection, request.server_group, request.charac_no);
  if (!lock.acquire()) {
    result.code = kRecoveryPending;
    return true;
  }
  State state;
  bool found = false;
  Journal journal;
  if (!ReadState(connection, request.server_group, request.charac_no, state, found) ||
      (found && state.account != request.account_id)) {
    result.code = kDatabaseFailure;
    return true;
  }
  if (request.operation == kLoad) {
    if (found && state.pending) {
      if (!ReadJournal(
              connection, request.server_group, request.charac_no, state.pending, journal) ||
          !Recover(connection, journal) || !Finalize(connection, journal.request)) {
        result.code = kRecoveryPending;
        return true;
      }
    }
    result.code = kSuccess;
    return true;
  }
  if (request.operation == kFinalize) {
    result.code = Finalize(connection, request) ? kSuccess : kRecoveryPending;
    return true;
  }
  if (found && state.pending) {
    if (state.pending != request.token ||
        !ReadJournal(connection, request.server_group, request.charac_no, request.token, journal)) {
      result.code = kRecoveryPending;
      return true;
    }
    if (std::memcmp(&journal.request, &request, sizeof(request))) {
      result.code = kDatabaseFailure;
      return true;
    }
  } else {
    unsigned long long existing = 0;
    if (!Query(database,
               "SELECT COUNT(*) FROM " + std::string(journal_table) + " WHERE " + Key(request),
               1) ||
        database->get_n_rows() != 1 || !database->fetch() ||
        !database->get_ulonglong(0, existing) || existing > 1 || !connection.same()) {
      result.code = kDatabaseFailure;
      return true;
    }
    if (existing) {
      if (!ReadJournal(
              connection, request.server_group, request.charac_no, request.token, journal) ||
          journal.phase != 2 || std::memcmp(&journal.request, &request, sizeof(request))) {
        result.code = kDatabaseFailure;
        return true;
      }
      std::string inventory_raw, creature_raw;
      if (!Transform(journal.request,
                     journal.pre_inventory,
                     journal.pre_creature,
                     inventory_raw,
                     creature_raw,
                     &result)) {
        result.code = kDatabaseFailure;
        return true;
      }
      result.code = kSuccess;
      return true;
    }
    if (!carry_gold_db::CanSaveMoneySnapshot(request.server_group, request.charac_no)) {
      result.code = kRecoveryPending;
      return true;
    }
    journal.request = request;
    uint32_t pet = 0;
    std::string inventory_raw, creature_raw;
    uint8_t payload_sha[32];
    if (!ReadInventory(
            connection, request.charac_no, journal.pre_inventory, journal.pre_creature) ||
        !ReadPet(connection, request, pet)) {
      result.code = kDatabaseFailure;
      return true;
    }
    Inven_Item source;
    std::memcpy(&source, request.pet_before, sizeof(source));
    if (pet != static_cast<uint32_t>(source.item_id_) || !Transform(request,
                                                                    journal.pre_inventory,
                                                                    journal.pre_creature,
                                                                    inventory_raw,
                                                                    creature_raw,
                                                                    &result)) {
      result.code = kConflict;
      return true;
    }
    if (!Encode(inventory_raw, journal.pre_inventory, journal.post_inventory) ||
        !Encode(creature_raw, journal.pre_creature, journal.post_creature) ||
        !ImagesHash(journal, journal.image_sha) || !Hash(&request, sizeof(request), payload_sha)) {
      result.code = kDatabaseFailure;
      return true;
    }
    if (!StageImages(connection, journal)) {
      result.code = kDatabaseFailure;
      return true;
    }
    Transaction transaction(connection);
    if (!transaction.begin() ||
        !Sql(database,
             "INSERT IGNORE INTO " + std::string(state_table) +
                 "(server_group,charac_no,account_id,pending_token,schema_version,updated_at) "
                 "VALUES(" +
                 N(request.server_group) + "," + N(request.charac_no) + "," +
                 N(request.account_id) + ",NULL,1,NOW())") ||
        !ReadState(connection, request.server_group, request.charac_no, state, found, true) ||
        !found || state.pending || state.account != request.account_id) {
      result.code = kRecoveryPending;
      return true;
    }
    const std::string sql =
        "INSERT INTO " + std::string(journal_table) +
        "(server_group,charac_no,operation_token,account_id,request,payload_sha,pre_inventory,post_"
        "inventory,pre_creature,"
        "post_creature,images_sha,phase,created_at,updated_at) SELECT " +
        N(request.server_group) + "," + N(request.charac_no) + "," + N(request.token) + "," +
        N(request.account_id) + ",UNHEX('" + Hex(&request, sizeof(request)) + "'),UNHEX('" +
        Hex(payload_sha, 32) +
        "'),@cn12_pet_pre_inventory,@cn12_pet_post_inventory,@cn12_pet_pre_creature,"
        "@cn12_pet_post_creature,UNHEX('" +
        Hex(journal.image_sha, 32) + "'),0,NOW(),NOW() FROM DUAL WHERE " + connection.guard();
    if (!Sql(database, sql) || database->getAffectedRowCount() != 1 ||
        !Sql(database,
             "UPDATE " + std::string(state_table) + " SET pending_token=" + N(request.token) +
                 ",updated_at=NOW() WHERE " +
                 CharacterKey(request.server_group, request.charac_no) + " AND account_id=" +
                 N(request.account_id) + " AND pending_token IS NULL AND " + connection.guard()) ||
        database->getAffectedRowCount() != 1 || !transaction.commit()) {
      result.code = kRecoveryPending;
      return true;
    }
    if (!ReadJournal(connection, request.server_group, request.charac_no, request.token, journal)) {
      result.code = kRecoveryPending;
      return true;
    }
  }
  if (!Recover(connection, journal)) {
    result.code = kRecoveryPending;
    return true;
  }
  std::string inventory_raw, creature_raw;
  if (!Transform(journal.request,
                 journal.pre_inventory,
                 journal.pre_creature,
                 inventory_raw,
                 creature_raw,
                 &result)) {
    result.code = kRecoveryPending;
    return true;
  }
  result.code = kSuccess;
  return true;
}


#ifndef CREATURE_GROWTH_DB_CORE_TEST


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
  void* const bytes = target.GetInBufferUntyped(sizeof(request));
  if (!bytes)
    return false;
  std::memcpy(bytes, &request, sizeof(request));
  return legacy_feature_fence::QueueAfterLegacy(
      static_cast<legacy_feature_fence::FenceKind>(kFenceKind), target);
}


bool RecoverPendingForCharacter(int group, uint32_t character) {
  if (group < 0 || group >= 18 || !character || character > INT_MAX)
    return false;
  MySQL* const database = Handle(3, group);
  const int schema = Schema(database);
  if (!schema)
    return true;
  if (schema < 0)
    return false;
  Connection connection(database);
  if (!connection.pin())
    return false;
  CharacterLock lock(connection, group, character);
  State state;
  bool found = false;
  if (!lock.acquire() || !ReadState(connection, group, character, state, found))
    return false;
  if (!found || !state.pending)
    return true;
  Journal journal;
  return Identity(Handle(2, group), character, state.account) &&
         ReadJournal(connection, group, character, state.pending, journal) &&
         Recover(connection, journal) && Finalize(connection, journal.request);
}


bool CanSaveInventorySnapshot(int group, uint32_t character) {
  if (group < 0 || group >= 18 || !character || character > INT_MAX)
    return false;
  MySQL* const database = Handle(3, group);
  const int schema = Schema(database);
  if (!schema)
    return true;
  if (schema < 0)
    return false;
  Connection connection(database);
  State state;
  bool found = false;
  return connection.pin() && ReadState(connection, group, character, state, found) &&
         (!found || !state.pending);
}


bool Database::dispatch(int signal, int user_idx, Stream* stream) {
  if (signal != kSignal || !stream || stream->length() != static_cast<int>(sizeof(Request)))
    return false;
  Request request;
  if (!stream->get_binary(&request, sizeof(request)) || stream->length() != 0)
    return false;
  if (request.user_idx != user_idx || !ValidRequest(request))
    return false;
  Result result;
  if (!ProcessCore(
          Handle(2, request.server_group), Handle(3, request.server_group), request, result))
    return false;
  return PutResult(result);
}


int Reply::dispatch_sig(CUser* user, char* bytes, int size) {
  if (!bytes || size != static_cast<int>(sizeof(Result)))
    return -1;
  Result result;
  std::memcpy(&result, bytes, sizeof(result));
  if (!ValidRequest(result.request) || result.code > kNotInstalled)
    return -1;
  creature_growth::OnDatabaseResult(user, result);
  return 0;
}


#endif

} // namespace creature_growth_db
