#include "db_event425.h"
#include "event11_schedule_runtime.h"
#include "event11_inventory_snapshot.h"
#include "common/config.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/game_manager.h"
#include "core/config/env/environment.h"
#include "old_data/PVF/common/datamanager/dnf_lex.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/equipment/cn_rental_runtime.h"
#include "old_game/activity/reward/increase_chance_lottery_runtime.h"
#include "old_game/appearance/avatar/avatar_emblem_mutation_runtime.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"
#include "old_game/dungeon/raid/raid_inventory_reward.h"
#include "infra/concurrent/task_queue/msg_queue_mgr.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/stream.h"
#include "infra/network/packet/stream_guard.h"
#include "infra/network/packet/stream_pool.h"
#include "infra/security/policy/checksum.h"
#include <atomic>
#include <chrono>
#include <cstring>
#include <ctime>
#include <deque>
#include <map>
#include <memory>
#include <vector>

namespace event425_runtime {
namespace {
namespace db = event425_db;

struct Session {
  CUser* owner;
  uint32_t unique, account, character, token;
  int group;
  bool loaded, waiting, locked, failed, requested, applied;
  uint32_t expected_operation;
  db::Message snapshot;
  lottery_transaction::InventoryEffectJournal effects;
  std::chrono::steady_clock::time_point last, began, last_mail;


  Session()
      : owner(0), unique(0), account(0), character(0), token(0), group(-1), loaded(false),
        waiting(false), locked(false), failed(false), requested(false), applied(false),
        expected_operation(0), last(std::chrono::steady_clock::now()), began(last),
        last_mail(last) {
    std::memset(&snapshot, 0, sizeof(snapshot));
  }


};

std::map<int, std::unique_ptr<Session>> sessions;
std::deque<db::Message>
    unqueued_clears; // Immutable identities survive logout; never live-user pointers.
std::atomic<uint32_t> sequence(1);
event425::Rules rules = {};
bool initialized = false, ready = false;


bool Integer(int& out) {
  float f = 0;
  std::string text;
  DNFLEX_TOKEN t = ScanAll(&out, &f, &text);
  return t == DNF_TOK_DECIMAL || t == DNF_TOK_HEXADECIMAL;
}


bool LoadRules() {
  if (!loadRDARScriptFile("Event/", "ChronicleRentalEvent.evt"))
    return false;
  unsigned seen = 0;
  bool ok = true;
  for (;;) {
    int n = 0;
    float f = 0;
    std::string tag;
    DNFLEX_TOKEN t = ScanAll(&n, &f, &tag);
    if (t == DNF_TOK_EOF)
      break;
    if (t != DNF_TOK_TYPE) {
      ok = false;
      break;
    }
    unsigned bit = 0;
    int* values = 0;
    unsigned count = 0;
    bool counted = false;
    if (tag == "[level condition]") {
      bit = 1;
      values = &rules.minimum_level;
      count = 2;
    } else if (tag == "[charac reward mail]") {
      bit = 2;
      values = &rules.character_mail;
      count = 1;
    } else if (tag == "[account reward mail]") {
      bit = 4;
      values = &rules.account_mail;
      count = 1;
    } else if (tag == "[proper dungeon clear charac n]") {
      bit = 8;
      values = rules.character_threshold;
      count = 3;
      counted = true;
    } else if (tag == "[proper dungeon clear account n]") {
      bit = 16;
      values = rules.account_threshold;
      count = 2;
      counted = true;
    } else if (tag == "[proper dungeon clear charac reward]") {
      bit = 32;
      values = rules.character_item;
      count = 3;
      counted = true;
    } else if (tag == "[proper dungeon clear account reward]") {
      bit = 64;
      values = rules.account_item;
      count = 2;
      counted = true;
    } else {
      ok = false;
      break;
    }
    if (seen & bit) {
      ok = false;
      break;
    }
    seen |= bit;
    if (counted && (!Integer(n) || n != static_cast<int>(count))) {
      ok = false;
      break;
    }
    for (unsigned i = 0; i < count; ++i)
      if (!Integer(values[i])) {
        ok = false;
        break;
      }
    if (!ok)
      break;
  }
  unloadRDARScriptFile();
  return ok && seen == 127 && event425::RulesValid(rules);
}


bool Identity(CUser* u, const Session& s) {
  return u && u == s.owner && u->get_unique_id() == s.unique && u->get_acc_id() > 0 &&
         static_cast<uint32_t>(u->get_acc_id()) == s.account && u->getCurCharacNo() > 0 &&
         static_cast<uint32_t>(u->getCurCharacNo()) == s.character &&
         u->GetServerGroup() == s.group;
}


bool ReplyIdentity(CUser* u, const Session& s, const db::Message& m) {
  return Identity(u, s) && m.magic == db::kMagic && m.version == db::kVersion &&
         m.campaign_id == db::kCampaign && m.user_idx == u->GetUID() && m.unique_id == s.unique &&
         m.account_id == s.account && m.character_id == s.character && m.server_group == s.group &&
         m.session_token == s.token;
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


bool OtherOwner(CUser* u) {
  return cn_rental::HasPendingUser(u->GetUID()) ||
         avatar_emblem_mutation::HasPendingUser(u->GetUID()) ||
         increase_chance_lottery::HasPendingUser(u->GetUID()) ||
         expert_job_giveup::HasPendingUser(u) || raid_inventory_reward::HasPendingUser(u->GetUID());
}


bool Eligible(CUser* u) {
  return u && u->get_charac_level() >= 20 &&
         u->get_charac_level() <= oldsrv::config::kCharacterLevelMaximum;
}


void Init(db::Message& m, CUser* u, const Session& s, uint32_t operation) {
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
  m.utc_time = static_cast<uint32_t>(std::time(0));
  m.day = event425::ActivityDay(m.utc_time);
  m.level = u->get_charac_level();
  m.state.day = m.day;
}


bool Send(CUser* u, const event425::Body& body) {
  if (!u)
    return false;
  PacketBuf b;
  if (!event425::BuildPacket(body, b))
    return false;
  PacketGuard p(&b);
  return u->Send(p) != 0;
}


void Error(CUser* u, uint8_t code = 1) {
  event425::Body body;
  if (event425::Failure(code, 0, &body))
    (void)Send(u, body);
}


void Noti(CUser* u, const event425::State& state) {
  event425::Body body;
  // Native byte0 is booleanized and stored, but has no recovered UI read.
  // Keep it zero; never use it as login/claim eligibility or persistence.
  if (event425::Notification(state, 0, &body))
    (void)Send(u, body);
}


void Unlock(CUser* u, Session& s) {
  if (s.locked && Identity(u, s)) {
    (void)u->unlock4DataLoad();
    s.locked = false;
  }
}


void Fatal(CUser* u, Session& s) {
  s.failed = true;
  if (Identity(u, s)) {
    if (!s.locked) {
      (void)u->lock4DataLoad();
      s.locked = true;
    }
    increase_chance_lottery::InvalidateCharacterCache(u);
    u->DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
  }
}


bool HashInventory(CUser* u, const CInventory& inventory, uint8_t output[32]) {
  return u && event11_inventory_snapshot::Hash(*u, inventory, output);
}


bool Matches(CUser* u, const db::Plan& p, bool after) {
  const CInventory* i = u->getCurCharacInvenR();
  uint8_t hash[32];
  return i && i->GetEventCoin() >= 0 && static_cast<uint32_t>(i->GetEventCoin()) == p.event_coin &&
         HashInventory(u, *i, hash) && !std::memcmp(hash, after ? p.after_sha : p.before_sha, 32);
}


bool PreviewBundle(CUser* u, Session& s, uint8_t mask, db::Plan& out) {
  const CInventory* live = u->getCurCharacInvenR();
  CItem* prototype = G_CDataManager() ? G_CDataManager()->find_item(event425::kPersonalReward) : 0;
  if (!live || live->GetEventCoin() < 0 || !prototype || !prototype->vtable_ ||
      !prototype->is_stackable() ||
      static_cast<CStackableItem*>(prototype)->getStackableLimit() != 3)
    return false;
  InventoryMemory memory;
  CInventory shadow;
  shadow.SetInventoryMemory(&memory);
  if (!shadow.copy_transaction_state(*live))
    return false;
  shadow.detach_transaction_observers();
  s.effects.Clear();
  db::Plan plan;
  std::memset(&plan, 0, sizeof(plan));
  plan.origin_group = s.group;
  plan.origin_character = s.character;
  plan.day = s.snapshot.state.day;
  plan.event_coin = live->GetEventCoin();
  plan.claim_mask = mask;
  const unsigned wanted = event425::BitCount(mask);
  for (unsigned n = 0; n < wanted; ++n) {
    Inven_Item item;
    item.item_id_ = event425::kPersonalReward;
    prototype->vtable_->make_item(prototype, item);
    item.set_add_info(1);
    if (item.IsCreatureItemType())
      return false;
    int slot = lottery_transaction::PreviewInsertInventoryItem(
        shadow, item, static_cast<eItemAddReason>(13), s.effects);
    if (slot < 0 || slot >= oldsrv::config::kMainInventoryPrimaryItemCount)
      return false;
  }
  for (int n = 0; n < oldsrv::config::kMainInventoryItemCount; ++n) {
    const Inven_Item *a = live->GetInvenRef(1, n), *b = shadow.GetInvenRef(1, n);
    if (!a || !b)
      return false;
    if (!std::memcmp(a, b, sizeof(Inven_Item)))
      continue;
    if (plan.slot_count >= 3 || n >= oldsrv::config::kMainInventoryPrimaryItemCount)
      return false;
    db::Slot& delta = plan.slots[plan.slot_count++];
    delta.slot = n;
    std::memcpy(delta.before, a, sizeof(Inven_Item));
    std::memcpy(delta.after, b, sizeof(Inven_Item));
  }
  if (!plan.slot_count || plan.slot_count > wanted || !HashInventory(u, *live, plan.before_sha) ||
      !HashInventory(u, shadow, plan.after_sha) || !db::HashPlan(plan) || !db::ValidPlan(plan) ||
      !s.effects.Prepare(*u))
    return false;
  out = plan;
  return true; // Nothing has been written to live inventory.
}


bool BuildMail(CUser* u, unsigned tier, db::MailImage& image) {
  if (tier > 1 || !G_CDataManager())
    return false;
  CItem* prototype = G_CDataManager()->find_item(rules.account_item[tier]);
  if (!prototype || !prototype->vtable_ || !prototype->is_stackable())
    return false;
  Inven_Item item;
  item.item_id_ = rules.account_item[tier];
  prototype->vtable_->make_item(prototype, item);
  item.set_add_info(1);
  if (item.IsCreatureItemType())
    return false;
  InvenItemMailRecord record;
  std::memset(&record, 0, sizeof(record));
  item.ExportMailRecord(record);
  std::memset(&image, 0, sizeof(image));
  SIG_MAILBOX_SEND_NEW_MAIL::Request& r =
      *reinterpret_cast<SIG_MAILBOX_SEND_NEW_MAIL::Request*>(image.request);
  std::memcpy(r.sender_charac_name, "Chronicle Reward", sizeof("Chronicle Reward"));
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
  std::memcpy(r.letter_text, "Chronicle milestone", sizeof("Chronicle milestone"));
  r.letter_text_length = sizeof("Chronicle milestone") - 1;
  CNChecksumSha256 h;
  return db::MakeMailToken(u->get_acc_id(), tier, image.token) &&
         h.MakeChecksumFromMemory(image.request, sizeof(image.request), image.payload_sha, 32) ==
             CHECKSUM_RESULT_OK &&
         db::ValidMail(image, u->get_acc_id(), tier);
}


bool SubmitMail(const db::MailImage& image) {
  // Exact persisted Request bytes; no GUID/expiry/random-state regeneration.
  StreamPool* p = GlobalData::stream_pool();
  MsgQueueMgr* q = GlobalData::msgq_mgr();
  if (!p || !q)
    return false;
  Stream* s = p->Acquire(__FILE__, __LINE__);
  if (!s)
    return false;
  CStreamGuard g(s, true);
  *g << 128;
  *g << -1;
  SIG_MAILBOX_SEND_NEW_MAIL_TRACKED* out = reinterpret_cast<SIG_MAILBOX_SEND_NEW_MAIL_TRACKED*>(
      g.GetInBufferUntyped(sizeof(SIG_MAILBOX_SEND_NEW_MAIL_TRACKED)));
  if (!out)
    return false;
  std::memset(out, 0, sizeof(*out));
  std::memcpy(&out->mail.request, image.request, sizeof(out->mail.request));
  out->context.magic = MAILBOX_PERSISTENCE_CONTEXT_MAGIC;
  out->context.version = 1;
  out->context.consumer = db::kMailConsumer;
  std::memcpy(out->context.delivery_token, image.token, 16);
  out->context.receiver_charac_no = out->mail.request.receiver_charac_no;
  out->context.reward_item_id = out->mail.request.item_id;
  out->context.server_group = out->mail.request.server_group;
  return q->put(MsgQueueMgr::DB_Q, g) == 1;
}


void MailOutbox(const db::Message& m) {
  for (unsigned i = 0; i < 2; ++i)
    if ((m.mail_mask & (1u << i)) && db::ValidMail(m.mail[i], m.account_id, i))
      (void)SubmitMail(m.mail[i]);
}


bool Apply(CUser* u, Session& s, const db::Message& m) {
  const db::Plan& p = m.plan;
  if (!db::ValidPlan(p) || p.origin_group != s.group || p.origin_character != s.character)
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
    for (unsigned i = 0; i < p.slot_count; ++i) {
      Inven_Item* slot = after.GetInvenRef(1, p.slots[i].slot);
      if (!slot || std::memcmp(slot, p.slots[i].before, sizeof(Inven_Item)))
        return false;
      std::memcpy(slot, p.slots[i].after, sizeof(Inven_Item));
    }
    uint8_t hash[32];
    if (!HashInventory(u, after, hash) || std::memcmp(hash, p.after_sha, 32) ||
        !live->commit_transaction_state(before, after))
      return false;
  }
  if (!s.applied) {
    s.effects.Clear();
    for (unsigned i = 0; i < p.slot_count; ++i) {
      Inven_Item item;
      int32_t before_count = 0;
      std::memcpy(&item, p.slots[i].after, sizeof(item));
      std::memcpy(&before_count, p.slots[i].before + 7, 4);
      s.effects.RecordItemAdd(1, item.add_info_, item.add_info_ - before_count, item, 13);
    }
    if (!s.effects.Prepare(*u))
      return false;
  }
  s.applied = true;
  s.snapshot = m;
  s.snapshot.operation = db::kFinalize;
  s.snapshot.code = db::kOk;
  s.expected_operation = db::kFinalize;
  s.waiting = true;
  s.last = std::chrono::steady_clock::now();
  return event11_inventory_snapshot::Save(u, 425) == 1 && db::QueueFenced(s.snapshot);
}


void BeginLoad(CUser* u, Session& s) {
  if (!Identity(u, s) || s.waiting || s.failed || u->get_state() != 3 || u->isLocked4DataLoad() ||
      OtherOwner(u) || !u->getCurCharacInvenR())
    return;
  db::Message m;
  Init(m, u, s, db::kLoad);
  if (!m.day || !u->lock4DataLoad())
    return;
  s.locked = true;
  s.loaded = false;
  s.waiting = true;
  s.expected_operation = db::kLoad;
  s.last = std::chrono::steady_clock::now();
  s.began = s.last;
  if (!db::Queue(m)) {
    s.waiting = false;
    Unlock(u, s);
  }
}


} // namespace


bool Initialize(bool mail_route_ready) {
  if (!event11_inventory_snapshot::RegisterOwner(425, &OwnsDataLoadLock))
    return false;
  if (initialized)
    return ready;
  initialized = true;
  ready = mail_route_ready && G_CEnvironment() &&
          G_CEnvironment()->get_fatigue_time() == event425::kResetHour && LoadRules();
  return ready;
}


bool Ready() {
  return ready;
}


bool IsReadyForUser(CUser* u) {
  if (!ready || !u)
    return false;
  auto it = sessions.find(u->GetUID());
  return it != sessions.end() && Identity(u, *it->second) && it->second->loaded &&
         !it->second->failed;
}


bool HasPendingUser(int uid) {
  std::map<int, std::unique_ptr<Session>>::const_iterator i = sessions.find(uid);
  return i != sessions.end() && (i->second->waiting || i->second->locked);
}


void OnCharacterReady(CUser* u) {
  if (!ready || !u || u->GetUID() < 0 || !u->get_unique_id() || u->get_acc_id() <= 0 ||
      u->getCurCharacNo() <= 0 || u->GetServerGroup() < 0 || u->GetServerGroup() >= 18 ||
      HasPendingUser(u->GetUID()))
    return;
  std::unique_ptr<Session> s(new Session);
  s->owner = u;
  s->unique = u->get_unique_id();
  s->account = u->get_acc_id();
  s->character = u->getCurCharacNo();
  s->group = u->GetServerGroup();
  s->token = sequence.fetch_add(1);
  if (!s->token)
    s->token = sequence.fetch_add(1);
  sessions[u->GetUID()] = std::move(s);
  BeginLoad(u, *sessions[u->GetUID()]);
}


void OnDisconnect(CUser* u) {
  if (!u)
    return;
  std::map<int, std::unique_ptr<Session>>::iterator i = sessions.find(u->GetUID());
  if (i != sessions.end() && Identity(u, *i->second)) {
    if (i->second->waiting || i->second->applied || i->second->snapshot.phase == db::kPrepared)
      increase_chance_lottery::InvalidateCharacterCache(u);
    sessions.erase(i);
  }
}


bool OnProperDungeonClear(CUser* u, int dungeon, uint64_t key) {
  if (!ready || !u || !Eligible(u) || !key || dungeon < 0 ||
      !cn12_event11::runtime::IsScheduled(425, std::time(0)))
    return false;
  std::map<int, std::unique_ptr<Session>>::iterator i = sessions.find(u->GetUID());
  if (i == sessions.end() || !Identity(u, *i->second))
    return false;
  db::Message m;
  Init(m, u, *i->second, db::kClear);
  m.dungeon_index = dungeon;
  m.clear_key = key;
  if (!m.day || !BuildMail(u, 0, m.mail[0]) || !BuildMail(u, 1, m.mail[1]))
    return false;
  if (db::Queue(m))
    return true;
  if (unqueued_clears.size() >= 1024)
    return false;
  for (std::deque<db::Message>::const_iterator q = unqueued_clears.begin();
       q != unqueued_clears.end();
       ++q)
    if (q->server_group == m.server_group && q->character_id == m.character_id &&
        q->clear_key == m.clear_key)
      return true;
  unqueued_clears.push_back(m);
  return true;
}


int OnRequest(CUser* u, PacketBuf& p) {
  uint8_t selector = 0;
  if (!u || !event425::ReadRequest(p, &selector)) {
    Error(u);
    return 0;
  }
  std::map<int, std::unique_ptr<Session>>::iterator i = sessions.find(u->GetUID());
  if (!ready || i == sessions.end() || !Identity(u, *i->second) || !i->second->loaded ||
      i->second->waiting || i->second->failed || u->isLocked4DataLoad() || u->CheckInTrade() ||
      OtherOwner(u) || !Eligible(u) || u->get_state() != 3 ||
      !cn12_event11::runtime::IsScheduled(425, std::time(0))) {
    Error(u);
    return 0;
  }
  Session& s = *i->second;
  uint32_t today = event425::ActivityDay(static_cast<uint32_t>(std::time(0)));
  uint8_t mask = 0;
  if (s.snapshot.state.day != today || s.snapshot.phase == db::kPrepared ||
      !event425::ClaimMask(rules, s.snapshot.state, selector, &mask)) {
    s.loaded = false;
    Error(u);
    return 0;
  }
  if (!u->lock4DataLoad()) {
    Error(u);
    return 0;
  }
  s.locked = true;
  db::Message m;
  Init(m, u, s, db::kPrepare);
  m.selector = selector;
  m.expected_version = s.snapshot.state_version;
  if (!PreviewBundle(u, s, mask, m.plan)) {
    Unlock(u, s);
    Error(u);
    return 0;
  }
  increase_chance_lottery::InvalidateCharacterCache(u);
  s.snapshot = m;
  s.expected_operation = db::kPrepare;
  s.waiting = true;
  s.requested = true;
  s.applied = false;
  s.last = s.began = std::chrono::steady_clock::now();
  if (event11_inventory_snapshot::Save(u, 425) != 1 || !db::QueueFenced(m)) {
    s.waiting = false;
    s.loaded = false;
    s.requested = false;
    Unlock(u, s);
    Error(u);
  }
  return 0;
}


void OnDatabaseResult(CUser* u, const db::Message& m) {
  if (!u)
    return;
  std::map<int, std::unique_ptr<Session>>::iterator i = sessions.find(u->GetUID());
  if (i == sessions.end() || !ReplyIdentity(u, *i->second, m))
    return;
  Session& s = *i->second;
  if (m.operation == db::kClear) {
    if (!s.waiting && !s.failed) {
      if (m.code == db::kOk) {
        s.snapshot = m;
        s.loaded = m.phase != db::kPrepared &&
                   m.state.day == event425::ActivityDay(static_cast<uint32_t>(std::time(0)));
        Noti(u, m.state);
        if (u->get_state() == 3)
          MailOutbox(m);
      } else
        s.loaded = false;
      if (!s.loaded)
        BeginLoad(u, s);
    }
    return;
  }
  if (!s.waiting || s.failed || m.operation != s.expected_operation)
    return;
  if (m.code == db::kPending && m.operation == db::kFinalize) {
    s.last = std::chrono::steady_clock::now();
    return;
  }
  if (m.code != db::kOk) {
    if (m.operation == db::kLoad || m.operation == db::kPrepare) {
      s.waiting = false;
      s.loaded = false;
      s.requested = false;
      s.last = std::chrono::steady_clock::now();
      Unlock(u, s);
      if (m.operation == db::kPrepare)
        Error(u);
      return;
    }
    Fatal(u, s);
    return;
  }
  MailOutbox(m);
  s.snapshot = m;
  if (m.operation == db::kLoad) {
    if (m.phase == db::kPrepared) {
      s.applied = false;
      if (!Apply(u, s, m))
        Fatal(u, s);
      return;
    }
    s.waiting = false;
    s.loaded = true;
    s.requested = false;
    Unlock(u, s);
    if (m.state.day != event425::ActivityDay(static_cast<uint32_t>(std::time(0)))) {
      s.loaded = false;
      return;
    }
    Noti(u, m.state);
    return;
  }
  if (m.operation == db::kPrepare) {
    if (m.phase != db::kPrepared || !Apply(u, s, m))
      Fatal(u, s);
    return;
  }
  if (m.operation == db::kFinalize) {
    if (m.phase != db::kCommitted || !Matches(u, m.plan, true)) {
      Fatal(u, s);
      return;
    }
    s.effects.Publish(*u);
    s.effects.Clear();
    for (unsigned n = 0; n < m.plan.slot_count; ++n)
      u->SendUpdateItemList(
          static_cast<CUser::eSendTarget>(1), static_cast<ENUM_ITEMSPACE>(0), m.plan.slots[n].slot);
    s.waiting = false;
    s.loaded = false;
    s.applied = false;
    const bool requested = s.requested;
    s.requested = false;
    Unlock(u, s);
    Noti(u, m.state);
    if (requested) {
      event425::Body b;
      if (event425::Success(&b))
        (void)Send(u, b);
    }
    BeginLoad(u, s);
  }
}


void OnTrackedMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT& c, bool persisted) {
  if (!persisted || c.magic != MAILBOX_PERSISTENCE_CONTEXT_MAGIC || c.version != 1 ||
      c.consumer != db::kMailConsumer || c.server_group < 0 || c.server_group >= 18 ||
      !c.receiver_charac_no)
    return;
  db::Message m;
  std::memset(&m, 0, sizeof(m));
  m.magic = db::kMagic;
  m.version = db::kVersion;
  m.campaign_id = db::kCampaign;
  m.operation = db::kMailAck;
  m.user_idx = -1;
  m.server_group = c.server_group;
  m.character_id = c.receiver_charac_no;
  std::memcpy(m.mail[0].token, c.delivery_token, 16);
  (void)db::Queue(m);
  for (std::map<int, std::unique_ptr<Session>>::iterator i = sessions.begin(); i != sessions.end();
       ++i)
    for (unsigned tier = 0; tier < 2; ++tier) {
      db::Message& state = i->second->snapshot;
      if (!(state.mail_mask & (1u << tier)) ||
          std::memcmp(state.mail[tier].token, c.delivery_token, 16))
        continue;
      const SIG_MAILBOX_SEND_NEW_MAIL::Request& r =
          *reinterpret_cast<const SIG_MAILBOX_SEND_NEW_MAIL::Request*>(state.mail[tier].request);
      if (r.server_group == c.server_group &&
          static_cast<uint32_t>(r.receiver_charac_no) == c.receiver_charac_no &&
          r.item_id == c.reward_item_id) {
        state.mail_mask &= ~(1u << tier);
        state.state.account_mail_mask |= 1u << tier;
      }
    }
}


void Tick() {
  if (!ready)
    return;
  for (unsigned n = 0; n < 8 && !unqueued_clears.empty(); ++n) {
    if (!db::Queue(unqueued_clears.front()))
      break;
    unqueued_clears.pop_front();
  }
  CGameManager* manager = G_CGameManager();
  if (!manager)
    return;
  const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
  for (std::map<int, std::unique_ptr<Session>>::iterator i = sessions.begin();
       i != sessions.end();) {
    Session& s = *i->second;
    CUser* u = manager->getUser(i->first, 0);
    if (!Identity(u, s)) {
      sessions.erase(i++);
      continue;
    }
    ++i;
    if (s.failed)
      continue;
    if (s.waiting) {
      if (s.expected_operation == db::kFinalize && now - s.last >= std::chrono::seconds(1)) {
        s.last = now;
        (void)db::QueueFenced(s.snapshot);
      }
      if (now - s.began >= std::chrono::seconds(30))
        Fatal(u, s);
    } else if ((!s.loaded || s.snapshot.state.day !=
                                 event425::ActivityDay(static_cast<uint32_t>(std::time(0)))) &&
               now - s.last >= std::chrono::seconds(1)) {
      s.loaded = false;
      BeginLoad(u, s);
    }
    if (!s.waiting && !s.failed && s.snapshot.mail_mask && u->get_state() == 3 &&
        !u->isLocked4DataLoad() && now - s.last_mail >= std::chrono::seconds(5)) {
      s.last_mail = now;
      MailOutbox(s.snapshot);
    }
  }
}


} // namespace event425_runtime
