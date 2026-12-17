#include "db_event363.h"
#include "event11_schedule_runtime.h"
#include "event11_inventory_snapshot.h"
#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/game_manager.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/common/datamanager/dnf_lex.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/inventory/item_timeout_runtime.h"
#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/activity/reward/increase_chance_lottery_runtime.h"
#include "old_game/economy/equipment/cn_rental_runtime.h"
#include "old_game/appearance/avatar/avatar_emblem_mutation_runtime.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"
#include "old_game/dungeon/raid/raid_inventory_reward.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/security/policy/checksum.h"
#include "infra/log/format/clog.h"
#include <atomic>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <vector>

namespace event363_runtime {
namespace {
namespace db = event363_db;
typedef std::chrono::steady_clock Clock;

struct Session {
  CUser* owner;
  uint32_t unique, account, character, token;
  int group;
  bool loaded, waiting, locked, requested, failed, applied, dirty;
  uint32_t expected, retry;
  db::Message snapshot;
  lottery_transaction::InventoryEffectJournal effects;
  Clock::time_point began, last;


  Session()
      : owner(0), unique(0), account(0), character(0), token(0), group(-1), loaded(false),
        waiting(false), locked(false), requested(false), failed(false), applied(false),
        dirty(false), expected(0), retry(2), began(Clock::now()), last(began) {
    std::memset(&snapshot, 0, sizeof(snapshot));
  }


};

struct ClearIntent {
  db::Message message;
  Clock::time_point last;
};

typedef std::tuple<int, uint32_t, uint64_t> ClearKey;
std::map<int, std::unique_ptr<Session>> sessions;
std::map<ClearKey, ClearIntent> clear_intents;
std::set<int> unavailable;
std::atomic<uint32_t> sequence(1);
event363::Rule rule;
bool initialized = false, ready = false;
ItemRule item_rules[9] = {};


uint32_t Next() {
  uint32_t n = sequence.fetch_add(1);
  return n ? n : sequence.fetch_add(1);
}


bool LoadRule() {
  if (!loadRDARScriptFile("Event/", "gunner2awakeningevent.evt"))
    return false;
  std::vector<event363::Token> tokens;
  bool ok = true;
  for (;;) {
    int n = 0;
    float f = 0;
    std::string s;
    DNFLEX_TOKEN t = ScanAll(&n, &f, &s);
    if (t == DNF_TOK_EOF)
      break;
    if (t == DNF_TOK_DECIMAL || t == DNF_TOK_HEXADECIMAL)
      tokens.push_back(event363::Token(n));
    else if (t == DNF_TOK_TYPE)
      tokens.push_back(event363::Token(3, s));
    else if (t == DNF_TOK_STRING)
      tokens.push_back(event363::Token(6, s));
    else {
      ok = false;
      break;
    }
    if (tokens.size() > 512) {
      ok = false;
      break;
    }
  }
  unloadRDARScriptFile();
  if (!ok || !event363::ParseRule(tokens, rule))
    return false;
  CDataManager* data = G_CDataManager();
  if (!data)
    return false;
  for (unsigned i = 0; i < event363::kGoals; ++i) {
    CItem* p = data->find_item(rule.item[i]);
    if (!p || !p->vtable_ || p->getUsablePeriod() < 0 || p->getUsablePeriod() > 365)
      return false;
    item_rules[i].stackable = p->is_stackable();
    item_rules[i].period = p->getUsablePeriod();
    if (i >= 5 && (!item_rules[i].stackable || item_rules[i].period))
      return false;
    if (i < 5 && item_rules[i].stackable && item_rules[i].period &&
        static_cast<CStackableItem*>(p)->getStackableLimit() != 1)
      return false;
  }
  return true;
}


bool Identity(CUser* u, const Session& s) {
  return u && u == s.owner && u->get_unique_id() == s.unique && u->get_acc_id() > 0 &&
         static_cast<uint32_t>(u->get_acc_id()) == s.account && u->getCurCharacNo() > 0 &&
         static_cast<uint32_t>(u->getCurCharacNo()) == s.character &&
         u->GetServerGroup() == s.group;
}


bool ReplyIdentity(CUser* u, const Session& s, const db::Message& m) {
  return Identity(u, s) && m.user_idx == u->GetUID() && m.unique_id == s.unique &&
         m.account_id == s.account && m.character_id == s.character && m.server_group == s.group &&
         m.session_token == s.token && m.campaign_id == db::kCampaign && m.magic == db::kMagic &&
         m.version == db::kVersion;
}


bool OwnsDataLoadLock(CUser* u) {
  if (!u || u->GetUID() < 0)
    return false;
  const auto entry = sessions.find(u->GetUID());
  if (entry == sessions.end() || !entry->second)
    return false;
  const Session& session = *entry->second;
  return Identity(u, session) && session.locked && !session.failed && session.token != 0 &&
         ReplyIdentity(u, session, session.snapshot);
}


bool CharacterEligible(CUser* u) {
  return ready && u && u->get_charac_job() == static_cast<int>(rule.job) &&
         u->get_charac_level() >= static_cast<int>(rule.minimum);
}


bool Open() {
  return ready && cn12_event11::runtime::IsScheduled(363, std::time(0));
}


bool OtherOwner(CUser* u) {
  return cn_rental::HasPendingUser(u->GetUID()) ||
         avatar_emblem_mutation::HasPendingUser(u->GetUID()) ||
         increase_chance_lottery::HasPendingUser(u->GetUID()) ||
         expert_job_giveup::HasPendingUser(u) || raid_inventory_reward::HasPendingUser(u->GetUID());
}


void Init(db::Message& m, CUser* u, const Session& s, uint32_t op) {
  std::memset(&m, 0, sizeof(m));
  m.magic = db::kMagic;
  m.version = db::kVersion;
  m.operation = op;
  m.user_idx = u->GetUID();
  m.unique_id = s.unique;
  m.account_id = s.account;
  m.character_id = s.character;
  m.server_group = s.group;
  m.session_token = s.token;
  m.campaign_id = db::kCampaign;
  m.utc_time = static_cast<uint32_t>(std::time(0));
  m.view_day = event363::BusinessDay(m.utc_time);
}


void Ack(CUser* u, uint8_t error) {
  if (!u)
    return;
  PacketBuf b;
  if (b.put_header(1, 678) != 1 || b.put_byte(error ? 0 : 1) != 1 ||
      (error && b.put_byte(error) != 1) || !b.finalize(true))
    return;
  PacketGuard p(&b);
  u->Send(p);
}


void Noti(CUser* u, const db::Message& m) {
  if (!u)
    return;
  const uint32_t today = event363::BusinessDay(static_cast<uint32_t>(std::time(0)));
  const uint32_t mask = m.view_day == today ? m.claimed_mask : (m.claimed_mask & 480u);
  const auto body = event363::Notification(m.clears, mask);
  if (body.empty())
    return;
  PacketBuf b;
  if (b.put_header(0, 615) != 1 ||
      b.put_binary(reinterpret_cast<const char*>(&body[0]), static_cast<int>(body.size())) != 1 ||
      !b.finalize(true))
    return;
  PacketGuard p(&b);
  u->Send(p);
}


void Error(CUser* u, uint32_t selector = 0, uint32_t code = 1) {
  (void)selector;
  Ack(u, static_cast<uint8_t>(code));
  if (!u)
    return;
  auto i = sessions.find(u->GetUID());
  if (i != sessions.end() && Identity(u, *i->second) && i->second->loaded)
    Noti(u, i->second->snapshot);
}


void SubmitBatch(const db::Message& m) {
  if (m.mail_count > 2)
    return;
  for (unsigned i = 0; i < m.mail_count; ++i) {
    const auto& e = m.mail[i];
    if (e.feature == 363 && e.account == m.account_id && e.request.server_group == m.server_group &&
        event11_remaining_mail::Valid(e))
      (void)event11_remaining_mail::Submit(e);
  }
}


void Unlock(CUser* u, Session& s) {
  if (s.locked && Identity(u, s)) {
    u->unlock4DataLoad();
    s.locked = false;
  }
}


void Fail(CUser* u, Session& s) {
  s.failed = true;
  if (Identity(u, s)) {
    if (!s.locked) {
      u->lock4DataLoad();
      s.locked = true;
    }
    increase_chance_lottery::InvalidateCharacterCache(u);
    u->DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
  }
}


bool Hash(CUser* u, const CInventory& inventory, uint8_t output[32]) {
  return u && event11_inventory_snapshot::Hash(*u, inventory, output);
}


bool Matches(CUser* u, const db::Plan& p, bool after) {
  uint8_t h[32];
  const CInventory* i = u->getCurCharacInvenR();
  return i && i->GetEventCoin() >= 0 && static_cast<uint32_t>(i->GetEventCoin()) == p.event_coin &&
         Hash(u, *i, h) && !std::memcmp(h, after ? p.after_sha : p.before_sha, 32);
}


bool Plan(CUser* u, Session& s, uint32_t selector, db::Plan& out) {
  if (selector >= 5)
    return false;
  const uint32_t reward = rule.item[selector];
  const CInventory* live = u->getCurCharacInvenR();
  CItem* prototype = G_CDataManager() ? G_CDataManager()->find_item(reward) : 0;
  if (!live || !prototype || !prototype->vtable_ || live->GetEventCoin() < 0)
    return false;
  InventoryMemory memory;
  CInventory shadow;
  shadow.SetInventoryMemory(&memory);
  if (!shadow.copy_transaction_state(*live))
    return false;
  shadow.detach_transaction_observers();
  Inven_Item item;
  item.item_id_ = reward;
  prototype->vtable_->make_item(prototype, item);
  if (item_rules[selector].stackable)
    item.set_add_info(1);
  if (item.IsCreatureItemType() || _checkTimeoutItem(item))
    return false;
  s.effects.Clear();
  const int slot = lottery_transaction::PreviewInsertInventoryItem(
      shadow, item, static_cast<eItemAddReason>(13), s.effects);
  if (slot < 0 || slot >= oldsrv::config::kMainInventoryPrimaryItemCount)
    return false;
  db::Plan p = {};
  p.origin_group = s.group;
  p.origin_character = s.character;
  p.selector = selector;
  p.day = event363::BusinessDay(static_cast<uint32_t>(std::time(0)));
  p.slot = static_cast<uint16_t>(slot);
  p.event_coin = live->GetEventCoin();
  bool changed = false;
  for (int n = 0; n < oldsrv::config::kMainInventoryItemCount; ++n) {
    const Inven_Item *a = live->GetInvenRef(1, n), *b = shadow.GetInvenRef(1, n);
    if (!a || !b)
      return false;
    if (!std::memcmp(a, b, sizeof(Inven_Item)))
      continue;
    if (n != slot || changed)
      return false;
    changed = true;
    std::memcpy(p.before_item, a, sizeof(Inven_Item));
    std::memcpy(p.after_item, b, sizeof(Inven_Item));
  }
  if (!changed || !Hash(u, *live, p.before_sha) || !Hash(u, shadow, p.after_sha) ||
      !db::HashPlan(p) || !db::ValidPlan(p) || !s.effects.Prepare(*u))
    return false;
  out = p;
  return true;
}


bool Apply(CUser* u, Session& s, const db::Message& m) {
  const db::Plan& p = m.plan;
  if (!s.locked || m.application_started != 1 || !db::ValidPlan(p) ||
      p.origin_character != s.character || p.origin_group != s.group || p.selector != m.selector ||
      p.day != m.claim_day)
    return false;
  if (!Matches(u, p, true)) {
    if (!Matches(u, p, false))
      return false;
    CInventory* live = u->getCurCharacInvenW();
    InventoryMemory bm, am;
    CInventory before, after;
    before.SetInventoryMemory(&bm);
    after.SetInventoryMemory(&am);
    if (!before.copy_transaction_state(*live) || !after.copy_transaction_state(*live))
      return false;
    after.detach_transaction_observers();
    Inven_Item* slot = after.GetInvenRef(1, p.slot);
    if (!slot)
      return false;
    std::memcpy(slot, p.after_item, sizeof(Inven_Item));
    uint8_t h[32];
    if (!Hash(u, after, h) || std::memcmp(h, p.after_sha, 32) ||
        !live->commit_transaction_state(before, after))
      return false;
  }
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
  s.expected = db::kFinalize;
  s.waiting = true;
  s.last = Clock::now();
  return event11_inventory_snapshot::Save(u, 363) == 1 && db::QueueFenced(s.snapshot);
}


bool StartOrResume(CUser* u, Session& s, const db::Message& m) {
  if (!s.locked || !Identity(u, s) || OtherOwner(u))
    return false;
  if (db::ExpiresAt(m.plan) <= std::time(0)) {
    s.snapshot = m;
    s.snapshot.operation = db::kCancelExpired;
    s.snapshot.code = db::kOk;
    s.expected = db::kCancelExpired;
    s.waiting = true;
    s.last = Clock::now();
    return db::QueueFenced(s.snapshot);
  }
  if (m.application_started)
    return Apply(u, s, m);
  if (!Matches(u, m.plan, false) || Matches(u, m.plan, true))
    return false;
  s.snapshot = m;
  s.snapshot.operation = db::kBeginApply;
  s.snapshot.code = db::kOk;
  s.expected = db::kBeginApply;
  s.waiting = true;
  s.last = Clock::now();
  return db::QueueFenced(s.snapshot);
}


bool BuildMail(CUser* u, uint32_t selector, event11_remaining_mail::Envelope& e) {
  if (selector < 5 || selector >= 9 || !CharacterEligible(u))
    return false;
  CItem* p = G_CDataManager() ? G_CDataManager()->find_item(rule.item[selector]) : 0;
  if (!p || !p->vtable_ || !p->is_stackable() || p->getUsablePeriod() != 0)
    return false;
  Inven_Item item;
  item.item_id_ = rule.item[selector];
  p->vtable_->make_item(p, item);
  item.set_add_info(1);
  if (item.IsCreatureItemType())
    return false;
  InvenItemMailRecord record;
  std::memset(&record, 0, sizeof(record));
  item.ExportMailRecord(record);
  std::memset(&e, 0, sizeof(e));
  e.feature = 363;
  e.campaign = db::kCampaign;
  e.account = u->get_acc_id();
  e.logical1 = selector;
  auto& r = e.request;
  r.receiver_charac_no = u->getCurCharacNo();
  r.server_group = u->GetServerGroup();
  r.occ_time = 15;
  r.item_id = record.item_id;
  r.add_info = record.add_info;
  r.seal_flag = record.seal_flag;
  r.upgrade = record.item_attr;
  r.endurance = record.endurance;
  r.extend_info = record.extend_info;
  r.amplify_option = record.amplify_option;
  r.amplify_value = record.amplify_value;
  r.separate_upgrade = record.separate_upgrade;
  r.avatar_flag = record.avatar_flag ? 1 : 0;
  r.creature_flag = record.creature_flag ? 1 : 0;
  r.chronicle_value = record.chronicle_value;
  std::memcpy(r.item_guid, record.item_guid, sizeof(r.item_guid));
  std::memcpy(r.random_option, record.random_option, sizeof(r.random_option));
  std::strcpy(r.sender_charac_name, "Gunner Awakening");
  std::strcpy(r.letter_text, "Recommended dungeon milestone");
  r.letter_text_length = std::strlen(r.letter_text);
  return event11_remaining_mail::Seal(e);
}


void DriveMail(CUser* u, Session& s) {
  if (!s.loaded || s.waiting || s.failed || s.locked || !s.snapshot.due_mail_mask ||
      u->isLocked4DataLoad() || OtherOwner(u))
    return;
  unsigned selector = 5;
  while (selector < 9 && !(s.snapshot.due_mail_mask & (1u << selector)))
    ++selector;
  if (selector >= 9)
    return;
  db::Message m;
  Init(m, u, s, db::kReserveMail);
  m.selector = selector;
  if (!BuildMail(u, selector, m.envelope))
    return;
  s.snapshot = m;
  s.expected = db::kReserveMail;
  s.waiting = true;
  s.requested = false;
  s.began = s.last = Clock::now();
  if (!db::Queue(m)) {
    s.waiting = false;
    s.loaded = false;
  }
}


void BeginLoad(CUser* u) {
  if (!CharacterEligible(u) || u->GetUID() < 0 || u->get_state() != 3 || u->get_acc_id() <= 0 ||
      u->getCurCharacNo() <= 0 || u->GetServerGroup() < 0 || u->GetServerGroup() >= 18 ||
      !u->getCurCharacInvenR() || u->isLocked4DataLoad() || OtherOwner(u) ||
      unavailable.count(u->GetServerGroup()))
    return;
  std::unique_ptr<Session> entry(new Session());
  Session& s = *entry;
  auto prior = sessions.find(u->GetUID());
  if (prior != sessions.end() && Identity(u, *prior->second))
    s.retry = prior->second->retry;
  s.owner = u;
  s.unique = u->get_unique_id();
  s.account = u->get_acc_id();
  s.character = u->getCurCharacNo();
  s.group = u->GetServerGroup();
  s.token = Next();
  Init(s.snapshot, u, s, db::kLoad);
  s.expected = db::kLoad;
  s.waiting = true;
  if (!u->lock4DataLoad())
    return;
  s.locked = true;
  sessions[u->GetUID()] = std::move(entry);
  if (!db::Queue(s.snapshot)) {
    s.waiting = false;
    Unlock(u, s);
    s.last = Clock::now();
  }
}


} // namespace


const event363::Rule& Config() {
  return rule;
}


const ItemRule& ItemConfig(unsigned selector) {
  static const ItemRule invalid = {false, -1};
  return selector < 9 ? item_rules[selector] : invalid;
}


bool Initialize(bool mail_ready) {
  if (!event11_inventory_snapshot::RegisterOwner(363, &OwnsDataLoadLock))
    return false;
  if (!initialized) {
    initialized = true;
    ready = mail_ready && LoadRule() && event11_remaining_mail::SetListener(363, &OnMailResult);
  }
  return ready;
}


bool IsReadyForUser(CUser* u) {
  if (!CharacterEligible(u) || !Open())
    return false;
  auto i = sessions.find(u->GetUID());
  return i != sessions.end() && Identity(u, *i->second) && i->second->loaded &&
         !i->second->waiting && !i->second->failed;
}


bool HasPendingUser(int uid) {
  auto i = sessions.find(uid);
  return i != sessions.end() && (i->second->waiting || i->second->locked);
}


void OnCharacterReady(CUser* u) {
  if (!CharacterEligible(u) || u->GetUID() < 0 || HasPendingUser(u->GetUID()))
    return;
  std::unique_ptr<Session> p(new Session());
  Session& s = *p;
  s.owner = u;
  s.unique = u->get_unique_id();
  s.account = u->get_acc_id();
  s.character = u->getCurCharacNo();
  s.group = u->GetServerGroup();
  s.failed = unavailable.count(s.group) != 0;
  sessions[u->GetUID()] = std::move(p);
  BeginLoad(u);
}


void OnDisconnect(CUser* u) {
  if (!u)
    return;
  auto i = sessions.find(u->GetUID());
  if (i != sessions.end() && Identity(u, *i->second)) {
    if (i->second->waiting || i->second->applied || i->second->snapshot.phase == db::kPrepared)
      increase_chance_lottery::InvalidateCharacterCache(u);
    sessions.erase(i);
  }
}


int OnRequest(CUser* u, PacketBuf& p) {
  uint8_t bytes[1];
  uint32_t selector = 0;
  if (!u || p.get_binary(reinterpret_cast<char*>(bytes), sizeof(bytes)) != 1 ||
      !p.is_business_read_complete() || p.getLastError() != 0 ||
      !event363::ReadRequestBytes(bytes, sizeof(bytes), &selector)) {
    Error(u);
    return 0;
  }
  auto i = sessions.find(u->GetUID());
  if (i == sessions.end() || !Identity(u, *i->second) || !i->second->loaded || i->second->waiting ||
      i->second->failed || u->isLocked4DataLoad() || u->CheckInTrade() || OtherOwner(u) ||
      !Open() || u->get_state() != 3) {
    Error(u, selector);
    return 0;
  }
  Session& s = *i->second;
  const uint32_t today = event363::BusinessDay(static_cast<uint32_t>(std::time(0)));
  const uint32_t mask =
      s.snapshot.view_day == today ? s.snapshot.claimed_mask : s.snapshot.claimed_mask & 480u;
  if (!event363::Eligible(
          rule, selector, u->get_charac_job(), u->get_charac_level(), s.snapshot.clears, mask)) {
    Error(u, selector);
    return 0;
  }
  db::Message m;
  Init(m, u, s, db::kPrepare);
  m.selector = selector;
  m.claim_day = m.view_day;
  m.expected_version = s.snapshot.view_day == m.view_day ? s.snapshot.direct_versions[selector] : 0;
  if (!u->lock4DataLoad()) {
    Error(u, selector);
    return 0;
  }
  s.locked = true;
  if (!Plan(u, s, selector, m.plan)) {
    Unlock(u, s);
    Error(u, selector, 204);
    return 0;
  }
  if (m.plan.day != m.claim_day) {
    Unlock(u, s);
    s.dirty = true;
    Error(u, selector);
    return 0;
  }
  s.snapshot = m;
  s.expected = db::kPrepare;
  s.waiting = true;
  s.requested = true;
  s.applied = false;
  s.began = s.last = Clock::now();
  if (event11_inventory_snapshot::Save(u, 363) != 1 || !db::QueueFenced(m)) {
    s.waiting = false;
    s.loaded = false;
    s.requested = false;
    Unlock(u, s);
    Error(u, selector);
  }
  return 0;
}


void OnProperDungeonClear(CUser* u, uint64_t run) {
  if (!CharacterEligible(u) || !Open() || !run || u->GetUID() < 0 || u->get_acc_id() <= 0 ||
      u->getCurCharacNo() <= 0 || u->GetServerGroup() < 0 || u->GetServerGroup() >= 18 ||
      unavailable.count(u->GetServerGroup()))
    return;
  ClearKey key(u->GetServerGroup(), u->getCurCharacNo(), run);
  if (clear_intents.count(key))
    return;
  Session temporary;
  temporary.owner = u;
  temporary.unique = u->get_unique_id();
  temporary.account = u->get_acc_id();
  temporary.character = u->getCurCharacNo();
  temporary.group = u->GetServerGroup();
  temporary.token = Next();
  auto current = sessions.find(u->GetUID());
  const Session& owner =
      current != sessions.end() && Identity(u, *current->second) ? *current->second : temporary;
  ClearIntent intent;
  Init(intent.message, u, owner, db::kClear);
  intent.message.run_key = run;
  intent.last = Clock::now();
  clear_intents[key] = intent;
  (void)db::Queue(intent.message);
}


void OnDatabaseResult(CUser* u, const db::Message& m) {
  if (m.magic != db::kMagic || m.version != db::kVersion || m.campaign_id != db::kCampaign)
    return;
  if (m.code == db::kOk)
    SubmitBatch(m);
  if (m.operation == db::kClear) {
    if (!u && G_CGameManager())
      u = G_CGameManager()->getUser(m.user_idx, 0);
    auto i = clear_intents.find(ClearKey(m.server_group, m.character_id, m.run_key));
    if (i == clear_intents.end())
      return;
    const db::Message& sent = i->second.message;
    if (sent.account_id != m.account_id || sent.user_idx != m.user_idx ||
        sent.unique_id != m.unique_id || sent.session_token != m.session_token)
      return;
    if (m.code == db::kSchemaUnavailable)
      unavailable.insert(m.server_group);
    if (m.code == db::kOk || m.code == db::kUnavailable || m.code == db::kSchemaUnavailable)
      clear_intents.erase(i);
    auto s = u ? sessions.find(u->GetUID()) : sessions.end();
    if (m.code == db::kOk && s != sessions.end() && ReplyIdentity(u, *s->second, m)) {
      s->second->dirty = true;
      if (s->second->loaded && !s->second->waiting) {
        s->second->snapshot = m;
        Noti(u, m);
        DriveMail(u, *s->second);
      }
    }
    return;
  }
  if (!u)
    return;
  auto i = sessions.find(u->GetUID());
  if (i == sessions.end())
    return;
  Session& s = *i->second;
  if (!ReplyIdentity(u, s, m) || !s.waiting || s.failed || m.operation != s.expected)
    return;
  if (m.operation != db::kLoad &&
      (m.selector != s.snapshot.selector || m.claim_day != s.snapshot.claim_day))
    return;
  if (m.operation != db::kLoad && m.operation != db::kReserveMail && m.reservation_token &&
      s.snapshot.reservation_token && m.reservation_token < s.snapshot.reservation_token)
    return;
  if (m.code == db::kPending && m.operation == db::kFinalize) {
    s.last = Clock::now();
    return;
  }
  if (m.code != db::kOk) {
    if (m.code == db::kSchemaUnavailable &&
        (m.operation == db::kLoad || m.operation == db::kPrepare ||
         m.operation == db::kReserveMail)) {
      unavailable.insert(s.group);
      s.waiting = false;
      s.loaded = false;
      s.failed = true;
      s.requested = false;
      Unlock(u, s);
      if (m.operation == db::kPrepare)
        Error(u, s.snapshot.selector);
      return;
    }
    if ((m.operation == db::kLoad && m.code != db::kConflict) || m.operation == db::kPrepare ||
        m.operation == db::kReserveMail) {
      s.waiting = false;
      s.loaded = false;
      s.requested = false;
      s.last = Clock::now();
      if (m.code == db::kDatabaseError)
        s.retry = s.retry < 30 ? s.retry * 2 : 60;
      Unlock(u, s);
      if (m.operation == db::kPrepare)
        Error(u, s.snapshot.selector);
      return;
    }
    Fail(u, s);
    return;
  }
  if (m.clears > 255 || m.claimed_mask > 511 || (m.due_mail_mask & ~480u) || m.mail_count > 2) {
    Fail(u, s);
    return;
  }
  if (m.operation == db::kLoad) {
    s.snapshot = m;
    s.loaded = true;
    s.waiting = false;
    s.dirty = false;
    s.retry = 2;
    if (m.phase == db::kPrepared) {
      if (!StartOrResume(u, s, m))
        Fail(u, s);
      return;
    }
    Unlock(u, s);
    Noti(u, m);
    DriveMail(u, s);
    return;
  }
  if (m.operation == db::kPrepare) {
    if (m.phase != db::kPrepared || m.selector != s.snapshot.selector ||
        m.claim_day != s.snapshot.claim_day || m.application_started ||
        m.expected_version != s.snapshot.expected_version ||
        m.reservation_token != m.expected_version + 1 || m.state_version != m.reservation_token ||
        std::memcmp(&m.plan, &s.snapshot.plan, sizeof(m.plan))) {
      Fail(u, s);
      return;
    }
    if (!StartOrResume(u, s, m))
      Fail(u, s);
    return;
  }
  if (m.operation == db::kBeginApply) {
    if (m.phase != db::kPrepared || m.selector != s.snapshot.selector ||
        m.claim_day != s.snapshot.claim_day || m.application_started != 1 ||
        m.state_version != s.snapshot.state_version ||
        m.reservation_token != s.snapshot.reservation_token ||
        std::memcmp(&m.plan, &s.snapshot.plan, sizeof(m.plan))) {
      Fail(u, s);
      return;
    }
    if (!StartOrResume(u, s, m))
      Fail(u, s);
    return;
  }
  if (m.operation == db::kCancelExpired) {
    if ((m.phase != db::kUnclaimed && m.phase != db::kExpiredConsumed) ||
        m.selector != s.snapshot.selector || m.claim_day != s.snapshot.claim_day ||
        m.state_version != s.snapshot.state_version + 1 ||
        (m.phase == db::kExpiredConsumed &&
         std::memcmp(&m.plan, &s.snapshot.plan, sizeof(m.plan)))) {
      Fail(u, s);
      return;
    }
    const bool requested = s.requested;
    s.snapshot = m;
    s.waiting = false;
    s.loaded = true;
    s.requested = false;
    s.applied = false;
    s.effects.Clear();
    Unlock(u, s);
    Noti(u, m);
    if (requested)
      Error(u, m.selector);
    DriveMail(u, s);
    return;
  }
  if (m.operation == db::kReserveMail) {
    if (m.selector < 5 || m.selector >= 9 || m.selector != s.snapshot.selector || m.claim_day) {
      Fail(u, s);
      return;
    }
    s.snapshot = m;
    s.waiting = false;
    s.loaded = true;
    s.last = Clock::now();
    Noti(u, m);
    DriveMail(u, s);
    return;
  }
  if (m.operation == db::kFinalize) {
    if (m.phase != db::kCommitted || m.selector != s.snapshot.selector ||
        m.claim_day != s.snapshot.claim_day || m.state_version != s.snapshot.state_version + 1 ||
        m.reservation_token != s.snapshot.reservation_token || m.application_started != 1 ||
        m.expected_version != s.snapshot.expected_version ||
        std::memcmp(&m.plan, &s.snapshot.plan, sizeof(m.plan)) || !Matches(u, m.plan, true) ||
        (m.view_day == m.plan.day && !(m.claimed_mask & (1u << m.selector)))) {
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
    Noti(u, m);
    if (s.requested) {
      Ack(u, 0);
      s.requested = false;
    }
    DriveMail(u, s);
  }
}


void Tick() {
  CGameManager* manager = G_CGameManager();
  if (!manager)
    return;
  const auto now = Clock::now();
  std::vector<int> reload;
  for (auto i = sessions.begin(); i != sessions.end();) {
    Session& s = *i->second;
    CUser* u = manager->getUser(i->first, 0);
    if (!Identity(u, s)) {
      sessions.erase(i++);
      continue;
    }
    ++i;
    if (s.failed || unavailable.count(s.group))
      continue;
    if (!s.waiting) {
      if (s.loaded &&
          s.snapshot.view_day != event363::BusinessDay(static_cast<uint32_t>(std::time(0))))
        s.dirty = true;
      if ((!s.loaded || s.dirty || s.snapshot.mail_count) &&
          now - s.last >= std::chrono::seconds(s.retry))
        reload.push_back(u->GetUID());
      else if (s.loaded)
        DriveMail(u, s);
      continue;
    }
    if (now - s.began > std::chrono::seconds(30)) {
      if (s.expected == db::kReserveMail) {
        s.waiting = false;
        s.loaded = false;
        s.last = now;
        s.retry = 60;
      } else
        Fail(u, s);
      continue;
    }
    if ((s.expected == db::kFinalize || s.expected == db::kBeginApply ||
         s.expected == db::kCancelExpired) &&
        now - s.last >= std::chrono::seconds(2)) {
      s.last = now;
      if (!db::QueueFenced(s.snapshot))
        Fail(u, s);
    }
  }
  for (size_t i = 0; i < reload.size(); ++i) {
    CUser* u = manager->getUser(reload[i], 0);
    if (u)
      BeginLoad(u);
  }
  unsigned budget = 16;
  for (auto i = clear_intents.begin(); i != clear_intents.end() && budget; ++i) {
    if (now - i->second.last >= std::chrono::seconds(5) &&
        !unavailable.count(i->second.message.server_group)) {
      i->second.last = now;
      (void)db::Queue(i->second.message);
      --budget;
    }
  }
}


void OnMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT& c, bool persisted) {
  (void)persisted;
  if (c.consumer != event11_remaining_mail::kConsumer)
    return;
  for (auto i = sessions.begin(); i != sessions.end(); ++i) {
    Session& s = *i->second;
    if (s.group == c.server_group && s.character == c.receiver_charac_no)
      s.dirty = true;
  }
}


} // namespace event363_runtime
