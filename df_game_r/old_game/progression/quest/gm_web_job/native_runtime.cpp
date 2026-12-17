#include "old_game/progression/quest/gm_web_job/native_runtime.h"

#include "common/manager/db_mgr.h"
#include "common/manager/global_data.h"
#include "old_data/db/core/db_types.h"
#include "old_data/db/character/gm_legacy_durability.h"
#include "old_data/db/character/gm_reward_owner/account_quest_consumer.h"
#include "old_data/db/core/mysql.h"
#include "old_data/db/character/gm_reward_owner/achievement_consumer.h"
#include "old_game/progression/quest/gm_reward_owner/achievement_projector.h"
#include "old_game/progression/quest/gm_reward_owner/completion_projector.h"
#include "old_game/economy/mail/gm_native_mail.h"
#include "old_game/economy/inventory/item.h"
#include "old_data/PVF/etc/equipment_growth.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "common/manager/data_manager.h"
#include "old_game/player/core/cuser.h"
#include "old_game/progression/quest/gm_web_job/native_session_authority.h"
#include "old_game/progression/quest/gm_web_job/native_state_projection.h"
#include "old_game/progression/quest/gm_web_job/legacy_save_ack.h"
#include "old_game/progression/quest/gm_reward_owner/native_projector.h"
#include "old_game/progression/quest/gm_reward_owner/gm_exp_gage_consumer.h"
#include "old_game/progression/quest/account_quest_owner.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"
#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "old_game/appearance/pet/creature_growth_runtime.h"
#include "old_game/appearance/avatar/avatar_emblem_mutation_runtime.h"
#include "old_game/dungeon/raid/raid_inventory_reward.h"
#include "old_game/economy/equipment/cn_rental_runtime.h"
#include "old_game/activity/reward/increase_chance_lottery_runtime.h"
#include "old_game/activity/schedule/cn12_event11/db_event363.h"
#include "old_game/activity/schedule/cn12_event11/db_event367.h"
#include "old_game/activity/schedule/cn12_event11/db_event380.h"
#include "old_game/activity/schedule/cn12_event11/db_event425.h"
#include "old_game/activity/schedule/cn12_event11/db_event433.h"
#include "old_game/activity/schedule/cn12_event11/db_ninja116_weapon.h"
#include "old_game/activity/schedule/cn12_event11/event11_mahjong_runtime.h"

#include <chrono>
#include <cstring>

namespace gm_web_job {
namespace {
using namespace gm_reward_owner;


std::string Key(const Digest& key) {
  return std::string(reinterpret_cast<const char*>(key.bytes), 32u);
}


Digest Copy(const uint8_t* bytes) {
  Digest result;
  std::memcpy(result.bytes, bytes, 32u);
  return result;
}


MySQL* Database(const Identity& id, unsigned handle) {
  return DBMgr::IsFeatureDBThreadContext() && GlobalData::s_db_mgr && id.server_group >= 0 &&
                 id.server_group < 18
             ? GlobalData::s_db_mgr->GetDBHandle(static_cast<ENUM_DB_HANDLE_IDX>(handle),
                                                 static_cast<ENUM_SERVER_GROUP>(id.server_group))
             : 0;
}


bool StorageSessionReady(MySQL* database) {
  bool transaction = false;
  unsigned long long autocommit = 0;
  if (!database || !database->QueryTransactionState(transaction) || transaction ||
      !database->set_query("SELECT @@autocommit") || !database->exec_redacted() ||
      database->get_n_rows() != 1 || !database->fetch() ||
      !database->get_ulonglong(0, autocommit) || autocommit != 1u)
    return false;
  return database->QueryTransactionState(transaction) && !transaction;
}


bool SameAudit(const NativeAuditMessage& left, const NativeAuditMessage& right) {
  NativeAuditMessage a = left, b = right;
  a.result = b.result = 0;
  return std::memcmp(&a, &b, sizeof(a)) == 0;
}


bool Masks(const Intent& intent, uint32_t& db2, uint32_t& db3) {
  db2 = db3 = 0;
  bool account_innodb = false;
  for (size_t i = 0; i < intent.domains.size(); ++i) {
    switch (intent.domains[i].domain) {
    case kWallet:
      db3 |= gm_legacy_durability::kInventory;
      break;
    case kQuestShop:
      db2 |= gm_legacy_durability::kQuestShop;
      break;
    case kCharacterQuest:
      db2 |= gm_legacy_durability::kCharacterQuest;
      break;
    case kCharacterInfo:
      db2 |= gm_legacy_durability::kCharacterInfo;
      break;
    case kCharacterStat:
      db2 |= gm_legacy_durability::kCharacterStat;
      break;
    case kOrdinarySkill:
      db3 |= gm_legacy_durability::kSkill;
      break;
    case kFairPvpSkill:
      db3 |= gm_legacy_durability::kFairPvpSkill;
      break;
    case kTitleBook:
      db2 |= gm_legacy_durability::kTitleBook;
      break;
    case kAchievement:
      db2 |= gm_legacy_durability::kAchievement;
      break;
    case kAccountQuestState:
      account_innodb = true;
      break;
    default:
      return false;
    }
  }
  if (!intent.mails.empty())
    db3 |= gm_legacy_durability::kPostal | gm_legacy_durability::kLetter;
  for (size_t i = 0; i < intent.effects.size(); ++i)
    if (intent.effects[i].kind == kAchievementPersonalMail ||
        intent.effects[i].kind == kAchievementChapterMail)
      db3 |= gm_legacy_durability::kPostal | gm_legacy_durability::kLetter;
  return db2 || db3 || account_innodb;
}


bool SupportedEffect(const Intent& intent, const EffectIntent& effect) {
  if (intent.node_kind == 2u) {
    if (!ValidateAchievementIntent(intent))
      return false;
    bool member = false;
    for (size_t i = 0; i < intent.effects.size(); ++i) {
      const EffectIntent& known = intent.effects[i];
      if (known.kind == effect.kind && known.business_key == effect.business_key &&
          known.payload_hash == effect.payload_hash && known.payload == effect.payload &&
          known.owner_projection_hash == effect.owner_projection_hash &&
          known.owner_projection == effect.owner_projection)
        member = true;
    }
    if (!member)
      return false;
    if (effect.kind == kAchievementManifest) {
      AchievementRule rule;
      std::vector<AchievementGuidReservation> guids;
      return DecodeAchievementManifest(effect, rule, guids);
    }
    if (effect.kind != kAchievementPersonalMail && effect.kind != kAchievementChapterMail)
      return false;
    uint32_t node = 0;
    int category = 0, first = 0, last = 0;
    Bytes request;
    uint8_t token[16];
    return DecodeAchievementMail(
               intent.accepted_identity, effect, node, category, first, last, request, token) &&
           node == intent.node_id;
  }
  if (intent.scope == 2u && effect.kind == kAccountQuestManifest) {
    AccountQuestRule rule;
    return ValidateAccountQuestIntent(intent) && DecodeAccountQuestManifest(effect, rule);
  }
  GmExpGageCompanion companion;
  return effect.kind == kExpGageCredit && ValidExpEffectOwner(intent, effect) &&
         DecodeGageCompanion(effect, companion);
}


std::string RawLoadKey(int route, uint8_t section) {
  const uint32_t value = static_cast<uint32_t>(route);
  std::string key;
  for (unsigned i = 0; i < 4u; ++i)
    key += static_cast<char>((value >> (8u * i)) & 255u);
  key += static_cast<char>(section);
  return key;
}


bool CacheImage(const Identity& current,
                const Intent& intent,
                const Digest& hash,
                AccountQuestCacheProjection& output) {
  if (intent.scope != 2u ||
      !(intent.encoding_version == 3u ? ValidateCompletionOnlyIntent(intent) : ValidateAccountQuestIntent(intent)) ||
      !SameOwner(current, intent.accepted_identity))
    return false;
  for (size_t i = 0; i < intent.domains.size(); ++i) {
    if (intent.domains[i].domain != kAccountQuestState)
      continue;
    AccountQuestImage image;
    return DecodeAccountQuestImage(intent.domains[i].desired, image) &&
           BuildAccountQuestCacheProjection(current, image, intent.entitlement_key, hash, output);
  }
  return false;
}


bool SameCacheImage(const AccountQuestCacheProjection& left,
                    const AccountQuestCacheProjection& right) {
  if (!SameSession(left.current_identity, right.current_identity) ||
      left.entitlement_key != right.entitlement_key || left.step_hash != right.step_hash ||
      left.snapshot_hash != right.snapshot_hash ||
      left.account_revision != right.account_revision ||
      left.records.size() != right.records.size())
    return false;
  for (size_t i = 0; i < left.records.size(); ++i) {
    const AccountQuestCacheRecord& a = left.records[i];
    const AccountQuestCacheRecord& b = right.records[i];
    if (a.quest != b.quest || a.state != b.state || a.trigger != b.trigger ||
        a.revision != b.revision)
      return false;
  }
  return true;
}


uint8_t Section(uint16_t domain) {
  if (domain == kWallet)
    return gm_web_job_legacy::kInventoryBaseline;
  if (domain == kCharacterQuest)
    return gm_web_job_legacy::kQuestBaseline;
  if (domain == kCharacterInfo || domain == kCharacterStat)
    return gm_web_job_legacy::kCharacterBaseline;
  if (domain == kQuestShop || domain == kOrdinarySkill || domain == kFairPvpSkill ||
      domain == kTitleBook || domain == kAchievement)
    return gm_web_job_legacy::kEtcBaseline;
  if (domain == kAccountQuestState)
    return gm_web_job_legacy::kAccountBaseline;
  return 0;
}


bool SameRawRead(const gm_web_job_raw::Message& left, const gm_web_job_raw::Message& right) {
  return left.magic == right.magic && left.version == right.version &&
         left.operation == right.operation && left.section == right.section &&
         left.domain == right.domain && left.permit_token == right.permit_token &&
         left.nonce == right.nonce &&
         !std::memcmp(&left.identity, &right.identity, sizeof(left.identity)) &&
         !std::memcmp(left.entitlement_key, right.entitlement_key, 32u) &&
         !std::memcmp(left.accepted_hash, right.accepted_hash, 32u);
}


bool LegalAchievementMail(const Bytes& bytes) {
  if (bytes.size() != sizeof(SIG_MAILBOX_SEND_NEW_MAIL::Request))
    return false;
  SIG_MAILBOX_SEND_NEW_MAIL::Request request;
  std::memcpy(&request, &bytes[0], sizeof(request));
  if (!gm_native_mail::Canonical(request) || !request.item_id)
    return false;
  CItem* prototype = G_CDataManager() ? G_CDataManager()->find_item(request.item_id) : 0;
  if (!prototype || !prototype->vtable_ || !prototype->vtable_->is_avatar_item ||
      !prototype->vtable_->is_creature_item || prototype->vtable_->is_avatar_item(prototype) ||
      prototype->vtable_->is_creature_item(prototype) ||
      static_cast<uint32_t>(prototype->get_index()) != request.item_id)
    return false;
  if (prototype->is_stackable()) {
    const int limit = static_cast<const CStackableItem*>(prototype)->getStackableLimit();
    return limit > 0 && request.add_info > 0 && request.add_info <= static_cast<uint32_t>(limit);
  }
  return prototype->vtable_->get_item_type && prototype->vtable_->get_item_type(prototype) == 22;
}


bool SameGuidSelector(const gm_web_job_guid::Message& left, const gm_web_job_guid::Message& right) {
  return left.magic == right.magic && left.version == right.version &&
         left.operation == right.operation && left.nonce == right.nonce &&
         left.purpose == right.purpose &&
         !std::memcmp(&left.current, &right.current, sizeof(left.current)) &&
         !std::memcmp(left.job_key, right.job_key, 32u) &&
         !std::memcmp(left.request_hash, right.request_hash, 32u) &&
         !std::memcmp(left.business_key, right.business_key, 32u) &&
         !std::memcmp(left.item_rule_hash, right.item_rule_hash, 32u) &&
         !std::memcmp(&left.item, &right.item, sizeof(left.item));
}


bool CaptureEquipmentRule(uint32_t item, AchievementItemRule& output) {
  CItem* prototype = G_CDataManager() ? G_CDataManager()->find_item(item) : 0;
  if (!prototype || !prototype->vtable_ || prototype->is_stackable() ||
      !prototype->vtable_->get_item_type || prototype->vtable_->get_item_type(prototype) != 22 ||
      !prototype->vtable_->is_avatar_item || !prototype->vtable_->is_creature_item ||
      prototype->vtable_->is_avatar_item(prototype) ||
      prototype->vtable_->is_creature_item(prototype) || prototype->isCerashopPackageItem())
    return false;
  equipment_growth::PrototypeIdentity growth;
  if (equipment_growth::FindPrototype(item, &growth))
    return false;
  const CEquipItem* equipment = static_cast<const CEquipItem*>(prototype);
  AchievementItemRule rule;
  rule.item_id = item;
  rule.add_info = 1;
  rule.native_type = equipment->GetItemType();
  rule.attach_type = prototype->GetAttachType();
  rule.period_after_unsealing = prototype->vtable_->period_after_unsealing(prototype);
  rule.usable_days = prototype->getUsablePeriod();
  rule.expiration_time = prototype->getExpirationDate();
  rule.maximum_endurance = equipment->maximum_endurance_;
  output = rule;
  return true;
}


} // namespace


NativeRuntimeConfiguration::NativeRuntimeConfiguration()
    : registry_783_verified(false), frozen_sink(0), closed_canonical_baseline_audited(false),
      registry_779_verified(false) {
}


ConcreteNativeRuntime::ConcreteNativeRuntime(const NativeRuntimeConfiguration& configuration)
    : configuration_(configuration), hooks_(0), owner_(0), frozen_sink_(configuration.frozen_sink),
      next_nonce_(0) {
}


bool ConcreteNativeRuntime::Bind(NativeHooks& hooks, Owner& owner) {
  if (hooks_ || owner_ || !frozen_sink_ || !owner.Enabled() ||
      !configuration_.capabilities.Ready() || !configuration_.registry_783_verified)
    return false;
  gm_web_job_db::Configuration reader = configuration_.reader;
  reader.reward_integration = configuration_.reward;
  reader.reward_integration.access = &hooks;
  reader.snapshot_gate = &hooks.SnapshotGate();
  if (!ConfigureNativeAudit(reader, configuration_.registry_783_verified, *this))
    return false;
  if (configuration_.registry_779_verified && !gm_web_job_guid::Configure(reader, true, *this))
    return false;
  hooks_ = &hooks;
  owner_ = &owner;
  return true;
}


bool ConcreteNativeRuntime::Bind(NativeHooks& hooks, Owner& owner, NativeFrozenIntentSink& sink) {
  if (hooks_ || owner_ || (frozen_sink_ && frozen_sink_ != &sink))
    return false;
  NativeFrozenIntentSink* previous = frozen_sink_;
  frozen_sink_ = &sink;
  if (Bind(hooks, owner))
    return true;
  frozen_sink_ = previous;
  return false;
}


bool ConcreteNativeRuntime::CopyPrivateRawLoadProof(
    const Identity& current,
    const Digest& key,
    const Digest& hash,
    uint8_t section,
    gm_web_job_legacy::RecoveryLoadProof& output) const {
  if (!OnOwnerThread() || !FrozenUser(current) || !hooks_)
    return false;
  NativeHooks::ImmutablePublication publication;
  if (!hooks_->SnapshotPublication(current, key, hash, publication) ||
      !SameSession(current, publication.current))
    return false;
  std::lock_guard<std::mutex> lock(raw_load_mutex_);
  std::map<std::string, RawLoadPermit>::const_iterator it =
      raw_load_permits_.find(RawLoadKey(current.routing_user, section));
  if (it == raw_load_permits_.end() || it->second.expires_at < MonotonicMilliseconds() ||
      !SameSession(it->second.proof.identity, current) || it->second.proof.entitlement_key != key ||
      it->second.proof.payload_hash != hash || it->second.proof.section != section ||
      !it->second.proof.permit_token)
    return false;
  output = it->second.proof;
  return true;
}


bool ConcreteNativeRuntime::AllowUnaffectedBaseline(const gm_web_job_raw::Message& message,
                                                    const Intent& accepted) const {
  return configuration_.closed_canonical_baseline_audited && message.domain >= kWallet &&
         message.domain <= kAccountQuestState && message.section == Section(message.domain) &&
         (message.domain != kAccountQuestState || accepted.scope == 2u) &&
         gm_reward_owner::SameOwner(gm_reward_db::DecodeIdentity(message.identity),
                                    accepted.accepted_identity) &&
         Copy(message.entitlement_key) == accepted.entitlement_key;
}


bool ConcreteNativeRuntime::RegisterPrivateRawRead(const gm_web_job_raw::Message& message) {
  if (!OnOwnerThread() || !hooks_ ||
      !gm_web_job_raw::ValidMessage(message, message.identity.routing_user, false) ||
      message.chunk_offset || message.section != Section(message.domain))
    return false;
  const Identity current = gm_reward_db::DecodeIdentity(message.identity);
  gm_web_job_legacy::RecoveryLoadProof proof;
  if (!CopyPrivateRawLoadProof(current,
                               Copy(message.entitlement_key),
                               Copy(message.accepted_hash),
                               message.section,
                               proof) ||
      proof.permit_token != message.permit_token)
    return false;
  NativeHooks::ImmutablePublication publication;
  if (!hooks_->SnapshotPublication(
          current, proof.entitlement_key, proof.payload_hash, publication) ||
      !SameSession(current, publication.current))
    return false;
  bool affected = false;
  for (size_t i = 0; i < publication.accepted.domains.size(); ++i)
    if (publication.accepted.domains[i].domain == message.domain)
      affected = true;
  if (!affected && !AllowUnaffectedBaseline(message, publication.accepted))
    return false;
  std::lock_guard<std::mutex> lock(raw_load_mutex_);
  for (std::map<uint64_t, RawReadPermit>::iterator old = raw_reads_.begin();
       old != raw_reads_.end();)
    if (old->second.expires_at < MonotonicMilliseconds())
      raw_reads_.erase(old++);
    else
      ++old;
  std::map<uint64_t, RawReadPermit>::iterator old = raw_reads_.find(message.nonce);
  if (old != raw_reads_.end()) {
    if (!SameRawRead(old->second.first, message))
      return false;
    old->second.expires_at = MonotonicMilliseconds() + 120000u;
    return true;
  }
  if (raw_reads_.size() >= 4096u)
    return false;
  RawReadPermit read;
  read.first = message;
  read.drained = false;
  read.size = 0;
  read.expires_at = MonotonicMilliseconds() + 120000u;
  raw_reads_[message.nonce] = read;
  return true;
}


bool ConcreteNativeRuntime::CopyPrivateOwnerPairProof(
    const Identity& current, gm_web_job_legacy::RecoveryLoadProof& output) const {
  if (!OnOwnerThread() || !FrozenUser(current) || !hooks_)
    return false;
  NativeHooks::ImmutablePublication publication;
  if (!hooks_->SnapshotPublication(current, Digest(), Digest(), publication) ||
      !SameSession(publication.current, current))
    return false;
  std::lock_guard<std::mutex> lock(raw_load_mutex_);
  std::map<int, OwnerPairPermit>::const_iterator it =
      owner_pair_permits_.find(current.routing_user);
  if (it == owner_pair_permits_.end() || !SameSession(current, it->second.current) ||
      !it->second.token)
    return false;
  gm_web_job_legacy::RecoveryLoadProof proof;
  proof.identity = current;
  proof.permit_token = it->second.token;
  proof.section = 0;
  output = proof;
  return true;
}


bool ConcreteNativeRuntime::RegisterPrivateOwnerPairRead(const gm_web_job_raw::Message& message) {
  if (!OnOwnerThread() || message.operation != gm_web_job_raw::kReadRecoveryOwnerPair ||
      !gm_web_job_raw::ValidMessage(message, message.identity.routing_user, false) ||
      message.chunk_offset)
    return false;
  const Identity current = gm_reward_db::DecodeIdentity(message.identity);
  gm_web_job_legacy::RecoveryLoadProof proof;
  if (!CopyPrivateOwnerPairProof(current, proof) || proof.permit_token != message.permit_token)
    return false;
  std::lock_guard<std::mutex> lock(raw_load_mutex_);
  // A foreign account fence can remain pending for much longer than this
  // selector's TTL. Retired polling nonces must not exhaust the registry.
  for (std::map<uint64_t, RawReadPermit>::iterator expired = raw_reads_.begin();
       expired != raw_reads_.end();)
    if (expired->second.expires_at < MonotonicMilliseconds())
      raw_reads_.erase(expired++);
    else
      ++expired;
  std::map<uint64_t, RawReadPermit>::iterator old = raw_reads_.find(message.nonce);
  if (old != raw_reads_.end()) {
    if (!SameRawRead(old->second.first, message))
      return false;
    old->second.expires_at = MonotonicMilliseconds() + 120000u;
    return true;
  }
  if (raw_reads_.size() >= 4096u)
    return false;
  RawReadPermit read;
  read.first = message;
  read.drained = false;
  read.size = 0;
  read.expires_at = MonotonicMilliseconds() + 120000u;
  raw_reads_[message.nonce] = read;
  return true;
}


bool ConcreteNativeRuntime::AuthorizeOwnerPairRead(const gm_web_job_raw::Message& message,
                                                   MySQL* database) const {
  if (!DBMgr::IsFeatureDBThreadContext() || !hooks_ ||
      message.operation != gm_web_job_raw::kReadRecoveryOwnerPair ||
      !gm_web_job_raw::ValidMessage(message, message.identity.routing_user, false))
    return false;
  const Identity current = gm_reward_db::DecodeIdentity(message.identity);
  if (!database || database != Database(current, 2))
    return false;
  {
    std::lock_guard<std::mutex> lock(raw_load_mutex_);
    std::map<uint64_t, RawReadPermit>::const_iterator read = raw_reads_.find(message.nonce);
    std::map<int, OwnerPairPermit>::const_iterator owner =
        owner_pair_permits_.find(current.routing_user);
    if (read == raw_reads_.end() || !read->second.drained ||
        read->second.expires_at < MonotonicMilliseconds() ||
        !SameRawRead(read->second.first, message) || owner == owner_pair_permits_.end() ||
        !SameSession(owner->second.current, current) || owner->second.token != message.permit_token)
      return false;
    if (message.chunk_offset && (!read->second.size || message.payload_size != read->second.size ||
                                 message.chunk_offset >= read->second.size ||
                                 Copy(message.snapshot_hash) != read->second.snapshot))
      return false;
  }
  NativeHooks::ImmutablePublication publication;
  return hooks_->SnapshotPublication(current, Digest(), Digest(), publication) &&
         SameSession(publication.current, current) &&
         gm_web_job_db::VerifyAuthority(database, current);
}


bool ConcreteNativeRuntime::RecordLegacyDrained(const gm_web_job_raw::Message& message) {
  if (OnOwnerThread() || DBMgr::IsFeatureDBThreadContext() || !hooks_ ||
      !gm_web_job_raw::ValidMessage(message, message.identity.routing_user, false) ||
      message.chunk_offset)
    return false;
  NativeHooks::ImmutablePublication publication;
  const Identity current = gm_reward_db::DecodeIdentity(message.identity);
  if (!hooks_->SnapshotPublication(
          current, Copy(message.entitlement_key), Copy(message.accepted_hash), publication) ||
      !SameSession(current, publication.current))
    return false;
  std::lock_guard<std::mutex> lock(raw_load_mutex_);
  std::map<uint64_t, RawReadPermit>::iterator it = raw_reads_.find(message.nonce);
  if (it == raw_reads_.end() || it->second.expires_at < MonotonicMilliseconds() ||
      !SameRawRead(it->second.first, message))
    return false;
  it->second.drained = true;
  return true;
}


bool ConcreteNativeRuntime::BindSnapshotHash(const gm_web_job_raw::Message& message,
                                             const Digest& hash,
                                             uint32_t size) {
  if (!DBMgr::IsFeatureDBThreadContext() || !hooks_ ||
      !gm_web_job_raw::ValidMessage(message, message.identity.routing_user, false) || !size ||
      size > gm_web_job_raw::kMaximumBytes || hash == Digest())
    return false;
  std::lock_guard<std::mutex> lock(raw_load_mutex_);
  std::map<uint64_t, RawReadPermit>::iterator it = raw_reads_.find(message.nonce);
  if (it == raw_reads_.end() || it->second.expires_at < MonotonicMilliseconds() ||
      !it->second.drained || !SameRawRead(it->second.first, message))
    return false;
  if (it->second.size)
    return it->second.snapshot == hash && it->second.size == size;
  if (message.chunk_offset)
    return false;
  it->second.snapshot = hash;
  it->second.size = size;
  return true;
}


bool ConcreteNativeRuntime::AuthorizeRead(const gm_web_job_raw::Message& message,
                                          MySQL* database,
                                          Intent& accepted) const {
  if (!DBMgr::IsFeatureDBThreadContext() || !hooks_ ||
      !gm_web_job_raw::ValidMessage(message, message.identity.routing_user, false) ||
      message.section != Section(message.domain))
    return false;
  const Identity current = gm_reward_db::DecodeIdentity(message.identity);
  if (database != Database(current, 2) || !database)
    return false;
  {
    std::lock_guard<std::mutex> lock(raw_load_mutex_);
    std::map<uint64_t, RawReadPermit>::const_iterator it = raw_reads_.find(message.nonce);
    std::map<std::string, RawLoadPermit>::const_iterator permit =
        raw_load_permits_.find(RawLoadKey(current.routing_user, message.section));
    if (it == raw_reads_.end() || it->second.expires_at < MonotonicMilliseconds() ||
        !it->second.drained || !SameRawRead(it->second.first, message) ||
        permit == raw_load_permits_.end() || permit->second.expires_at < MonotonicMilliseconds() ||
        permit->second.proof.permit_token != message.permit_token ||
        !SameSession(current, permit->second.proof.identity) ||
        permit->second.proof.entitlement_key != Copy(message.entitlement_key) ||
        permit->second.proof.payload_hash != Copy(message.accepted_hash))
      return false;
    if (!message.chunk_offset) {
      if (Copy(message.snapshot_hash) != Digest())
        return false;
    } else if (!it->second.size || message.payload_size != it->second.size ||
               message.chunk_offset >= it->second.size ||
               Copy(message.snapshot_hash) != it->second.snapshot)
      return false;
  }
  NativeHooks::ImmutablePublication publication;
  if (!hooks_->SnapshotPublication(
          current, Copy(message.entitlement_key), Copy(message.accepted_hash), publication) ||
      !SameSession(current, publication.current))
    return false;
  bool affected = false;
  for (size_t i = 0; i < publication.accepted.domains.size(); ++i)
    if (publication.accepted.domains[i].domain == message.domain)
      affected = true;
  if (!affected && !AllowUnaffectedBaseline(message, publication.accepted))
    return false;
  uint8_t state = 0;
  uint64_t revision = 0;
  if (ReadNativeJournalState(
          database, current, publication.accepted, publication.hash, state, revision) != kReady ||
      (state != gm_web_job_db::kEntitlementPrepared &&
       state != gm_web_job_db::kEntitlementCompletedFenced))
    return false;
  accepted = publication.accepted;
  return true;
}


bool ConcreteNativeRuntime::PublishPrivateRawLoadPermits(CUser* user,
                                                         const Identity& current,
                                                         const Digest& key,
                                                         const Digest& hash) {
  if (!OnOwnerThread() || FrozenUser(current) != user || !frozen_[user].recovery || !hooks_)
    return false;
  NativeHooks::ImmutablePublication publication;
  if (!hooks_->SnapshotPublication(current, key, hash, publication) ||
      !SameSession(current, publication.current) ||
      (publication.accepted.scope != 1u && publication.accepted.scope != 2u) ||
      (publication.accepted.node_kind != 1u && publication.accepted.node_kind != 2u))
    return false;
  std::lock_guard<std::mutex> lock(raw_load_mutex_);
  const uint8_t final_section = publication.accepted.scope == 2u
                                    ? gm_web_job_legacy::kAccountBaseline
                                    : gm_web_job_legacy::kEtcBaseline;
  for (uint8_t section = gm_web_job_legacy::kCharacterBaseline; section <= final_section;
       ++section) {
    const std::string token = RawLoadKey(current.routing_user, section);
    RawLoadPermit permit;
    std::map<std::string, RawLoadPermit>::const_iterator old = raw_load_permits_.find(token);
    if (old != raw_load_permits_.end() && SameSession(old->second.proof.identity, current) &&
        old->second.proof.entitlement_key == key && old->second.proof.payload_hash == hash)
      permit = old->second;
    else {
      permit.proof.identity = current;
      permit.proof.entitlement_key = key;
      permit.proof.payload_hash = hash;
      permit.proof.section = section;
      permit.proof.permit_token = ++next_nonce_;
    }
    if (!permit.proof.permit_token)
      return false;
    permit.expires_at = MonotonicMilliseconds() + 120000u;
    raw_load_permits_[token] = permit;
  }
  return true;
}


bool ConcreteNativeRuntime::FindPrivateRawLoad(int user,
                                               const gm_web_job_legacy::Route& route,
                                               uint8_t section,
                                               gm_web_job_legacy::RecoveryLoadProof& output) const {
  if (DBMgr::IsFeatureDBThreadContext() || !hooks_ || !route.db2 ||
      section < gm_web_job_legacy::kCharacterBaseline ||
      section > gm_web_job_legacy::kAccountBaseline)
    return false;
  std::lock_guard<std::mutex> lock(raw_load_mutex_);
  std::map<std::string, RawLoadPermit>::const_iterator it =
      raw_load_permits_.find(RawLoadKey(user, section));
  if (it == raw_load_permits_.end() || it->second.expires_at < MonotonicMilliseconds())
    return false;
  const gm_web_job_legacy::RecoveryLoadProof& proof = it->second.proof;
  if (proof.identity.routing_user != user || proof.identity.member_id != route.member ||
      proof.identity.character_no != route.character || proof.identity.server_group != route.group)
    return false;
  output = proof;
  return true;
}


bool ConcreteNativeRuntime::AuthorizePrivateRawLoad(
    MySQL* database,
    const gm_web_job_legacy::Route& route,
    const gm_web_job_legacy::RecoveryLoadProof& proof) const {
  if (DBMgr::IsFeatureDBThreadContext() || !hooks_ || !GlobalData::s_db_mgr ||
      database != route.db2 || !database || route.group < 0 || route.group >= 18 ||
      proof.identity.server_group != route.group || proof.identity.member_id != route.member ||
      proof.identity.character_no != route.character || !ValidIdentity(proof.identity) ||
      !proof.permit_token || proof.section < gm_web_job_legacy::kCharacterBaseline ||
      proof.section > gm_web_job_legacy::kAccountBaseline ||
      GlobalData::s_db_mgr->GetDBHandleExact(
          DB_HANDLE_2, static_cast<ENUM_SERVER_GROUP>(route.group)) != database ||
      GlobalData::s_db_mgr->GetDBHandle(DB_HANDLE_2, SERVER_GROUP_DEFAULT) != database)
    return false;
  {
    std::lock_guard<std::mutex> lock(raw_load_mutex_);
    std::map<std::string, RawLoadPermit>::const_iterator it =
        raw_load_permits_.find(RawLoadKey(proof.identity.routing_user, proof.section));
    if (it == raw_load_permits_.end() || it->second.expires_at < MonotonicMilliseconds() ||
        it->second.proof.permit_token != proof.permit_token ||
        !SameSession(it->second.proof.identity, proof.identity) ||
        it->second.proof.entitlement_key != proof.entitlement_key ||
        it->second.proof.payload_hash != proof.payload_hash)
      return false;
  }
  NativeHooks::ImmutablePublication publication;
  if (!hooks_->SnapshotPublication(
          proof.identity, proof.entitlement_key, proof.payload_hash, publication) ||
      !SameSession(publication.current, proof.identity) ||
      (publication.accepted.scope != 1u && publication.accepted.scope != 2u) ||
      (proof.section == gm_web_job_legacy::kAccountBaseline && publication.accepted.scope != 2u) ||
      !gm_web_job_db::VerifyAuthority(database, proof.identity))
    return false;
  uint8_t state = 0;
  uint64_t revision = 0;
  return ReadNativeJournalState(
             database, proof.identity, publication.accepted, proof.payload_hash, state, revision) ==
             kReady &&
         (state == gm_web_job_db::kEntitlementPrepared ||
          state == gm_web_job_db::kEntitlementCompletedFenced);
}


uint64_t ConcreteNativeRuntime::MonotonicMilliseconds() const {
  return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now().time_since_epoch())
                                   .count());
}


bool ConcreteNativeRuntime::OnOwnerThread() const {
  return owner_ && owner_->IsOwnerThread();
}


bool ConcreteNativeRuntime::IngressOpen() const {
  return hooks_ && owner_ && owner_->Enabled() && OnOwnerThread() &&
         configuration_.capabilities.Ready() && configuration_.registry_783_verified;
}


bool ConcreteNativeRuntime::ResolveAuthenticatedUid(CUser* user, uint64_t& uid) const {
  return OnOwnerThread() && ResolveNativeAuthenticatedUid(user, uid);
}


bool ConcreteNativeRuntime::OtherNativeOwnerBusy(CUser* user) const {
  if (!OnOwnerThread() || !user)
    return true;
  const int route = user->GetUID();
  return gm_legacy_save_ack::BlocksGmIngress(user) || carry_gold::HasPendingUser(route) ||
         creature_growth::HasPendingUser(route) || avatar_emblem_mutation::HasPendingUser(route) ||
         raid_inventory_reward::HasPendingUser(route) || cn_rental::HasPendingUser(route) ||
         increase_chance_lottery::HasPendingUser(route) ||
         expert_job_giveup::HasPendingUser(user) ||
         account_quest::AccountQuestOwner::Instance().HasPendingMutation(user) ||
         event363_runtime::HasPendingUser(route) || event367_runtime::HasPendingUser(route) ||
         event380_runtime::HasPendingUser(route) || event425_runtime::HasPendingUser(route) ||
         event433_runtime::HasPendingUser(route) ||
         ninja116_weapon_runtime::HasPendingUser(route) ||
         event11_mahjong_runtime::HasPendingUser(route);
}


CUser* ConcreteNativeRuntime::FrozenUser(const Identity& identity) const {
  if (!OnOwnerThread())
    return 0;
  for (std::map<CUser*, Frozen>::const_iterator it = frozen_.begin(); it != frozen_.end(); ++it)
    if (SameSession(identity, it->second.identity) &&
        MatchesLiveSession(
            it->first, identity.authenticated_uid, identity.character_epoch, identity))
      return it->first;
  return 0;
}


bool ConcreteNativeRuntime::FreezeBeforeSnapshot(CUser* user,
                                                 const Identity& identity,
                                                 bool recovery) {
  uint64_t uid = 0;
  if (!IngressOpen() || !ResolveAuthenticatedUid(user, uid) || uid != identity.authenticated_uid ||
      !MatchesLiveSession(user, uid, identity.character_epoch, identity) ||
      OtherNativeOwnerBusy(user) ||
      (!recovery && (user->get_state() != 3 || user->CheckInTrade() || user->isLocked4DataLoad() ||
                     !carry_gold::CanMutateWallet(user))))
    return false;
  std::map<CUser*, Frozen>::const_iterator existing = frozen_.find(user);
  if (existing != frozen_.end())
    return SameSession(existing->second.identity, identity) &&
           existing->second.recovery == recovery;
  for (std::map<CUser*, Frozen>::const_iterator it = frozen_.begin(); it != frozen_.end(); ++it)
    if (SameOwner(identity, it->second.identity))
      return false;
  Frozen state;
  state.identity = identity;
  state.recovery = recovery;
  frozen_[user] = state;
  {
    std::lock_guard<std::mutex> lock(raw_load_mutex_);
    OwnerPairPermit permit;
    permit.current = identity;
    permit.token = ++next_nonce_;
    if (!permit.token) {
      frozen_.erase(user);
      return false;
    }
    owner_pair_permits_[identity.routing_user] = permit;
  }
  return true;
}


bool ConcreteNativeRuntime::ReleaseFrozen(CUser* user, const Identity& identity, bool load) {
  if (!OnOwnerThread() || FrozenUser(identity) != user)
    return false;
  std::map<CUser*, Frozen>::iterator it = frozen_.find(user);
  if (it == frozen_.end() || (load && !it->second.recovery))
    return false;
  // Epoch zero here is Freeze's initial cache-rejection rollback, before
  // Owner inserted a state. It must undo the local freeze without fan-out.
  if (load && owner_->Epoch(user) == identity.character_epoch &&
      (!frozen_sink_ || !frozen_sink_->RecoveryReleased(user, identity)))
    return false;
  frozen_.erase(it);
  {
    std::lock_guard<std::mutex> guid_lock(guid_mutex_);
    for (std::map<std::string, GuidPending>::iterator pending = guid_pending_.begin();
         pending != guid_pending_.end();)
      if (SameSession(gm_reward_db::DecodeIdentity(pending->second.request.current), identity))
        guid_pending_.erase(pending++);
      else
        ++pending;
  }
  {
    std::lock_guard<std::mutex> audit_lock(audit_mutex_);
    for (std::map<std::string, AuditPending>::iterator pending = audit_pending_.begin();
         pending != audit_pending_.end();)
      if (SameSession(gm_reward_db::DecodeIdentity(pending->second.message.current), identity))
        audit_pending_.erase(pending++);
      else
        ++pending;
  }
  {
    std::lock_guard<std::mutex> raw_lock(raw_load_mutex_);
    std::map<int, OwnerPairPermit>::iterator pair = owner_pair_permits_.find(identity.routing_user);
    if (pair != owner_pair_permits_.end() && SameSession(pair->second.current, identity))
      owner_pair_permits_.erase(pair);
    for (std::map<uint64_t, RawReadPermit>::iterator read = raw_reads_.begin();
         read != raw_reads_.end();)
      if (SameSession(gm_reward_db::DecodeIdentity(read->second.first.identity), identity))
        raw_reads_.erase(read++);
      else
        ++read;
    for (std::map<std::string, RawLoadPermit>::iterator raw = raw_load_permits_.begin();
         raw != raw_load_permits_.end();)
      if (SameSession(raw->second.proof.identity, identity))
        raw_load_permits_.erase(raw++);
      else
        ++raw;
  }
  std::lock_guard<std::mutex> lock(proof_mutex_);
  for (std::map<std::string, StorageProof>::iterator proof = storage_proofs_.begin();
       proof != storage_proofs_.end();)
    if (SameSession(proof->second.current, identity))
      storage_proofs_.erase(proof++);
    else
      ++proof;
  return true;
}


bool ConcreteNativeRuntime::CompletedStorageProof(const Identity& identity,
                                                  const Digest& key,
                                                  const Digest& hash,
                                                  uint64_t revision) const {
  CUser* user = FrozenUser(identity);
  return user && owner_->HasCompletedReceipt(user, identity, key, hash, revision);
}


bool ConcreteNativeRuntime::FrozenIntentAccepted(CUser* user,
                                                 const Identity& current,
                                                 const Intent& intent,
                                                 const Digest& hash) {
  if (!OnOwnerThread() || FrozenUser(current) != user || !hooks_)
    return false;
  std::map<CUser*, Frozen>::const_iterator it = frozen_.find(user);
  if (it == frozen_.end())
    return false;
  if (!it->second.recovery)
    return true;
  if (!frozen_sink_ || !PublishPrivateRawLoadPermits(user, current, intent.entitlement_key, hash))
    return false;
  return frozen_sink_->AcceptedFrozen(user, current, intent, hash);
}


Result ConcreteNativeRuntime::NativeItemSnapshot(CUser* user,
                                                 const Identity& current,
                                                 const Digest& job,
                                                 const Digest& request_hash,
                                                 const Digest& business,
                                                 const AchievementItemRule& rule,
                                                 uint16_t purpose,
                                                 gm_web_job_guid::Snapshot& output) {
  if (!OnOwnerThread() || FrozenUser(current) != user || !hooks_ ||
      !configuration_.registry_779_verified)
    return kUnsupported;
  NativeHooks::ImmutablePublication publication;
  if (!hooks_->SnapshotPublication(current, Digest(), Digest(), publication) ||
      !SameSession(publication.current, current) || publication.job != job ||
      publication.request_hash != request_hash)
    return kIdentityMismatch;
  Digest item_hash;
  if (!gm_achievement_db::ItemRuleHash(rule, item_hash))
    return kInvalid;
  gm_web_job_guid::Message message = {};
  bool send = false;
  {
    std::lock_guard<std::mutex> lock(guid_mutex_);
    std::map<std::string, GuidPending>::iterator it = guid_pending_.find(Key(business));
    if (it != guid_pending_.end()) {
      if (!SameSession(current, gm_reward_db::DecodeIdentity(it->second.request.current)) ||
          Copy(it->second.request.item_rule_hash) != item_hash ||
          it->second.request.purpose != purpose)
        return kConflict;
      if (it->second.completed) {
        output = it->second.snapshot;
        return kReady;
      }
      if (it->second.last_result != kRetry && it->second.last_result != kNoPending &&
          it->second.last_result != kReady)
        return it->second.last_result;
      if (MonotonicMilliseconds() - it->second.sent_at < 1000u)
        return kRetry;
      message = it->second.request;
      it->second.sent_at = MonotonicMilliseconds();
      send = true;
    } else {
      if (guid_pending_.size() >= 4096u)
        return kRetry;
      message.magic = gm_web_job_guid::kMagic;
      message.version = gm_web_job_guid::kVersion;
      message.operation = gm_web_job_guid::kLookup;
      message.current = gm_reward_db::EncodeIdentity(current);
      message.nonce = ++next_nonce_;
      message.purpose = purpose;
      std::memcpy(message.job_key, job.bytes, 32u);
      std::memcpy(message.request_hash, request_hash.bytes, 32u);
      std::memcpy(message.business_key, business.bytes, 32u);
      std::memcpy(message.item_rule_hash, item_hash.bytes, 32u);
      if (!gm_web_job_guid::EncodeItemRule(rule, message.item) ||
          !gm_web_job_guid::ValidMessage(message, false))
        return kInvalid;
      GuidPending pending;
      pending.request = message;
      pending.completed = false;
      pending.last_result = kRetry;
      pending.sent_at = MonotonicMilliseconds();
      guid_pending_[Key(business)] = pending;
      send = true;
    }
  }
  if (send)
    (void)gm_web_job_guid::Queue(message);
  return kRetry;
}


bool ConcreteNativeRuntime::AuthorizeGuidRequest(const gm_web_job_guid::Message& message) const {
  if (!hooks_ || !configuration_.registry_779_verified ||
      !gm_web_job_guid::ValidMessage(message, false))
    return false;
  const Identity current = gm_reward_db::DecodeIdentity(message.current);
  NativeHooks::ImmutablePublication publication;
  if (!hooks_->SnapshotPublication(current, Digest(), Digest(), publication) ||
      !SameSession(current, publication.current) || publication.job != Copy(message.job_key) ||
      publication.request_hash != Copy(message.request_hash))
    return false;
  std::lock_guard<std::mutex> lock(guid_mutex_);
  std::map<std::string, GuidPending>::const_iterator it =
      guid_pending_.find(Key(Copy(message.business_key)));
  return it != guid_pending_.end() && !it->second.completed &&
         std::memcmp(&it->second.request, &message, sizeof(message)) == 0;
}


bool ConcreteNativeRuntime::AcceptGuidReply(CUser* user, const gm_web_job_guid::Message& reply) {
  const Identity current = gm_reward_db::DecodeIdentity(reply.current);
  if (!OnOwnerThread() || FrozenUser(current) != user ||
      !gm_web_job_guid::ValidMessage(reply, true))
    return false;
  gm_web_job_guid::Message reserve = {};
  bool queue = false;
  {
    std::lock_guard<std::mutex> lock(guid_mutex_);
    std::map<std::string, GuidPending>::iterator it =
        guid_pending_.find(Key(Copy(reply.business_key)));
    if (it == guid_pending_.end() || !SameGuidSelector(it->second.request, reply))
      return false;
    if (reply.result == kReady + 1u) {
      gm_web_job_guid::Snapshot snapshot;
      snapshot.business_key = Copy(reply.business_key);
      snapshot.item_rule_hash = Copy(reply.item_rule_hash);
      snapshot.item.assign(reply.full_item, reply.full_item + gm_web_job_guid::kItemBytes);
      snapshot.captured_seconds = reply.captured_seconds;
      snapshot.hash = Copy(reply.snapshot_hash);
      snapshot.proof = Copy(reply.durable_proof);
      snapshot.achievement_guid_proof = Copy(reply.achievement_guid_proof);
      it->second.snapshot = snapshot;
      it->second.completed = true;
      it->second.last_result = kReady;
      return true;
    }
    if (reply.result != kNoPending + 1u || reply.operation != gm_web_job_guid::kLookup) {
      it->second.last_result = static_cast<Result>(reply.result - 1u);
      return false;
    }
    AchievementItemRule rule;
    gm_web_job_guid::Snapshot snapshot;
    if (!gm_web_job_guid::DecodeItemRule(reply.item, rule)) {
      it->second.last_result = kInvalid;
      return false;
    }
    const Result captured = gm_web_job_guid::CaptureNativeItem(rule, reply.purpose, snapshot);
    if (captured != kReady) {
      it->second.last_result = captured;
      return false;
    }
    reserve = it->second.request;
    reserve.operation = gm_web_job_guid::kReserve;
    reserve.nonce = ++next_nonce_;
    reserve.captured_seconds = snapshot.captured_seconds;
    std::memcpy(reserve.full_item, &snapshot.item[0], gm_web_job_guid::kItemBytes);
    Digest hash;
    if (!gm_web_job_guid::SnapshotHash(current,
                                       Copy(reserve.business_key),
                                       Copy(reserve.item_rule_hash),
                                       reserve.purpose,
                                       reserve.captured_seconds,
                                       snapshot.item,
                                       hash))
      return false;
    std::memcpy(reserve.snapshot_hash, hash.bytes, 32u);
    if (!gm_web_job_guid::ValidMessage(reserve, false))
      return false;
    it->second.request = reserve;
    it->second.last_result = kRetry;
    it->second.sent_at = MonotonicMilliseconds();
    queue = true;
  }
  if (queue)
    (void)gm_web_job_guid::Queue(reserve);
  return false;
}


bool ConcreteNativeRuntime::AuthorizeCapturedGuid(const Identity& identity,
                                                  const Digest& business,
                                                  const Digest& item_rule,
                                                  const Bytes& guid) const {
  if (!hooks_ || guid.size() != 10u)
    return false;
  NativeHooks::ImmutablePublication publication;
  if (!hooks_->SnapshotPublication(identity, Digest(), Digest(), publication))
    return false;
  std::lock_guard<std::mutex> lock(guid_mutex_);
  std::map<std::string, GuidPending>::const_iterator it = guid_pending_.find(Key(business));
  return it != guid_pending_.end() && it->second.completed &&
         SameSession(publication.current,
                     gm_reward_db::DecodeIdentity(it->second.request.current)) &&
         SameOwner(identity, publication.current) && it->second.snapshot.business_key == business &&
         it->second.snapshot.item_rule_hash == item_rule &&
         it->second.snapshot.item.size() == gm_web_job_guid::kItemBytes &&
         std::memcmp(&it->second.snapshot.item[offsetof(Inven_Item, globally_unique_id_)],
                     &guid[0],
                     10u) == 0 &&
         it->second.snapshot.proof != Digest();
}


Result ConcreteNativeRuntime::ReserveAchievementIdentities(
    CUser* user,
    const Identity& current,
    const Request& request,
    const AchievementRule& rule,
    std::vector<AchievementGuidReservation>& output) {
  Digest request_hash;
  if (!RequestHash(request, request_hash))
    return kInvalid;
  std::vector<AchievementGuidReservation> guids;
  const AchievementPostalRule* sources[] = {&rule.personal, &rule.chapter};
  const uint16_t kinds[] = {kAchievementPersonalMail, kAchievementChapterMail};
  for (unsigned i = 0; i < 2u; ++i) {
    if (!sources[i]->present || !AchievementItemNeedsGuid(sources[i]->item))
      continue;
    Digest key;
    if (!AchievementBusinessKey(current,
                                kinds[i],
                                rule.achievement_id,
                                i ? rule.section_category : -1,
                                i ? rule.section_start : -1,
                                i ? rule.section_end : -1,
                                key))
      return kInvalid;
    gm_web_job_guid::Snapshot snapshot;
    const Result result = NativeItemSnapshot(
        user, current, request.job_key, request_hash, key, sources[i]->item, kinds[i], snapshot);
    if (result != kReady)
      return result;
    AchievementGuidReservation reservation;
    reservation.business_key = key;
    reservation.guid.assign(snapshot.item.begin() + offsetof(Inven_Item, globally_unique_id_),
                            snapshot.item.begin() + offsetof(Inven_Item, globally_unique_id_) +
                                10u);
    reservation.durable_proof = snapshot.achievement_guid_proof;
    if (reservation.durable_proof == Digest() ||
        !AuthorizeCapturedGuid(current, key, snapshot.item_rule_hash, reservation.guid))
      return kRetry;
    guids.push_back(reservation);
  }
  output = guids;
  return kReady;
}


Result ConcreteNativeRuntime::QuoteEquipmentMail(CUser* user,
                                                 const Identity& current,
                                                 const Intent& intent,
                                                 uint32_t source,
                                                 uint32_t item,
                                                 uint64_t count,
                                                 std::vector<Bytes>& output) {
  if (!count || count > 4096u)
    return kUnsupported;
  AchievementItemRule rule;
  if (!CaptureEquipmentRule(item, rule))
    return kUnsupported;
  std::vector<Bytes> requests;
  Bytes recipient_key(intent.entitlement_key.bytes, intent.entitlement_key.bytes + 32u);
  for (unsigned byte = 0; byte < 4u; ++byte)
    recipient_key.push_back((current.character_no >> (8u * byte)) & 255u);
  Digest recipient_entitlement;
  if (!Hash(recipient_key, recipient_entitlement))
    return kInvalid;
  for (uint32_t instance = 0; instance < count; ++instance) {
    Digest business;
    if (!gm_web_job_guid::OrdinaryBusinessKey(
            recipient_entitlement, source, instance, item, business))
      return kInvalid;
    gm_web_job_guid::Snapshot snapshot;
    const Result result = NativeItemSnapshot(user,
                                             current,
                                             intent.job_key,
                                             intent.plan_hash,
                                             business,
                                             rule,
                                             gm_web_job_guid::kOrdinaryEquipment,
                                             snapshot);
    if (result != kReady)
      return result;
    Inven_Item generated;
    std::memcpy(&generated, &snapshot.item[0], sizeof(generated));
    InvenItemMailRecord record = {};
    generated.ExportMailRecord(record);
    SIG_MAILBOX_SEND_NEW_MAIL::Request request = {};
    std::strncpy(request.sender_charac_name, "GM", sizeof(request.sender_charac_name) - 1u);
    request.receiver_charac_no = current.character_no;
    request.server_group = current.server_group;
    request.item_id = record.item_id;
    request.add_info = record.add_info;
    request.seal_flag = record.seal_flag;
    request.upgrade = record.item_attr;
    request.endurance = record.endurance;
    request.extend_info = record.extend_info;
    std::memcpy(request.item_guid, record.item_guid, sizeof(request.item_guid));
    request.amplify_option = record.amplify_option;
    request.amplify_value = record.amplify_value;
    request.chronicle_value = record.chronicle_value;
    std::memcpy(request.random_option, record.random_option, sizeof(request.random_option));
    request.separate_upgrade = record.separate_upgrade;
    if (!gm_native_mail::Canonical(request))
      return kUnsupported;
    const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&request);
    requests.push_back(Bytes(bytes, bytes + sizeof(request)));
  }
  output = requests;
  return kReady;
}


Result ConcreteNativeRuntime::PreflightEffects(CUser* user, const Intent& intent) const {
  if (!OnOwnerThread() || FrozenUser(intent.accepted_identity) != user)
    return kIdentityMismatch;
  if (intent.encoding_version == 3u && !ValidateCompletionOnlyIntent(intent))
    return kInvalid;
  if (intent.node_kind == 2u &&
      (!configuration_.reward.achievement_owner_installed ||
       !configuration_.reward.achievement_gate ||
       (intent.effects.size() > 1u &&
        (!configuration_.reward.dedicated_mail_consumer_installed || !gm_native_mail::Enabled()))))
    return kUnsupported;
  if (intent.scope == 2u &&
      (!configuration_.reward.account_quest_owner_installed ||
       !configuration_.reward.account_quest_gate ||
       !configuration_.reward.account_quest_gate->NativeMutationAndCacheGatesInstalled() ||
       (intent.encoding_version != 3u &&
        !configuration_.reward.account_quest_gate->CharacterRewardOwnersReady(intent))))
    return kUnsupported;
  for (size_t i = 0; i < intent.effects.size(); ++i)
    if (!SupportedEffect(intent, intent.effects[i]))
      return kUnsupported;
  if (intent.node_kind == 2u) {
    for (size_t i = 1; i < intent.effects.size(); ++i) {
      uint32_t node = 0;
      int category = 0, first = 0, last = 0;
      Bytes bytes;
      uint8_t token[16];
      if (!DecodeAchievementMail(intent.accepted_identity,
                                 intent.effects[i],
                                 node,
                                 category,
                                 first,
                                 last,
                                 bytes,
                                 token) ||
          !LegalAchievementMail(bytes))
        return kUnsupported;
    }
  }
  return kReady;
}


bool ConcreteNativeRuntime::Authorize(CUser* user, const AccountQuestCacheProjection& image) const {
  if (!OnOwnerThread() || FrozenUser(image.current_identity) != user || !hooks_)
    return false;
  NativeHooks::ImmutablePublication publication;
  AccountQuestCacheProjection expected;
  if (!hooks_->SnapshotPublication(
          image.current_identity, image.entitlement_key, image.step_hash, publication) ||
      !SameSession(publication.current, image.current_identity) ||
      publication.accepted.expected_owner_revision == static_cast<uint64_t>(-1) ||
      !owner_->HasCompletedReceipt(user,
                                   publication.current,
                                   image.entitlement_key,
                                   image.step_hash,
                                   publication.accepted.expected_owner_revision + 1u) ||
      !CacheImage(publication.current, publication.accepted, publication.hash, expected))
    return false;
  return SameCacheImage(image, expected);
}


Result ConcreteNativeRuntime::PreflightAccountCache(CUser* user,
                                                    const Identity& current,
                                                    const Intent& intent,
                                                    const Digest& hash,
                                                    uint64_t revision) const {
  if (!OnOwnerThread() || FrozenUser(current) != user ||
      !owner_->HasCompletedReceipt(user, current, intent.entitlement_key, hash, revision))
    return kIdentityMismatch;
  AccountQuestCacheProjection image;
  if (!CacheImage(current, intent, hash, image) || !Authorize(user, image))
    return kIdentityMismatch;
  // Validate the complete native shadow/PVF/free-slot/revision stage before
  // any wallet, skill, character or account cache primitive is written.
  return account_quest::AccountQuestOwner::Instance().PreflightPureRebaseAccount(user, image, *this)
             ? kReady
             : kConflict;
}


Result ConcreteNativeRuntime::ApplyAccountCache(CUser* user,
                                                const Identity& current,
                                                const Intent& intent,
                                                const Digest& hash,
                                                uint64_t revision) {
  const Result preflight = PreflightAccountCache(user, current, intent, hash, revision);
  if (preflight != kReady)
    return preflight;
  AccountQuestCacheProjection image;
  return CacheImage(current, intent, hash, image) &&
                 account_quest::AccountQuestOwner::Instance().PureRebaseAccount(user, image, *this)
             ? kReady
             : kConflict;
}


bool ConcreteNativeRuntime::ScheduleEffects(const Identity& current,
                                            const Intent& intent,
                                            const Digest& hash) {
  if (!OnOwnerThread() || !FrozenUser(current) || !hooks_)
    return false;
  NativeHooks::ImmutablePublication publication;
  if (!hooks_->SnapshotPublication(current, intent.entitlement_key, hash, publication) ||
      !SameSession(publication.current, current))
    return false;
  if (intent.encoding_version == 3u)
    return ValidateCompletionOnlyIntent(intent);
  for (size_t i = 0; i < intent.effects.size(); ++i)
    if (!SupportedEffect(intent, intent.effects[i]))
      return false;
  if (intent.node_kind == 2u)
    return SubmitAchievementMails(FrozenUser(current), current, intent);
  // Kind1 is executed by the actual Q6 Confirmed consumer during Execute;
  // there is no second game-thread producer and this is not a receipt.
  return true;
}


Result ConcreteNativeRuntime::ConfirmImmutableEffect(const Identity& identity,
                                                     const EffectIntent& effect) const {
  if (!DBMgr::IsFeatureDBThreadContext() || !hooks_)
    return kUnsupported;
  NativeHooks::ImmutablePublication publication;
  if (!hooks_->SnapshotPublication(identity, Digest(), Digest(), publication) ||
      !SameOwner(publication.current, identity) || !SupportedEffect(publication.accepted, effect))
    return kIdentityMismatch;
  if (publication.accepted.node_kind == 2u) {
    if (!configuration_.reward.achievement_owner_installed ||
        !configuration_.reward.achievement_gate)
      return kUnsupported;
    return gm_achievement_db::ConfirmEffect(Database(publication.current, 2),
                                            Database(publication.current, 3),
                                            publication.current,
                                            effect,
                                            *configuration_.reward.achievement_gate);
  }
  if (effect.kind != kExpGageCredit)
    return kUnsupported;
  return gm_exp_gage_consumer::Confirmed(publication.current, effect);
}


bool ConcreteNativeRuntime::SubmitAchievementMails(CUser* user,
                                                   const Identity& current,
                                                   const Intent& intent) const {
  if (!OnOwnerThread() || FrozenUser(current) != user ||
      !configuration_.reward.achievement_owner_installed ||
      !configuration_.reward.achievement_gate || !ValidateAchievementIntent(intent))
    return false;
  if (intent.effects.size() == 1u)
    return true;
  if (!gm_native_mail::Enabled())
    return false;
  bool queued = true;
  for (size_t i = 1; i < intent.effects.size(); ++i) {
    const EffectIntent& effect = intent.effects[i];
    uint32_t node = 0;
    int category = 0, first = 0, last = 0;
    Bytes request;
    uint8_t token[16];
    if (!DecodeAchievementMail(
            intent.accepted_identity, effect, node, category, first, last, request, token) ||
        node != intent.node_id || !LegalAchievementMail(request))
      return false;
    SIG_MAILBOX_SEND_NEW_MAIL_TRACKED tracked = {};
    std::memcpy(&tracked.mail.request, &request[0], sizeof(tracked.mail.request));
    tracked.context.magic = MAILBOX_PERSISTENCE_CONTEXT_MAGIC;
    tracked.context.version = MAILBOX_PERSISTENCE_CONTEXT_VERSION;
    tracked.context.consumer = MAILBOX_PERSISTENCE_CONSUMER_GM_REWARD;
    std::memcpy(tracked.context.delivery_token, token, sizeof(token));
    tracked.context.receiver_charac_no = current.character_no;
    tracked.context.reward_item_id = tracked.mail.request.item_id;
    tracked.context.server_group = current.server_group;
    if (!gm_native_mail::Context(tracked.context, tracked.mail.request) ||
        !GlobalData::s_stream_pool || !GlobalData::msgq_mgr())
      return false;
    CStreamGuard stream(GlobalData::s_stream_pool->Acquire("gm_achievement_native_mail", 0), true);
    if (!stream.Get()) {
      queued = false;
      continue;
    }
    stream << static_cast<int>(128);
    stream << static_cast<int>(-1);
    void* target = stream.GetInBufferUntyped(sizeof(tracked));
    if (!target) {
      queued = false;
      continue;
    }
    std::memcpy(target, &tracked, sizeof(tracked));
    if (GlobalData::msgq_mgr()->put(MsgQueueMgr::DB_Q, stream) != 1)
      queued = false;
  }
  // The native DB consumer11 must independently verify journal+registered
  // business assets and physical postal/letter receipt. Queueing is not ACK.
  return queued;
}


bool ConcreteNativeRuntime::ReadPostimages(const NativeHooks::ImmutablePublication& publication,
                                           Intent& loaded,
                                           Bytes& exact,
                                           uint32_t& db2,
                                           uint32_t& db3) const {
  gm_reward_db::Integration integration = configuration_.reward;
  integration.access = hooks_;
  gm_reward_db::MySQLRewardStore store(publication.current.server_group, integration);
  Digest hash;
  const Result result =
      store.Load(publication.current, publication.accepted.entitlement_key, loaded, hash);
  Bytes accepted;
  if ((result != kReady && result != kCompleted) || hash != publication.hash ||
      !Encode(loaded, exact) || !Encode(publication.accepted, accepted) || exact != accepted ||
      !Masks(loaded, db2, db3))
    return false;
  for (size_t i = 0; i < loaded.domains.size(); ++i) {
    std::vector<Cell> actual;
    if (store.ReadDomain(publication.current, loaded.domains[i].domain, actual) != kReady ||
        actual != loaded.domains[i].desired)
      return false;
  }
  if (loaded.scope == 2u) {
    MySQL* database = Database(publication.current, 2);
    unsigned long long policy = 0;
    if (!database || !database->set_query("SELECT @@GLOBAL.innodb_flush_log_at_trx_commit") ||
        !database->exec_redacted() || database->get_n_rows() != 1 || !database->fetch() ||
        !database->get_ulonglong(0, policy) || policy != 1u)
      return false;
  }
  return true;
}


bool ConcreteNativeRuntime::LegacyStorageDurable(const Identity& identity,
                                                 const Digest& key,
                                                 const Digest& hash) const {
  if (!DBMgr::IsFeatureDBThreadContext() || !hooks_)
    return false;
  NativeHooks::ImmutablePublication publication;
  Intent loaded;
  Bytes exact;
  uint32_t db2 = 0, db3 = 0;
  if (!hooks_->SnapshotPublication(identity, key, hash, publication) ||
      !StorageSessionReady(Database(publication.current, 2)) ||
      (publication.accepted.encoding_version != 3u &&
       !StorageSessionReady(Database(publication.current, 3))) ||
      !ReadPostimages(publication, loaded, exact, db2, db3))
    return false;
  // FLUSH uses gm_legacy_durability's dedicated fresh connection. No caller
  // transaction is committed, and an old released step is never rewritten.
  if ((db2 && !gm_legacy_durability::FlushAndSync(Database(publication.current, 2), db2)) ||
      (db3 && !gm_legacy_durability::FlushAndSync(Database(publication.current, 3), db3)))
    return false;
  Intent after;
  Bytes after_exact;
  uint32_t after_db2 = 0, after_db3 = 0;
  if (!ReadPostimages(publication, after, after_exact, after_db2, after_db3) ||
      after_exact != exact || after_db2 != db2 || after_db3 != db3)
    return false;
  StorageProof proof;
  proof.current = publication.current;
  proof.key = key;
  proof.hash = hash;
  proof.postimages = exact;
  proof.db2_mask = db2;
  proof.db3_mask = db3;
  std::lock_guard<std::mutex> lock(proof_mutex_);
  storage_proofs_[Key(key)] = proof;
  return true;
}


bool ConcreteNativeRuntime::LegacyStorageProofValid(const Identity& identity,
                                                    const Digest& key,
                                                    const Digest& hash) const {
  if (!DBMgr::IsFeatureDBThreadContext() || !hooks_)
    return false;
  NativeHooks::ImmutablePublication publication;
  Bytes exact;
  uint32_t db2 = 0, db3 = 0;
  if (!hooks_->SnapshotPublication(identity, key, hash, publication) ||
      !Encode(publication.accepted, exact) || !Masks(publication.accepted, db2, db3))
    return false;
  std::lock_guard<std::mutex> lock(proof_mutex_);
  std::map<std::string, StorageProof>::const_iterator it = storage_proofs_.find(Key(key));
  return it != storage_proofs_.end() && SameSession(it->second.current, publication.current) &&
         it->second.key == key && it->second.hash == hash && it->second.postimages == exact &&
         it->second.db2_mask == db2 && it->second.db3_mask == db3;
}


bool ConcreteNativeRuntime::PublishAudit(CUser* user,
                                         const Identity& current,
                                         const Digest& job,
                                         uint16_t node,
                                         Result result,
                                         bool whole_batch) {
  if (!OnOwnerThread() || FrozenUser(current) != user || !hooks_)
    return false;
  NativeHooks::ImmutablePublication publication;
  if (!hooks_->SnapshotPublication(current, Digest(), Digest(), publication) ||
      !SameSession(current, publication.current) || publication.job != job)
    return false;
  uint16_t event = kAuditRejected;
  Digest key, hash;
  uint64_t revision = 0;
  if (result == kCompleted && !whole_batch) {
    event = kAuditCompletedStep;
    key = publication.accepted.entitlement_key;
    hash = publication.hash;
    revision = publication.revision;
    if (!publication.projected || publication.accepted.node_id != node ||
        !owner_->HasReleasedReceipt(user, current, key, hash, revision))
      return false;
  } else if (result == kHistoricalUnconfirmed && node && !whole_batch)
    event = kAuditHistorical;
  else if (result == kNoPending && whole_batch && !node)
    event = kAuditFinished;
  else if (node || whole_batch || result == kReady || result == kRetry || result == kStaging ||
           result == kReleased)
    return false;
  NativeAuditMessage message;
  if (!MakeNativeAudit(current,
                       job,
                       publication.request_hash,
                       key,
                       hash,
                       event,
                       node,
                       revision,
                       ++next_nonce_,
                       message))
    return false;
  const std::string token = Key(Copy(message.audit_key));
  bool queue = false;
  {
    std::lock_guard<std::mutex> lock(audit_mutex_);
    for (std::map<std::string, AuditPending>::iterator old = audit_pending_.begin();
         old != audit_pending_.end();)
      if (old->first != token && old->second.acknowledged &&
          SameSession(gm_reward_db::DecodeIdentity(old->second.message.current), current))
        audit_pending_.erase(old++);
      else
        ++old;
    std::map<std::string, AuditPending>::iterator it = audit_pending_.find(token);
    if (it != audit_pending_.end()) {
      NativeAuditMessage comparable = message;
      comparable.nonce = it->second.message.nonce;
      if (!SameAudit(comparable, it->second.message))
        return false;
      if (it->second.acknowledged)
        return true;
      if (MonotonicMilliseconds() - it->second.sent_at < 1000u)
        return false;
      message = it->second.message;
      it->second.sent_at = MonotonicMilliseconds();
      queue = true;
    } else {
      if (audit_pending_.size() >= 4096u)
        return false;
      AuditPending pending;
      pending.message = message;
      pending.acknowledged = false;
      pending.sent_at = MonotonicMilliseconds();
      audit_pending_[token] = pending;
      queue = true;
    }
  }
  if (queue)
    (void)QueueNativeAudit(message);
  return false; // Only an exact persisted private ACK returns success.
}


bool ConcreteNativeRuntime::AuthorizeAudit(const NativeAuditMessage& message) const {
  if (!hooks_ || !ValidateNativeAudit(message, false))
    return false;
  NativeHooks::ImmutablePublication publication;
  const Identity identity = gm_reward_db::DecodeIdentity(message.current);
  if (!hooks_->SnapshotPublication(identity, Digest(), Digest(), publication) ||
      !SameSession(identity, publication.current) || publication.job != Copy(message.job_key) ||
      publication.request_hash != Copy(message.request_hash))
    return false;
  std::lock_guard<std::mutex> lock(audit_mutex_);
  std::map<std::string, AuditPending>::const_iterator it =
      audit_pending_.find(Key(Copy(message.audit_key)));
  return it != audit_pending_.end() && SameAudit(it->second.message, message);
}


bool ConcreteNativeRuntime::AcceptAuditReply(CUser* user, const NativeAuditMessage& reply) {
  if (!OnOwnerThread() || !ValidateNativeAudit(reply, true) ||
      FrozenUser(gm_reward_db::DecodeIdentity(reply.current)) != user)
    return false;
  std::lock_guard<std::mutex> lock(audit_mutex_);
  std::map<std::string, AuditPending>::iterator it =
      audit_pending_.find(Key(Copy(reply.audit_key)));
  if (it == audit_pending_.end() || !SameAudit(it->second.message, reply))
    return false;
  if (reply.result == kCompleted + 1u)
    it->second.acknowledged = true;
  return it->second.acknowledged;
}


void ConcreteNativeRuntime::Detached(const Identity& identity) {
  if (!OnOwnerThread())
    return;
  if (frozen_sink_)
    frozen_sink_->Detached(identity);
  {
    std::lock_guard<std::mutex> guid_lock(guid_mutex_);
    for (std::map<std::string, GuidPending>::iterator pending = guid_pending_.begin();
         pending != guid_pending_.end();)
      if (SameSession(gm_reward_db::DecodeIdentity(pending->second.request.current), identity))
        guid_pending_.erase(pending++);
      else
        ++pending;
  }
  for (std::map<CUser*, Frozen>::iterator it = frozen_.begin(); it != frozen_.end();)
    if (SameSession(it->second.identity, identity))
      frozen_.erase(it++);
    else
      ++it;
  {
    std::lock_guard<std::mutex> lock(raw_load_mutex_);
    std::map<int, OwnerPairPermit>::iterator pair = owner_pair_permits_.find(identity.routing_user);
    if (pair != owner_pair_permits_.end() && SameSession(pair->second.current, identity))
      owner_pair_permits_.erase(pair);
    for (std::map<uint64_t, RawReadPermit>::iterator read = raw_reads_.begin();
         read != raw_reads_.end();)
      if (SameSession(gm_reward_db::DecodeIdentity(read->second.first.identity), identity))
        raw_reads_.erase(read++);
      else
        ++read;
    for (std::map<std::string, RawLoadPermit>::iterator it = raw_load_permits_.begin();
         it != raw_load_permits_.end();)
      if (SameSession(it->second.proof.identity, identity))
        raw_load_permits_.erase(it++);
      else
        ++it;
  }
  {
    std::lock_guard<std::mutex> lock(proof_mutex_);
    for (std::map<std::string, StorageProof>::iterator it = storage_proofs_.begin();
         it != storage_proofs_.end();)
      if (SameSession(it->second.current, identity))
        storage_proofs_.erase(it++);
      else
        ++it;
  }
  std::lock_guard<std::mutex> lock(audit_mutex_);
  for (std::map<std::string, AuditPending>::iterator it = audit_pending_.begin();
       it != audit_pending_.end();)
    if (SameSession(gm_reward_db::DecodeIdentity(it->second.message.current), identity))
      audit_pending_.erase(it++);
    else
      ++it;
}


} // namespace gm_web_job
