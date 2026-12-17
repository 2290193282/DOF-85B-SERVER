#include "old_game/progression/quest/gm_web_job/native_guid_helper.h"

#include "common/manager/db_mgr.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_data.h"
#include "common/manager/system_time.h"
#include "core/config/env/environment.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "old_data/db/core/mysql.h"
#include "old_data/db/core/db_types.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_data/PVF/etc/equipment_growth.h"

#include <climits>
#include <cstdio>
#include <cstring>

namespace gm_web_job_guid {
namespace {
gm_web_job_db::Configuration configuration;
Gate* gate = 0;
bool configured = false;


bool Nonzero(const void* data, size_t size) {
  const uint8_t* bytes = static_cast<const uint8_t*>(data);
  for (size_t i = 0; i < size; ++i)
    if (bytes[i])
      return true;
  return false;
}


Digest Copy(const uint8_t* bytes) {
  Digest result;
  std::memcpy(result.bytes, bytes, 32u);
  return result;
}


std::string Number(uint64_t value) {
  char bytes[32];
  std::snprintf(bytes, sizeof(bytes), "%llu", static_cast<unsigned long long>(value));
  return bytes;
}


std::string Literal(const void* data, size_t size = 32u) {
  const uint8_t* bytes = static_cast<const uint8_t*>(data);
  const char digits[] = "0123456789abcdef";
  std::string result = "UNHEX('";
  for (size_t i = 0; i < size; ++i) {
    result += digits[bytes[i] >> 4];
    result += digits[bytes[i] & 15u];
  }
  return result + "')";
}


bool Sql(MySQL* database, const std::string& query) {
  return database && query.size() < 24576u && database->set_query("%s", query.c_str()) &&
         database->exec_redacted();
}


bool Columns(MySQL* database, int count) {
  return database && database->is_valid_col(count - 1) && !database->is_valid_col(count);
}


bool Scalar(MySQL* database, const std::string& query, uint64_t& value) {
  unsigned long long result = 0;
  if (!Sql(database, query) || !Columns(database, 1) || database->get_n_rows() != 1 ||
      !database->fetch() || !database->get_ulonglong(0, result))
    return false;
  value = result;
  return true;
}


void Integer(Bytes& bytes, uint64_t value, unsigned count) {
  for (unsigned i = 0; i < count; ++i)
    bytes.push_back((value >> (8u * i)) & 255u);
}


bool Proof(const Digest& snapshot, Digest& result) {
  const char tag[] = "CN12-GM-NATIVE-ITEM-SQL-RECEIPT-V1";
  Bytes bytes(tag, tag + sizeof(tag) - 1u);
  bytes.insert(bytes.end(), snapshot.bytes, snapshot.bytes + 32u);
  return Hash(bytes, result);
}


bool RuleEqual(const AchievementItemRule& left, const AchievementItemRule& right) {
  Digest a, b;
  return gm_achievement_db::ItemRuleHash(left, a) && gm_achievement_db::ItemRuleHash(right, b) &&
         a == b;
}


bool ItemLegal(const AchievementItemRule& rule,
               uint16_t purpose,
               uint32_t seconds,
               const Bytes& item) {
  if (item.size() != kItemBytes || !seconds || seconds > INT_MAX || rule.stackable || rule.avatar ||
      rule.creature || rule.growth || rule.package)
    return false;
  uint32_t id = 0;
  std::memcpy(&id, &item[offsetof(Inven_Item, item_id_)], sizeof(id));
  if (id != rule.item_id || item[offsetof(Inven_Item, seal_or_state_)] > 1u)
    return false;
  if (AchievementItemNeedsGuid(rule) &&
      !Nonzero(&item[offsetof(Inven_Item, globally_unique_id_)], 10u))
    return false;
  if (purpose != kOrdinaryEquipment) {
    const Bytes guid = AchievementItemNeedsGuid(rule)
                           ? Bytes(item.begin() + offsetof(Inven_Item, globally_unique_id_),
                                   item.begin() + offsetof(Inven_Item, globally_unique_id_) + 10u)
                           : Bytes();
    Bytes expected;
    return ProjectAchievementItem(rule, seconds, guid, expected) == kReady && expected == item;
  }
  // Ordinary quality is the native opaque i32 rand(0) result, never a count
  // or a hash projection. Every byte is later recovered from this snapshot.
  return purpose == kOrdinaryEquipment && item[offsetof(Inven_Item, item_category_)] != 5u &&
         item[offsetof(Inven_Item, item_category_)] != 8u;
}


bool Schema(MySQL* database) {
  uint64_t count = 0;
  return Scalar(
             database,
             "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() AND table_name='cn12_gm_native_item_snapshot' AND engine='InnoDB'",
             count) &&
         count == 1u &&
         Scalar(
             database,
             "SELECT COUNT(*) FROM information_schema.columns WHERE table_schema=DATABASE() AND table_name='cn12_gm_native_item_snapshot' AND is_nullable='NO' AND ((column_name IN('business_key','item_rule_hash','snapshot_hash','proof_hash') AND data_type='binary' AND character_maximum_length=32) OR (column_name='full_item' AND data_type='binary' AND character_maximum_length=61))",
             count) &&
         count == 5u &&
         Scalar(
             database,
             "SELECT COUNT(*) FROM (SELECT INDEX_NAME FROM information_schema.statistics WHERE table_schema=DATABASE() AND table_name='cn12_gm_native_item_snapshot' AND non_unique=0 GROUP BY index_name HAVING GROUP_CONCAT(column_name ORDER BY seq_in_index)='business_key' AND SUM(sub_part IS NOT NULL)=0) native_item_key",
             count) &&
         count == 1u &&
         Scalar(
             database,
             "SELECT COUNT(*) FROM (SELECT INDEX_NAME FROM information_schema.statistics WHERE table_schema=DATABASE() AND table_name='cn12_gm_native_item_snapshot' AND non_unique=0 GROUP BY index_name HAVING GROUP_CONCAT(column_name ORDER BY seq_in_index)='native_guid' AND SUM(sub_part IS NOT NULL)=0) native_item_guid",
             count) &&
         count == 1u;
}


Result Read(MySQL* database, const Message& request, Snapshot& output) {
  const Identity id = gm_reward_db::DecodeIdentity(request.current);
  if (!Sql(
          database,
          "SELECT authenticated_uid,m_id,charac_no,server_group,purpose,item_rule_hash,captured_seconds,full_item,snapshot_hash,proof_hash,native_guid FROM cn12_gm_native_item_snapshot WHERE business_key=" +
              Literal(request.business_key) + " LIMIT 2") ||
      !Columns(database, 11))
    return kRetry;
  if (!database->get_n_rows())
    return kNoPending;
  if (database->get_n_rows() != 1 || !database->fetch())
    return kInvalid;
  const uint64_t expected[] = {id.authenticated_uid,
                               id.member_id,
                               id.character_no,
                               static_cast<uint64_t>(id.server_group),
                               request.purpose};
  for (unsigned column = 0; column < 5u; ++column) {
    unsigned long long value = 0;
    if (!database->get_ulonglong(column, value) || value != expected[column])
      return kIdentityMismatch;
  }
  Snapshot snapshot;
  snapshot.business_key = Copy(request.business_key);
  unsigned seconds = 0;
  if (database->get_binary_length(5) != 32 ||
      !database->get_binary(5, snapshot.item_rule_hash.bytes, 32u) ||
      snapshot.item_rule_hash != Copy(request.item_rule_hash) || !database->get_uint(6, seconds) ||
      !seconds || database->get_binary_length(7) != kItemBytes ||
      database->get_binary_length(8) != 32 || database->get_binary_length(9) != 32)
    return kConflict;
  snapshot.captured_seconds = seconds;
  snapshot.item.resize(kItemBytes);
  if (!database->get_binary(7, &snapshot.item[0], kItemBytes) ||
      !database->get_binary(8, snapshot.hash.bytes, 32u) ||
      !database->get_binary(9, snapshot.proof.bytes, 32u))
    return kInvalid;
  const uint8_t* native_guid = &snapshot.item[offsetof(Inven_Item, globally_unique_id_)];
  if (Nonzero(native_guid, 10u)) {
    uint8_t indexed[10];
    if (database->get_binary_length(10) != 10 || !database->get_binary(10, indexed, 10u) ||
        std::memcmp(indexed, native_guid, 10u))
      return kConflict;
  } else if (database->is_valid_data(10))
    return kConflict;
  AchievementItemRule rule;
  Digest hash, proof;
  if (!DecodeItemRule(request.item, rule) ||
      !ItemLegal(rule, request.purpose, snapshot.captured_seconds, snapshot.item) ||
      !SnapshotHash(id,
                    snapshot.business_key,
                    snapshot.item_rule_hash,
                    request.purpose,
                    snapshot.captured_seconds,
                    snapshot.item,
                    hash) ||
      hash != snapshot.hash || !Proof(hash, proof) || proof != snapshot.proof)
    return kConflict;
  output = snapshot;
  return kReady;
}


class ExactCaptureGate : public gm_achievement_db::Gate {
public:


  ExactCaptureGate(const Identity& id, const Digest& key, const Digest& rule, const Bytes& guid)
      : id_(id), key_(key), rule_(rule), guid_(guid) {
  }


  virtual bool Authorize(const Identity&, const Digest&, const Digest&, bool) const {
    return false;
  }


  virtual bool AuthorizeGuid(const Identity& id,
                             const Digest& key,
                             const Digest& rule,
                             const Bytes& guid) const {
    return SameOwner(id, id_) && key == key_ && rule == rule_ && guid == guid_;
  }


private:
  Identity id_;
  Digest key_, rule_;
  Bytes guid_;
};


Result AchievementReceipt(MySQL* database, const Message& request, Snapshot& snapshot) {
  if (request.purpose == kOrdinaryEquipment)
    return kReady;
  AchievementItemRule rule;
  if (!DecodeItemRule(request.item, rule))
    return kInvalid;
  if (!AchievementItemNeedsGuid(rule))
    return kReady;
  const Bytes guid(snapshot.item.begin() + offsetof(Inven_Item, globally_unique_id_),
                   snapshot.item.begin() + offsetof(Inven_Item, globally_unique_id_) + 10u);
  const Identity id = gm_reward_db::DecodeIdentity(request.current);
  ExactCaptureGate authority(id, snapshot.business_key, snapshot.item_rule_hash, guid);
  AchievementGuidReservation receipt;
  const Result result = gm_achievement_db::ReserveGuid(
      database, id, snapshot.business_key, rule, guid, authority, receipt);
  if (result != kReady || !gm_achievement_db::GuidReceipt(database, id, receipt))
    return result == kReady ? kRetry : result;
  snapshot.achievement_guid_proof = receipt.durable_proof;
  return kReady;
}


bool Send(const Message& message, MsgQueueMgr::QUEUE_IDX queue) {
  if (!GlobalData::s_stream_pool || !GlobalData::msgq_mgr())
    return false;
  CStreamGuard stream(GlobalData::s_stream_pool->Acquire("gm_native_guid", 0), true);
  if (!stream.Get())
    return false;
  stream << static_cast<int>(kSignal);
  stream << message.current.routing_user;
  return stream.put_binary(const_cast<Message*>(&message), sizeof(message)) == 1 &&
         GlobalData::msgq_mgr()->put(queue, stream) == 1;
}


} // namespace


Snapshot::Snapshot() : captured_seconds(0) {
}


Gate::~Gate() {
}


GuidReservationAuthority::~GuidReservationAuthority() {
}


bool EncodeItemRule(const AchievementItemRule& rule, ItemRuleWire& output) {
  ItemRuleWire value = {};
  value.item_id = rule.item_id;
  value.add_info = rule.add_info;
  value.flags = (rule.stackable ? 1u : 0u) | (rule.avatar ? 2u : 0u) | (rule.creature ? 4u : 0u) |
                (rule.growth ? 8u : 0u) | (rule.package ? 16u : 0u);
  value.native_type = rule.native_type;
  value.attach_type = rule.attach_type;
  value.period_after_unsealing = rule.period_after_unsealing;
  value.usable_days = rule.usable_days;
  value.expiration_time = rule.expiration_time;
  value.maximum_endurance = rule.maximum_endurance;
  value.trade_limit_count = rule.trade_limit_count;
  AchievementItemRule verified;
  if (!DecodeItemRule(value, verified) || !RuleEqual(rule, verified))
    return false;
  output = value;
  return true;
}


bool DecodeItemRule(const ItemRuleWire& wire, AchievementItemRule& output) {
  if (!wire.item_id || wire.item_id > INT_MAX || wire.add_info <= 0 || wire.flags > 31u ||
      Nonzero(wire.reserved, sizeof(wire.reserved)) || wire.native_type < 0 ||
      wire.native_type > 255 || wire.usable_days < 0 || wire.expiration_time < 0 ||
      wire.maximum_endurance < 0 || wire.maximum_endurance > 65535 || wire.trade_limit_count < 0 ||
      wire.trade_limit_count > 7)
    return false;
  AchievementItemRule rule;
  rule.item_id = wire.item_id;
  rule.add_info = wire.add_info;
  rule.stackable = (wire.flags & 1u) != 0;
  rule.avatar = (wire.flags & 2u) != 0;
  rule.creature = (wire.flags & 4u) != 0;
  rule.growth = (wire.flags & 8u) != 0;
  rule.package = (wire.flags & 16u) != 0;
  rule.native_type = wire.native_type;
  rule.attach_type = wire.attach_type;
  rule.period_after_unsealing = wire.period_after_unsealing;
  rule.usable_days = wire.usable_days;
  rule.expiration_time = wire.expiration_time;
  rule.maximum_endurance = wire.maximum_endurance;
  rule.trade_limit_count = wire.trade_limit_count;
  output = rule;
  return true;
}


bool SnapshotHash(const Identity& owner,
                  const Digest& business,
                  const Digest& item_rule,
                  uint16_t purpose,
                  uint32_t seconds,
                  const Bytes& item,
                  Digest& output) {
  if (!ValidIdentity(owner) || item.size() != kItemBytes || !seconds)
    return false;
  const char tag[] = "CN12-GM-NATIVE-ITEM-SNAPSHOT-V1";
  Bytes bytes(tag, tag + sizeof(tag) - 1u);
  Integer(bytes, owner.authenticated_uid, 8u);
  Integer(bytes, owner.member_id, 4u);
  Integer(bytes, owner.character_no, 4u);
  Integer(bytes, owner.server_group, 4u);
  Integer(bytes, purpose, 2u);
  Integer(bytes, seconds, 4u);
  bytes.insert(bytes.end(), business.bytes, business.bytes + 32u);
  bytes.insert(bytes.end(), item_rule.bytes, item_rule.bytes + 32u);
  bytes.insert(bytes.end(), item.begin(), item.end());
  return Hash(bytes, output);
}


bool OrdinaryBusinessKey(
    const Digest& entitlement, uint32_t source, uint32_t instance, uint32_t item, Digest& output) {
  if (!Nonzero(entitlement.bytes, 32u) || !item || item > INT_MAX)
    return false;
  const char tag[] = "CN12-GM-ORDINARY-EQUIPMENT-V1";
  Bytes bytes(tag, tag + sizeof(tag) - 1u);
  bytes.insert(bytes.end(), entitlement.bytes, entitlement.bytes + 32u);
  Integer(bytes, source, 4u);
  Integer(bytes, instance, 4u);
  Integer(bytes, item, 4u);
  return Hash(bytes, output);
}


bool ValidMessage(const Message& message, bool reply) {
  if (message.magic != kMagic || message.version != kVersion ||
      (message.operation != kLookup && message.operation != kReserve) || message.reserved ||
      !message.nonce || !ValidIdentity(gm_reward_db::DecodeIdentity(message.current)) ||
      !Nonzero(message.job_key, 32u) || !Nonzero(message.request_hash, 32u) ||
      !Nonzero(message.business_key, 32u) || !Nonzero(message.item_rule_hash, 32u) ||
      (message.purpose != kOrdinaryEquipment && message.purpose != kPersonalEquipment &&
       message.purpose != kChapterEquipment))
    return false;
  AchievementItemRule rule;
  Digest hash;
  if (!DecodeItemRule(message.item, rule) || !gm_achievement_db::ItemRuleHash(rule, hash) ||
      hash != Copy(message.item_rule_hash) || rule.stackable || rule.avatar || rule.creature ||
      rule.growth || rule.package)
    return false;
  if (reply && (message.result < kReady + 1u || message.result > kReleased + 1u))
    return false;
  if (!reply && message.result)
    return false;
  const bool image = reply ? message.result == kReady + 1u : message.operation == kReserve;
  if (!image)
    return !message.captured_seconds && !Nonzero(message.full_item, kItemBytes) &&
           !Nonzero(message.snapshot_hash, 32u) && !Nonzero(message.durable_proof, 32u) &&
           !Nonzero(message.achievement_guid_proof, 32u);
  Bytes item(message.full_item, message.full_item + kItemBytes);
  Digest snapshot;
  if (!ItemLegal(rule, message.purpose, message.captured_seconds, item) ||
      !SnapshotHash(gm_reward_db::DecodeIdentity(message.current),
                    Copy(message.business_key),
                    hash,
                    message.purpose,
                    message.captured_seconds,
                    item,
                    snapshot) ||
      snapshot != Copy(message.snapshot_hash))
    return false;
  if (!reply)
    return !Nonzero(message.durable_proof, 32u) && !Nonzero(message.achievement_guid_proof, 32u);
  Digest proof;
  if (!Proof(snapshot, proof) || proof != Copy(message.durable_proof))
    return false;
  return message.purpose == kOrdinaryEquipment || !AchievementItemNeedsGuid(rule) ||
         Nonzero(message.achievement_guid_proof, 32u);
}


Result CaptureNativeItem(const AchievementItemRule& rule, uint16_t purpose, Snapshot& output) {
  if (rule.stackable || rule.avatar || rule.creature || rule.growth || rule.package ||
      !G_CDataManager() || !G_CEnvironment() || !GlobalData::system_time())
    return kUnsupported;
  CItem* prototype = G_CDataManager()->find_item(rule.item_id);
  if (!prototype || !prototype->vtable_ || !prototype->vtable_->get_item_type ||
      prototype->vtable_->get_item_type(prototype) != 22 || prototype->is_stackable() ||
      !prototype->vtable_->make_item || !prototype->vtable_->is_avatar_item ||
      !prototype->vtable_->is_creature_item || prototype->vtable_->is_avatar_item(prototype) ||
      prototype->vtable_->is_creature_item(prototype) || prototype->isCerashopPackageItem())
    return kUnsupported;
  equipment_growth::PrototypeIdentity growth;
  if (equipment_growth::FindPrototype(rule.item_id, &growth))
    return kUnsupported;
  const CEquipItem* equipment = static_cast<const CEquipItem*>(prototype);
  if (equipment->GetItemType() != rule.native_type ||
      prototype->GetAttachType() != rule.attach_type ||
      prototype->vtable_->period_after_unsealing(prototype) != rule.period_after_unsealing ||
      prototype->getUsablePeriod() != rule.usable_days ||
      prototype->getExpirationDate() != rule.expiration_time ||
      equipment->maximum_endurance_ != rule.maximum_endurance)
    return kConflict;
  Inven_Item item;
  std::memset(&item, 0, sizeof(item));
  const int seconds = GlobalData::system_time()->getCurSec();
  if (seconds <= 0)
    return kUnsupported;
  prototype->vtable_->make_item(prototype, item);
  item.item_id_ = rule.item_id;
  if (purpose != kOrdinaryEquipment)
    item.set_add_info(rule.add_info); // Original achievement normal override, not ordinary quality.
  Snapshot snapshot = output;
  snapshot.captured_seconds = seconds;
  const uint8_t* raw = reinterpret_cast<const uint8_t*>(&item);
  snapshot.item.assign(raw, raw + sizeof(item));
  if (!ItemLegal(rule, purpose, snapshot.captured_seconds, snapshot.item))
    return kUnsupported;
  output = snapshot;
  return kReady;
}


bool Configure(const gm_web_job_db::Configuration& input, bool registry_verified, Gate& authority) {
  if (configured || !registry_verified || !input.explicit_authenticated_self_policy ||
      !input.registry_781_verified || !input.immutable_request_schema_verified)
    return false;
  configuration = input;
  gate = &authority;
  configured = true;
  return true;
}


bool Queue(const Message& message) {
  return configured && gate && ValidMessage(message, false) &&
         gate->AuthorizeGuidRequest(message) && Send(message, MsgQueueMgr::FEATURE_DB_Q);
}


Result Execute(MySQL* database, const Message& request, Snapshot& output) {
  if (!configured || !gate || !DBMgr::IsFeatureDBThreadContext() || !ValidMessage(request, false) ||
      !gate->AuthorizeGuidRequest(request))
    return kUnsupported;
  const Identity id = gm_reward_db::DecodeIdentity(request.current);
  if (!GlobalData::s_db_mgr ||
      GlobalData::s_db_mgr->GetDBHandle(
          DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(id.server_group)) != database ||
      !Schema(database))
    return kUnsupported;
  gm_web_job::Request job;
  if (gm_web_job_db::ReadAndAuthorizeJob(
          database, id, Copy(request.job_key), Copy(request.request_hash), configuration, job) !=
      kReady)
    return kIdentityMismatch;
  bool transaction = false;
  uint64_t autocommit = 0;
  if (!database->QueryTransactionState(transaction) || transaction ||
      !Scalar(database, "SELECT @@autocommit", autocommit) || autocommit != 1u)
    return kRetry;
  Snapshot snapshot;
  const Result existing = Read(database, request, snapshot);
  if (existing == kReady) {
    const Result proof = AchievementReceipt(database, request, snapshot);
    if (proof == kReady)
      output = snapshot;
    return proof;
  }
  if (existing != kNoPending || request.operation == kLookup)
    return existing;
  AchievementItemRule rule;
  if (!DecodeItemRule(request.item, rule))
    return kInvalid;
  snapshot.business_key = Copy(request.business_key);
  snapshot.item_rule_hash = Copy(request.item_rule_hash);
  snapshot.captured_seconds = request.captured_seconds;
  snapshot.item.assign(request.full_item, request.full_item + kItemBytes);
  snapshot.hash = Copy(request.snapshot_hash);
  if (!Proof(snapshot.hash, snapshot.proof))
    return kInvalid;
  const uint8_t* guid = &snapshot.item[offsetof(Inven_Item, globally_unique_id_)];
  const std::string native_guid = Nonzero(guid, 10u) ? Literal(guid, 10u) : "NULL";
  (void)Sql(
      database,
      "INSERT IGNORE INTO cn12_gm_native_item_snapshot(business_key,authenticated_uid,m_id,charac_no,server_group,purpose,item_rule_hash,captured_seconds,full_item,native_guid,snapshot_hash,proof_hash,created_at) VALUES(" +
          Literal(request.business_key) + "," + Number(id.authenticated_uid) + "," +
          Number(id.member_id) + "," + Number(id.character_no) + "," + Number(id.server_group) +
          "," + Number(request.purpose) + "," + Literal(request.item_rule_hash) + "," +
          Number(snapshot.captured_seconds) + "," + Literal(&snapshot.item[0], kItemBytes) + "," +
          native_guid + "," + Literal(snapshot.hash.bytes) + "," + Literal(snapshot.proof.bytes) +
          ",NOW())");
  // A lost INSERT ACK or another owner's winner is resolved by the complete
  // persisted snapshot, never by re-drawing or overwriting a row.
  const Result stored = Read(database, request, snapshot);
  if (stored != kReady)
    return stored == kNoPending ? kConflict : stored;
  const Result receipt = AchievementReceipt(database, request, snapshot);
  if (receipt == kReady)
    output = snapshot;
  return receipt;
}


bool Database::dispatch(int signal, int user, Stream* stream) {
  Message request;
  if (signal != kSignal || !stream || stream->length() != sizeof(request) ||
      stream->get_binary(&request, sizeof(request)) != 1 || stream->length() ||
      request.current.routing_user != user || !ValidMessage(request, false))
    return false;
  MySQL* database =
      DBMgr::IsFeatureDBThreadContext() && GlobalData::s_db_mgr
          ? GlobalData::s_db_mgr->GetDBHandle(
                DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(request.current.server_group))
          : 0;
  Snapshot snapshot;
  const Result result = Execute(database, request, snapshot);
  Message reply = request;
  reply.result = result + 1u;
  std::memset(reply.full_item, 0, kItemBytes);
  reply.captured_seconds = 0;
  std::memset(reply.snapshot_hash, 0, 32u);
  std::memset(reply.durable_proof, 0, 32u);
  std::memset(reply.achievement_guid_proof, 0, 32u);
  if (result == kReady) {
    std::memcpy(reply.full_item, &snapshot.item[0], kItemBytes);
    reply.captured_seconds = snapshot.captured_seconds;
    std::memcpy(reply.snapshot_hash, snapshot.hash.bytes, 32u);
    std::memcpy(reply.durable_proof, snapshot.proof.bytes, 32u);
    std::memcpy(reply.achievement_guid_proof, snapshot.achievement_guid_proof.bytes, 32u);
  }
  return ValidMessage(reply, true) && Send(reply, MsgQueueMgr::DISPATCH_Q);
}


int Inter::dispatch_sig(CUser* user, char* bytes, int size) {
  if (!configured || !gate || !user || !bytes || size != static_cast<int>(sizeof(Message)))
    return 0;
  Message reply;
  std::memcpy(&reply, bytes, sizeof(reply));
  if (ValidMessage(reply, true))
    (void)gate->AcceptGuidReply(user, reply);
  return 0;
}


} // namespace gm_web_job_guid
