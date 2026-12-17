#include "db_ninja116_weapon.h"
#include "ninja116_weapon_codec.h"
#include "event116_policy.h"
#include "event11_schedule_runtime.h"
#include "event11_inventory_snapshot.h"
#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/common/datamanager/dnf_lex.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/inventory/item_timeout_runtime.h"
#include "infra/log/format/log_manager.h"
#include "old_game/activity/reward/increase_chance_lottery_runtime.h"
#include "old_game/economy/equipment/cn_rental_runtime.h"
#include "old_game/appearance/avatar/avatar_emblem_mutation_runtime.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"
#include "old_game/dungeon/raid/raid_inventory_reward.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/security/policy/checksum.h"
#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace ninja116_weapon_runtime {
namespace {
namespace db = ninja116_weapon_db;
namespace policy = ninja116_weapon_codec;

struct SessionState {
  CUser* owner;
  uint32_t unique, account, character, token;
  int group;
  bool loaded, waiting, lock_owned, requested, failed, applied;
  uint32_t expected_operation, retry_seconds;
  db::Message snapshot;
  lottery_transaction::InventoryEffectJournal effects;
  std::chrono::steady_clock::time_point began, last_retry;


  SessionState()
      : owner(0), unique(0), account(0), character(0), token(0), group(-1), loaded(false),
        waiting(false), lock_owned(false), requested(false), failed(false), applied(false),
        expected_operation(0), retry_seconds(2), began(std::chrono::steady_clock::now()),
        last_retry(began) {
    std::memset(&snapshot, 0, sizeof(snapshot));
  }


};

std::map<int, std::unique_ptr<SessionState>> states;
std::atomic<uint32_t> next_session(1);
std::set<int> schema_unavailable_groups; // Disabled until an audited restart.
bool rule_loaded = false, rule_valid = false, normal_only = false;
event116::Rule rule;


bool RuleReady() {
  if (rule_loaded)
    return rule_valid;
  rule_loaded = true;
  if (!normal_only || !loadRDARScriptFile("Event/", "decidelevelupevent.evt"))
    return false;
  std::vector<event116::Token> tokens;
  bool ok = true;
  for (unsigned i = 0; i < 2048; ++i) {
    DNFLEX_TOKEN t = g_dnfLex.getToken();
    if (t == DNF_TOK_EOF)
      break;
    if (t == DNF_TOK_TYPE)
      tokens.push_back(event116::Token(event116::Token::Tag, g_dnfLex.getType()));
    else if (t == DNF_TOK_DECIMAL)
      tokens.push_back(event116::Token(g_dnfLex.getDecimal()));
    else if (t == DNF_TOK_STRING)
      tokens.push_back(event116::Token(event116::Token::String, g_dnfLex.getString()));
    else {
      ok = false;
      break;
    }
    if (i == 2047)
      ok = false;
  }
  unloadRDARScriptFile();
  rule_valid = ok && event116::ParseRule(tokens, rule) && rule.request_item == db::kReward &&
               rule.request_count == 1;
  CItem* p = G_CDataManager() ? G_CDataManager()->find_item(db::kReward) : 0;
  rule_valid = rule_valid && p && p->vtable_ && p->is_stackable() && p->getUsableLevel() == 1 &&
               p->getUsablePeriod() == 1 && p->getExpirationDate() == 0 &&
               static_cast<CStackableItem*>(p)->getStackableLimit() == 1;
  return rule_valid;
}


bool CharacterEligible(CUser* u) {
  const _Charac_info* c = u ? u->getCurCharacR() : 0;
  return c && rule_valid &&
         event116::RewardEligible(rule,
                                  true,
                                  c->fields_.job_,
                                  static_cast<unsigned char>(c->fields_.grow_type_.growth_type) &
                                      15,
                                  static_cast<long>(c->fields_.create_time_),
                                  normal_only);
}


bool Identity(CUser* u, const SessionState& s) {
  return u && u == s.owner && u->get_unique_id() == s.unique && u->get_acc_id() > 0 &&
         static_cast<uint32_t>(u->get_acc_id()) == s.account && u->getCurCharacNo() > 0 &&
         static_cast<uint32_t>(u->getCurCharacNo()) == s.character &&
         u->GetServerGroup() == s.group;
}


bool ReplyIdentity(CUser* u, const SessionState& s, const db::Message& m) {
  return Identity(u, s) && m.user_idx == u->GetUID() && m.unique_id == s.unique &&
         m.account_id == s.account && m.character_id == s.character && m.server_group == s.group &&
         m.session_token == s.token && m.campaign_id == db::kCampaign && m.magic == db::kMagic &&
         m.version == db::kVersion;
}


bool OwnsDataLoadLock(CUser* u) {
  if (!u || u->GetUID() < 0)
    return false;
  const auto entry = states.find(u->GetUID());
  if (entry == states.end() || !entry->second)
    return false;
  const SessionState& session = *entry->second;
  return Identity(u, session) && session.lock_owned && !session.failed && session.token != 0 &&
         ReplyIdentity(u, session, session.snapshot);
}


bool OtherOwner(CUser* u) {
  return cn_rental::HasPendingUser(u->GetUID()) ||
         avatar_emblem_mutation::HasPendingUser(u->GetUID()) ||
         increase_chance_lottery::HasPendingUser(u->GetUID()) ||
         expert_job_giveup::HasPendingUser(u) || raid_inventory_reward::HasPendingUser(u->GetUID());
}


bool ChannelAllowed() {
  GameWorld* w = G_GameWorld();
  if (!w)
    return false;
  // Exact target CharacterStatus channel-type exclusions at0x213BD50 and
  // integrated-channel test0xFC8B10. Do not substitute a level/grow flag.
  return db::ChannelAllowed(w->GetChannelType());
}


void Init(db::Message& m, CUser* u, const SessionState& s, uint32_t operation) {
  std::memset(&m, 0, sizeof(m));
  m.magic = db::kMagic;
  m.version = db::kVersion;
  m.operation = operation;
  m.user_idx = u->GetUID();
  m.server_group = s.group;
  m.unique_id = s.unique;
  m.account_id = s.account;
  m.character_id = s.character;
  m.session_token = s.token;
  m.campaign_id = db::kCampaign;
  m.channel_type = G_GameWorld() ? G_GameWorld()->GetChannelType() : -1;
}


bool SendBody(CUser* u, const policy::Body& body) {
  PacketBuf b;
  if (!policy::BuildPacket(body, b))
    return false;
  PacketGuard p(&b);
  return u->Send(p) != 0;
}


void Error(CUser* u, uint8_t error = 1) {
  policy::Body b;
  if (u && policy::BuildFailureBody(error, &b))
    (void)SendBody(u, b);
}


void Noti(CUser* u, bool claimed) {
  policy::Body b;
  if (u && policy::BuildClaimedBody(claimed, &b))
    (void)SendBody(u, b);
}


void Unlock(CUser* u, SessionState& s) {
  if (s.lock_owned && Identity(u, s)) {
    (void)u->unlock4DataLoad();
    s.lock_owned = false;
  }
}


void Fail(CUser* u, SessionState& s) {
  s.failed = true;
  if (Identity(u, s)) {
    LogManager::logFormat(1,
                          __FILE__,
                          __FUNCTION__,
                          __LINE__,
                          "[EVENT116_WEAPON] conflict account=%u char=%u group=%d phase=%u "
                          "token=%llu; no recovery mutation",
                          s.account,
                          s.character,
                          s.group,
                          s.snapshot.phase,
                          static_cast<unsigned long long>(s.snapshot.reservation_token));
    if (!s.lock_owned) {
      (void)u->lock4DataLoad();
      s.lock_owned = true;
    }
    increase_chance_lottery::InvalidateCharacterCache(u);
    u->DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
  }
}


bool Hash(CUser* u, const CInventory& inventory, uint8_t output[32]) {
  return u && event11_inventory_snapshot::Hash(*u, inventory, output);
}


bool Matches(CUser* u, const db::Plan& p, bool after) {
  uint8_t hash[32];
  const CInventory* i = u->getCurCharacInvenR();
  return i && i->GetEventCoin() >= 0 && static_cast<uint32_t>(i->GetEventCoin()) == p.event_coin &&
         Hash(u, *i, hash) && !std::memcmp(hash, after ? p.after_sha : p.before_sha, 32);
}


int Plan(CUser* u, SessionState& s, db::Plan& out) {
  const CInventory* live = u->getCurCharacInvenR();
  CItem* prototype = G_CDataManager() ? G_CDataManager()->find_item(db::kReward) : 0;
  if (!live || !prototype || !prototype->vtable_ || !prototype->is_stackable() ||
      live->GetEventCoin() < 0 || !CharacterEligible(u) ||
      !prototype->check_low_level(u->get_charac_level()) ||
      !prototype->check_job_type(u->get_charac_job()))
    return 1;
  InventoryMemory memory;
  CInventory shadow;
  shadow.SetInventoryMemory(&memory);
  if (!shadow.copy_transaction_state(*live))
    return 1;
  shadow.detach_transaction_observers();
  Inven_Item item;
  item.item_id_ = db::kReward;
  prototype->vtable_->make_item(prototype, item);
  item.set_add_info(1);
  if (item.IsCreatureItemType() || _checkTimeoutItem(item))
    return 1;
  s.effects.Clear();
  const int slot = lottery_transaction::PreviewInsertInventoryItem(
      shadow, item, static_cast<eItemAddReason>(13), s.effects);
  if (slot < 0)
    return 204;
  if (slot >= oldsrv::config::kMainInventoryPrimaryItemCount)
    return 1;
  db::Plan p;
  std::memset(&p, 0, sizeof(p));
  p.origin_group = s.group;
  p.origin_character = s.character;
  p.slot = static_cast<uint16_t>(slot);
  p.event_coin = static_cast<uint32_t>(live->GetEventCoin());
  bool changed = false;
  for (int i = 0; i < oldsrv::config::kMainInventoryItemCount; ++i) {
    const Inven_Item *a = live->GetInvenRef(1, i), *b = shadow.GetInvenRef(1, i);
    if (!a || !b)
      return 1;
    if (!std::memcmp(a, b, sizeof(Inven_Item)))
      continue;
    if (i != slot || changed)
      return 1;
    changed = true;
    std::memcpy(p.before_item, a, sizeof(Inven_Item));
    std::memcpy(p.after_item, b, sizeof(Inven_Item));
  }
  if (!changed || !Hash(u, *live, p.before_sha) || !Hash(u, shadow, p.after_sha) ||
      !db::HashPlan(p) || !db::ValidPlan(p) || !s.effects.Prepare(*u))
    return 1;
  out = p;
  return 0;
}


bool CancelExpired(CUser* u, SessionState& s, const db::Message& m) {
  if (!Identity(u, s) || !s.lock_owned || m.application_started || OtherOwner(u) ||
      !Matches(u, m.plan, false) || Matches(u, m.plan, true) ||
      db::ExpiresAt(m.plan) > std::time(0))
    return false;
  s.snapshot = m;
  s.snapshot.operation = db::kCancelExpired;
  s.snapshot.code = db::kOk;
  s.expected_operation = db::kCancelExpired;
  s.waiting = true;
  s.last_retry = std::chrono::steady_clock::now();
  // No SaveInventory here: a stale preimage must not overwrite an already
  // delivered postimage. The DB12 fence rereads persistence AFTER old saves.
  return db::QueueCancelExpiredAfterLegacy(s.snapshot);
}


bool Apply(CUser* u, SessionState& s, const db::Message& m) {
  const db::Plan& p = m.plan;
  if (m.application_started != 1 || !db::ValidPlan(p) || p.origin_character != s.character ||
      p.origin_group != s.group)
    return false;
  if (!CharacterEligible(u))
    return false;
  if (db::ExpiresAt(p) <= std::time(0) && !Matches(u, p, true))
    return false;
  if (!Matches(u, p, true)) {
    if (!Matches(u, p, false))
      return false;
    CInventory* live = u->getCurCharacInvenW();
    InventoryMemory before_memory, after_memory;
    CInventory before, after;
    before.SetInventoryMemory(&before_memory);
    after.SetInventoryMemory(&after_memory);
    if (!before.copy_transaction_state(*live) || !after.copy_transaction_state(*live))
      return false;
    after.detach_transaction_observers();
    Inven_Item* slot = after.GetInvenRef(1, p.slot);
    if (!slot)
      return false;
    std::memcpy(slot, p.after_item, sizeof(Inven_Item));
    uint8_t hash[32];
    if (!Hash(u, after, hash) || std::memcmp(hash, p.after_sha, 32) ||
        !live->commit_transaction_state(before, after))
      return false;
  }
  // A replay uses the exact persisted item bytes; no GUID/duration reroll.
  if (!s.applied) {
    s.effects.Clear();
    Inven_Item item;
    std::memcpy(&item, p.after_item, sizeof(item));
    s.effects.RecordItemAdd(1, item.add_info_, 1, item, 13);
    if (!s.effects.Prepare(*u))
      return false;
  }
  s.applied = true;
  s.snapshot = m;
  s.snapshot.operation = db::kFinalize;
  s.snapshot.code = db::kOk;
  s.expected_operation = db::kFinalize;
  s.waiting = true;
  s.last_retry = std::chrono::steady_clock::now();
  return event11_inventory_snapshot::Save(u, 116) == 1 &&
         db::QueueFinalizeAfterInventory(s.snapshot);
}


bool StartOrResume(CUser* u, SessionState& s, const db::Message& m) {
  if (m.application_started)
    return Apply(u, s, m);
  if (db::ExpiresAt(m.plan) <= std::time(0))
    return CancelExpired(u, s, m);
  if (!Identity(u, s) || !s.lock_owned || OtherOwner(u) || !CharacterEligible(u) ||
      !Matches(u, m.plan, false))
    return false;
  s.snapshot = m;
  s.snapshot.operation = db::kBeginApply;
  s.snapshot.code = db::kOk;
  s.expected_operation = db::kBeginApply;
  s.waiting = true;
  s.last_retry = std::chrono::steady_clock::now();
  return db::QueueBeginApplyAfterLegacy(s.snapshot);
}


void BeginLoad(CUser* u) {
  if (!u || u->GetUID() < 0 || u->get_acc_id() <= 0 || u->getCurCharacNo() <= 0 ||
      u->GetServerGroup() < 0 || u->GetServerGroup() >= 18 || !u->getCurCharacInvenR() ||
      u->isLocked4DataLoad() || OtherOwner(u) || !rule_loaded || !rule_valid ||
      schema_unavailable_groups.count(u->GetServerGroup()))
    return;
  std::unique_ptr<SessionState> entry(new SessionState());
  SessionState& s = *entry;
  std::map<int, std::unique_ptr<SessionState>>::const_iterator old = states.find(u->GetUID());
  if (old != states.end() && Identity(u, *old->second))
    s.retry_seconds = old->second->retry_seconds;
  s.owner = u;
  s.unique = u->get_unique_id();
  s.account = u->get_acc_id();
  s.character = u->getCurCharacNo();
  s.group = u->GetServerGroup();
  s.token = next_session.fetch_add(1);
  if (!s.token)
    s.token = next_session.fetch_add(1);
  Init(s.snapshot, u, s, db::kLoad);
  s.expected_operation = db::kLoad;
  s.waiting = true;
  if (!u->lock4DataLoad())
    return;
  s.lock_owned = true;
  states[u->GetUID()] = std::move(entry);
  if (!db::Queue(s.snapshot)) {
    s.waiting = false;
    Unlock(u, s);
    s.last_retry = std::chrono::steady_clock::now();
  }
}


} // namespace


bool Initialize(bool normal_server) {
  if (!event11_inventory_snapshot::RegisterOwner(116, &OwnsDataLoadLock))
    return false;
  if (rule_loaded)
    return rule_valid && normal_only == normal_server;
  normal_only = normal_server;
  return RuleReady();
}


bool NormalOnlyServer() {
  return normal_only && rule_valid;
}


bool IsReadyForUser(CUser* u) {
  if (!u || !rule_loaded || !rule_valid || !CharacterEligible(u) || !ChannelAllowed() ||
      !cn12_event11::runtime::IsScheduled(116, std::time(0)))
    return false;
  std::map<int, std::unique_ptr<SessionState>>::const_iterator i = states.find(u->GetUID());
  return i != states.end() && Identity(u, *i->second) && i->second->loaded && !i->second->waiting &&
         !i->second->failed && i->second->snapshot.phase != db::kPrepared;
}


bool HasPendingUser(int uid) {
  std::map<int, std::unique_ptr<SessionState>>::const_iterator i = states.find(uid);
  return i != states.end() && (i->second->waiting || i->second->lock_owned);
}


void OnCharacterReady(CUser* u) {
  if (!u || u->GetUID() < 0 || HasPendingUser(u->GetUID()))
    return;
  Noti(u, true); // Loading/unavailable is not permission to click the claim.
  // Retain a selection for retry when another login owner currently owns
  // the shared load lock. No full-world scan and no lost one-shot hook.
  std::unique_ptr<SessionState> entry(new SessionState());
  SessionState& s = *entry;
  s.owner = u;
  s.unique = u->get_unique_id();
  s.account = u->get_acc_id();
  s.character = u->getCurCharacNo();
  s.group = u->GetServerGroup();
  s.failed = schema_unavailable_groups.count(s.group) != 0;
  states[u->GetUID()] = std::move(entry);
  BeginLoad(u);
}


void OnDisconnect(CUser* u) {
  if (!u)
    return;
  std::map<int, std::unique_ptr<SessionState>>::iterator i = states.find(u->GetUID());
  if (i != states.end() && Identity(u, *i->second)) {
    // A late DB_Q snapshot/finalize may outlive this connection. A cached
    // pre-claim character must not be admitted after that durable update.
    if (i->second->waiting || i->second->applied || i->second->snapshot.phase == db::kPrepared)
      increase_chance_lottery::InvalidateCharacterCache(u);
    states.erase(i);
  }
}


int OnRequest(CUser* u, PacketBuf& packet) {
  if (!u || !policy::ReadEmptyRequest(packet)) {
    Error(u);
    return 0;
  }
  std::map<int, std::unique_ptr<SessionState>>::iterator i = states.find(u->GetUID());
  if (i == states.end() || !Identity(u, *i->second) || !i->second->loaded || i->second->waiting ||
      i->second->failed || u->isLocked4DataLoad() || u->CheckInTrade() || OtherOwner(u) ||
      !rule_loaded || !rule_valid || !cn12_event11::runtime::IsScheduled(116, std::time(0)) ||
      !ChannelAllowed() || u->get_state() != 3) {
    Error(u);
    return 0;
  }
  SessionState& s = *i->second;
  if (s.snapshot.phase != db::kUnclaimed || !CharacterEligible(u)) {
    Error(u);
    return 0;
  }
  db::Message request;
  Init(request, u, s, db::kPrepare);
  request.expected_version = s.snapshot.state_version;
  if (!u->lock4DataLoad()) {
    Error(u);
    return 0;
  }
  s.lock_owned = true;
  const int plan_result = Plan(u, s, request.plan);
  if (plan_result) {
    s.effects.Clear();
    Unlock(u, s);
    Error(u, plan_result);
    return 0;
  }
  s.snapshot = request;
  s.expected_operation = db::kPrepare;
  s.waiting = true;
  s.requested = true;
  s.applied = false;
  s.began = std::chrono::steady_clock::now();
  if (event11_inventory_snapshot::Save(u, 116) != 1 || !db::QueuePrepareAfterInventory(request)) {
    s.waiting = false;
    s.loaded = false;
    s.requested = false;
    s.last_retry = s.began;
    Unlock(u, s);
    Error(u);
  }
  return 0;
}


void OnDatabaseResult(CUser* u, const db::Message& m) {
  if (!u)
    return;
  std::map<int, std::unique_ptr<SessionState>>::iterator i = states.find(u->GetUID());
  if (i == states.end())
    return;
  SessionState& s = *i->second;
  if (!ReplyIdentity(u, s, m) || !s.waiting || s.failed || m.operation != s.expected_operation)
    return;
  if (m.code == db::kPending && m.operation == db::kFinalize) {
    s.last_retry = std::chrono::steady_clock::now();
    return;
  }
  if (m.code != db::kOk) {
    if (m.code == db::kSchemaUnavailable &&
        (m.operation == db::kLoad || m.operation == db::kPrepare)) {
      schema_unavailable_groups.insert(s.group);
      s.waiting = false;
      s.loaded = false;
      s.failed = true;
      s.requested = false;
      Unlock(u, s);
      if (m.operation == db::kPrepare)
        Error(u);
      return;
    }
    // No grant has been applied during Load/Prepare: normal database
    // unavailable, stale preimage or another claimant is retryable. A
    // prepared record may have committed despite an uncertain reply; the
    // next Load recovers that record instead of submitting a second grant.
    if ((m.operation == db::kLoad && m.code != db::kConflict) || m.operation == db::kPrepare) {
      s.waiting = false;
      s.loaded = false;
      s.requested = false;
      s.last_retry = std::chrono::steady_clock::now();
      if (m.code == db::kDatabaseError)
        s.retry_seconds = s.retry_seconds < 30 ? s.retry_seconds * 2 : 60;
      Unlock(u, s);
      if (m.operation == db::kPrepare)
        Error(u);
      return;
    }
    Fail(u, s);
    return;
  }
  if (m.operation == db::kLoad) {
    s.snapshot = m;
    s.loaded = true;
    s.waiting = false;
    s.retry_seconds = 2;
    if (m.phase == db::kPrepared && m.plan.origin_character == s.character &&
        m.plan.origin_group == s.group) {
      if (!StartOrResume(u, s, m))
        Fail(u, s);
      return;
    }
    Unlock(u, s);
    Noti(u,
         m.phase != db::kUnclaimed || !CharacterEligible(u) ||
             !cn12_event11::runtime::IsScheduled(116, std::time(0)));
    return;
  }
  if (m.operation == db::kPrepare) {
    if (m.phase != db::kPrepared || m.expected_version != s.snapshot.expected_version ||
        m.reservation_token != m.expected_version + 1 || m.state_version != m.reservation_token ||
        std::memcmp(&m.plan, &s.snapshot.plan, sizeof(m.plan))) {
      Fail(u, s);
      return;
    }
    Noti(u, true);
    if (!StartOrResume(u, s, m))
      Fail(u, s);
    return;
  }
  if (m.operation == db::kBeginApply) {
    if (m.phase != db::kPrepared || m.application_started != 1 ||
        m.reservation_token != s.snapshot.reservation_token ||
        m.state_version != s.snapshot.state_version ||
        std::memcmp(&m.plan, &s.snapshot.plan, sizeof(m.plan)) || !Apply(u, s, m))
      Fail(u, s);
    return;
  }
  if (m.operation == db::kFinalize) {
    if (m.phase != db::kCommitted || m.reservation_token != s.snapshot.reservation_token ||
        m.state_version != s.snapshot.state_version + 1 ||
        m.expected_version != s.snapshot.expected_version ||
        std::memcmp(&m.plan, &s.snapshot.plan, sizeof(m.plan)) || !Matches(u, m.plan, true)) {
      Fail(u, s);
      return;
    }
    s.snapshot = m;
    s.waiting = false;
    s.loaded = true;
    s.effects.Publish(*u);
    s.effects.Clear();
    u->SendUpdateItem(
        static_cast<CUser::eSendTarget>(1), static_cast<ENUM_ITEMSPACE>(0), m.plan.slot);
    Unlock(u, s);
    Noti(u, true);
    if (s.requested) {
      policy::Body success;
      if (policy::BuildReply(0, &success))
        (void)SendBody(u, success);
      s.requested = false;
    }
  }
  if (m.operation == db::kCancelExpired) {
    if (m.phase != db::kUnclaimed || m.reservation_token ||
        m.state_version != s.snapshot.state_version + 1 || !Matches(u, s.snapshot.plan, false)) {
      Fail(u, s);
      return;
    }
    s.snapshot = m;
    s.waiting = false;
    s.loaded = true;
    s.effects.Clear();
    Unlock(u, s);
    Noti(u, !CharacterEligible(u) || !cn12_event11::runtime::IsScheduled(116, std::time(0)));
    if (s.requested)
      Error(u);
    s.requested = false; // New expiry only on the next explicit click.
  }
}


void Tick() {
  CGameManager* manager = G_CGameManager();
  if (!manager)
    return;
  const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
  std::vector<int> reload;
  for (std::map<int, std::unique_ptr<SessionState>>::iterator i = states.begin();
       i != states.end();) {
    SessionState& s = *i->second;
    CUser* u = manager->getUser(i->first, 0);
    if (!Identity(u, s)) {
      states.erase(i++);
      continue;
    }
    ++i;
    if (s.failed || schema_unavailable_groups.count(s.group))
      continue;
    if (!s.waiting) {
      if (!s.loaded && now - s.last_retry >= std::chrono::seconds(s.retry_seconds))
        reload.push_back(u->GetUID());
      continue;
    }
    if (now - s.began > std::chrono::seconds(30)) {
      Fail(u, s);
      continue;
    }
    if (s.expected_operation == db::kFinalize && now - s.last_retry >= std::chrono::seconds(2)) {
      s.last_retry = now;
      if (!db::QueueFinalizeAfterInventory(s.snapshot))
        Fail(u, s);
    }
    if (s.expected_operation == db::kCancelExpired &&
        now - s.last_retry >= std::chrono::seconds(2)) {
      s.last_retry = now;
      if (!db::QueueCancelExpiredAfterLegacy(s.snapshot))
        Fail(u, s);
    }
    if (s.expected_operation == db::kBeginApply && now - s.last_retry >= std::chrono::seconds(2)) {
      s.last_retry = now;
      if (!db::QueueBeginApplyAfterLegacy(s.snapshot))
        Fail(u, s);
    }
  }
  for (size_t i = 0; i < reload.size(); ++i) {
    CUser* u = manager->getUser(reload[i], 0);
    if (u)
      BeginLoad(u);
  }
}


} // namespace ninja116_weapon_runtime
