#include "db_event380.h"
#include "db_event367.h"
#include "event11_inventory_snapshot.h"
#include "event11_schedule_runtime.h"
#include "common/config.h"
#include "common/manager/global_data.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/game_manager.h"
#include "core/config/env/environment.h"
#include "old_data/PVF/common/datamanager/rdar_script.h"
#include "old_data/PVF/common/datamanager/dnf_lex.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/economy/inventory/item_list.h"
#include "old_game/activity/reward/increase_chance_lottery_runtime.h"
#include "old_game/economy/equipment/cn_rental_runtime.h"
#include "old_game/appearance/avatar/avatar_emblem_mutation_runtime.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"
#include "old_game/dungeon/raid/raid_inventory_reward.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/log/format/clog.h"
#include <atomic>
#include <chrono>
#include <ctime>
#include <cstring>
#include <map>
#include <memory>
#include <tuple>
#include <unistd.h>
#include <fcntl.h>
#include <cerrno>

namespace event380_runtime {
namespace {
namespace db = event380_db;
namespace policy = event11_special;
using Clock = std::chrono::steady_clock;
policy::SwordRules rules;
bool initialized = false, ready = false;
std::atomic<uint32_t> sequence(1);

class Random : public policy::UniformSampler {
  int fd;

public:
  uint32_t last;


  Random() : fd(-1), last(0) {
  }


  ~Random() {
    if (fd >= 0)
      ::close(fd);
  }


  bool Open() {
    if (fd < 0)
      fd = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    return fd >= 0;
  }


  bool Next(uint32_t bound, uint32_t& out) {
    if (!bound || fd < 0)
      return false;
    uint32_t minimum = (0u - bound) % bound;
    for (;;) {
      uint32_t n = 0;
      size_t at = 0;
      while (at < 4) {
        ssize_t k = ::read(fd, reinterpret_cast<char*>(&n) + at, 4 - at);
        if (k < 0 && errno == EINTR)
          continue;
        if (k <= 0)
          return false;
        at += k;
      }
      if (n >= minimum) {
        out = last = n % bound;
        return true;
      }
    }
  }


} random_generator;

struct Session {
  CUser* owner;
  uint32_t unique, account, character, token;
  int group;
  bool loaded, waiting, locked, failed, requested;
  db::Message snapshot, request;
  Clock::time_point last, began;
  lottery_transaction::InventoryEffectJournal effects;


  Session()
      : owner(0), unique(0), account(0), character(0), token(0), group(-1), loaded(false),
        waiting(false), locked(false), failed(false), requested(false), snapshot(), request(),
        last(Clock::now()), began(last) {
  }


};

std::map<int, std::unique_ptr<Session>> sessions;

struct ClearIntent {
  db::Message message;
  Clock::time_point last;
};

typedef std::tuple<int, uint32_t, uint64_t> ClearKey;
std::map<ClearKey, ClearIntent> clears;
db::Message pool_request = {};
bool pool_waiting = false, pool_seen = false;
uint64_t pool_cursor = 0;
Clock::time_point pool_last = Clock::now();
uint32_t initial_item = 0;


uint32_t Next() {
  uint32_t n = sequence.fetch_add(1);
  return n ? n : sequence.fetch_add(1);
}


bool ReadToken(DNFLEX_TOKEN type, const char* text, int expected) {
  int n = 0;
  float f = 0;
  std::string s;
  const DNFLEX_TOKEN t = ScanAll(&n, &f, &s);
  return (t == type || (type == DNF_TOK_DECIMAL && t == DNF_TOK_HEXADECIMAL)) &&
         (text ? s == text : n == expected);
}


bool Tag(const char* s) {
  return ReadToken(DNF_TOK_TYPE, s, 0);
}


bool Int(int n) {
  return ReadToken(DNF_TOK_DECIMAL, 0, n);
}


bool LoadRules() {
  if (!loadRDARScriptFile("Event/chn_event/", "chn_legendsword.evt"))
    return false;
  rules.minimum_level = 20;
  rules.clears_per_ticket = 3;
  rules.max_clear_tickets = 7;
  rules.ticket = {10004112, 1};
  rules.failure_reward = {10004107, 1};
  rules.normal_rate_raw = 1;
  rules.fever_rate_raw = 2;
  rules.fever_hours[14] = 15;
  rules.fever_hours[21] = 22;
  const uint32_t ids[] = {101000004, 101000295, 101000196, 101010021, 27367, 101010325, 101000320};
  for (unsigned i = 0; i < 7; ++i)
    rules.success_rewards[i] = {ids[i], 1};
  bool ok = Tag("[minimum participation level]") && Int(20) &&
            Tag("[/minimum participation level]") && Tag("[reward ticket clear count]") && Int(3) &&
            Tag("[/reward ticket clear count]") && Tag("[max reward ticket count]") && Int(7) &&
            Tag("[/max reward ticket count]") && Tag("[legend sword ticket item]") &&
            Int(10004112) && Int(1) && Tag("[/legend sword ticket item]") &&
            Tag("[success reward item]");
  for (unsigned i = 0; ok && i < 7; ++i)
    ok = Int(i) && Int(ids[i]) && Int(1);
  ok = ok && Tag("[/success reward item]") && Tag("[success rate]") && Int(1) &&
       Tag("[/success rate]") && Tag("[fever success rate]") && Int(2) &&
       Tag("[/fever success rate]") && Tag("[failed reward item]") && Int(10004107) && Int(1) &&
       Tag("[/failed reward item]") && Tag("[fever time]") && Int(14) && Int(15) && Int(21) &&
       Int(22) && Tag("[/fever time]") && ReadToken(DNF_TOK_EOF, 0, 0);
  unloadRDARScriptFile();
  if (!ok)
    return false;
  for (const auto& x : rules.success_rewards) {
    CItem* p = G_CDataManager()->find_item(x.second.item);
    if (!p || !p->vtable_ || p->is_stackable() || p->getUsablePeriod() != 0 ||
        p->getExpirationDate() != 0)
      return false;
  }
  for (uint32_t id : {rules.ticket.item, rules.failure_reward.item}) {
    CItem* p = G_CDataManager()->find_item(id);
    if (!p || !p->vtable_ || !p->is_stackable() || p->getUsablePeriod() != 0 ||
        p->getExpirationDate() != 0)
      return false;
  }
  return true;
}


bool Open() {
  return ready && cn12_event11::runtime::IsScheduled(380, std::time(0));
}


bool Eligible(CUser* u) {
  return ready && u && u->GetUID() >= 0 && u->get_unique_id() && u->get_acc_id() > 0 &&
         u->getCurCharacNo() > 0 && u->GetServerGroup() >= 0 && u->GetServerGroup() < 18 &&
         u->get_charac_level() >= 20 && G_GameWorld() &&
         event367_db::ChannelAllowed(G_GameWorld()->GetChannelType());
}


bool MatchesSession(CUser* u, const Session& s) {
  return u && u == s.owner && u->GetUID() >= 0 && u->get_unique_id() == s.unique &&
         static_cast<uint32_t>(u->get_acc_id()) == s.account &&
         static_cast<uint32_t>(u->getCurCharacNo()) == s.character &&
         u->GetServerGroup() == s.group;
}


bool MatchesDatabaseReply(CUser* u, const Session& s, const db::Message& m) {
  return MatchesSession(u, s) && m.magic == db::kMagic && m.version == db::kVersion &&
         m.campaign == db::kCampaign && m.user_idx == u->GetUID() && m.unique_id == s.unique &&
         m.account_id == s.account && m.character_id == s.character && m.server_group == s.group &&
         m.session_token == s.token;
}


// A permit belongs to this exact session and its bound journal request, not
// merely to a user who happens to hold the generic data-load lock.


bool OwnsDataLoadLock(CUser* u) {
  if (!u)
    return false;
  auto i = sessions.find(u->GetUID());
  return i != sessions.end() && i->second && i->second->locked && !i->second->failed &&
         i->second->token != 0 && MatchesDatabaseReply(u, *i->second, i->second->snapshot);
}


bool HasOtherInventoryOwner(CUser* u) {
  int id = u->GetUID();
  return cn_rental::HasPendingUser(id) || avatar_emblem_mutation::HasPendingUser(id) ||
         increase_chance_lottery::HasPendingUser(id) || expert_job_giveup::HasPendingUser(u) ||
         raid_inventory_reward::HasPendingUser(id);
}


void FillMessageHeader(db::Message& m, CUser* u, const Session& s, unsigned op) {
  std::memset(&m, 0, sizeof(m));
  m.magic = db::kMagic;
  m.version = db::kVersion;
  m.campaign = db::kCampaign;
  m.operation = op;
  m.user_idx = u->GetUID();
  m.server_group = s.group;
  m.unique_id = s.unique;
  m.account_id = s.account;
  m.character_id = s.character;
  m.session_token = s.token;
  m.utc_time = std::time(0);
  m.day = (uint64_t(m.utc_time) + 7200) / 86400;
  m.initial_item = initial_item;
}


bool Send(CUser* u, bool cmd, unsigned id, const policy::Bytes& bytes) {
  if (!u || bytes.empty())
    return false;
  PacketBuf b;
  if (b.put_header(cmd ? 1 : 0, id) != 1 ||
      b.put_binary(reinterpret_cast<const char*>(&bytes[0]), bytes.size()) != 1 ||
      !b.finalize(true))
    return false;
  PacketGuard p(&b);
  return u->Send(p) != 0;
}


void SendReply(CUser* u, uint32_t item, int status = 0) {
  policy::SwordReply r;
  r.status = status;
  r.display_value = item;
  (void)Send(u, true, 921, policy::CommandSuccessBody(policy::WriteSwordReply(r)));
}


void SendError(CUser* u) {
  if (u)
    u->SendCmdErrorPacket(static_cast<ENUM_CMDPACKET>(921), 1);
}


void SendNotice(CUser* u, unsigned kind, uint32_t item, const char* name, uint32_t next) {
  policy::SwordNotice n;
  std::memcpy(&n.wire[0], &kind, 4);
  std::memcpy(&n.wire[4], &item, 4);
  if (name) {
    size_t len = std::strlen(name);
    if (len > 29)
      return;
    std::memcpy(&n.wire[10], name, len);
  }
  std::memcpy(&n.wire[40], &next, 4);
  (void)Send(u, false, 903, policy::WriteSwordNotice(n));
}


void UnlockInventory(CUser* u, Session& s) {
  if (s.locked && MatchesSession(u, s)) {
    u->unlock4DataLoad();
    s.locked = false;
  }
}


void FailSession(CUser* u, Session& s) {
  s.failed = true;
  if (MatchesSession(u, s)) {
    if (!s.locked) {
      u->lock4DataLoad();
      s.locked = true;
    }
    increase_chance_lottery::InvalidateCharacterCache(u);
    u->DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
  }
}


bool HashInventory(CUser* u, const CInventory& i, uint8_t out[32]) {
  return u && event11_inventory_snapshot::Hash(*u, i, out);
}


bool MatchesInventoryImage(CUser* u, const db::Plan& p, bool after) {
  const CInventory* i = u->getCurCharacInvenR();
  uint8_t sha[32];
  return i && i->GetEventCoin() >= 0 && static_cast<uint32_t>(i->GetEventCoin()) == p.event_coin &&
         HashInventory(u, *i, sha) && !std::memcmp(sha, after ? p.after_sha : p.before_sha, 32);
}


bool BuildMail(const Inven_Item& item, db::Plan& p) {
  InvenItemMailRecord v = {};
  item.ExportMailRecord(v);
  if (v.item_id <= 0 || v.avatar_flag || v.creature_flag)
    return false;
  auto& e = p.envelope;
  std::memset(&e, 0, sizeof(e));
  e.feature = 380;
  e.campaign = db::kCampaign;
  e.account = p.account;
  e.logical0 = p.attempt_id;
  e.logical1 = p.kind;
  auto& r = e.request;
  std::strcpy(r.sender_charac_name, "Legend Sword");
  std::strcpy(r.letter_text, "Your Legend Sword event reward.");
  r.letter_text_length = std::strlen(r.letter_text);
  r.receiver_charac_no = p.origin_character;
  r.server_group = p.origin_group;
  r.occ_time = 15;
  r.item_id = v.item_id;
  r.add_info = v.add_info;
  r.seal_flag = v.seal_flag;
  r.upgrade = v.item_attr;
  r.endurance = v.endurance;
  r.extend_info = v.extend_info;
  r.amplify_option = v.amplify_option;
  r.amplify_value = v.amplify_value;
  r.chronicle_value = v.chronicle_value;
  r.separate_upgrade = v.separate_upgrade;
  std::memcpy(r.random_option, v.random_option, 14);
  return event11_remaining_mail::Seal(e);
}


bool BuildInventoryPlan(CUser* u, Session& s, const policy::SwordRequest* request, db::Plan& out) {
  const CInventory* live = u->getCurCharacInvenR();
  if (!live || live->GetEventCoin() < 0 || s.snapshot.sequence == UINT64_MAX)
    return false;
  db::Plan p = {};
  p.origin_group = s.group;
  p.origin_character = s.character;
  p.account = s.account;
  p.attempt_id = s.snapshot.sequence + 1;
  p.utc_time = std::time(0);
  p.day = (uint64_t(p.utc_time) + 7200) / 86400;
  p.ticket_slot = p.reward_slot = UINT16_MAX;
  p.event_coin = live->GetEventCoin();
  uint32_t reward = rules.ticket.item;
  if (request) {
    const Inven_Item* ticket = live->GetInvenRef(1, request->slot);
    if (!ticket)
      return false;
    policy::TicketSlot slot = {request->slot,
                               static_cast<uint32_t>(ticket->item_id_),
                               static_cast<uint32_t>(ticket->get_add_info())};
    policy::SwordPullPlan chosen;
    if (policy::PlanConfiguredSwordPull(rules,
                                        *request,
                                        Open(),
                                        false,
                                        u->get_charac_level(),
                                        slot,
                                        ((uint64_t(p.utc_time) + 28800) / 3600) % 24,
                                        &random_generator,
                                        chosen,
                                        s.snapshot.pool_item) != policy::Gate::ReadyForAtomicCommit)
      return false;
    p.kind = db::kPull;
    p.pool_revision = s.snapshot.pool_revision;
    p.target_item = chosen.displayed_item;
    p.won = chosen.won;
    p.roll = random_generator.last;
    p.rate = chosen.probability_percent;
    p.ticket_slot = request->slot;
    reward = chosen.reward.item;
    uint32_t next = 0;
    if (!random_generator.Next(rules.success_rewards.size(), next))
      return false;
    p.next_item = rules.success_rewards.find(next)->second.item;
  } else {
    if (!s.snapshot.due)
      return false;
    p.kind = db::kFreeTicket;
    p.day = s.snapshot.due_day;
    p.ordinal = s.snapshot.due_ordinal;
  }
  InventoryMemory memory;
  CInventory shadow;
  shadow.SetInventoryMemory(&memory);
  if (!shadow.copy_transaction_state(*live))
    return false;
  shadow.detach_transaction_observers();
  s.effects.Clear();
  if (request && !lottery_transaction::PreviewDeleteInventoryItem(shadow,
                                                                  static_cast<INVEN_TYPE>(1),
                                                                  p.ticket_slot,
                                                                  1,
                                                                  static_cast<eItemDelReason>(3),
                                                                  s.effects))
    return false;
  CItem* prototype = G_CDataManager()->find_item(reward);
  if (!prototype || !prototype->vtable_)
    return false;
  Inven_Item item;
  (void)item.globally_unique_id_.reset();
  item.item_id_ = reward;
  G_CDataManager()->get_item_list()->create_item(static_cast<ENUM_ITEM_CREATE_TYPE>(2), item, 1);
  if (item.isAvatarItemType() || item.IsCreatureItemType() ||
      item.item_id_ != static_cast<int>(reward))
    return false;
  std::memcpy(p.reward, &item, sizeof(item));
  // Insertion preview failure must not leave partial changes: try a separate shadow.
  InventoryMemory grant_mem;
  CInventory grant;
  grant.SetInventoryMemory(&grant_mem);
  if (!grant.copy_transaction_state(shadow))
    return false;
  grant.detach_transaction_observers();
  lottery_transaction::InventoryEffectJournal grant_effects;
  int slot = lottery_transaction::PreviewInsertInventoryItem(
      grant, item, static_cast<eItemAddReason>(13), grant_effects);
  if (slot < 0) {
    p.via_mail = 1;
    if (!BuildMail(item, p))
      return false;
  } else {
    if (slot >= oldsrv::config::kMainInventoryPrimaryItemCount ||
        !shadow.copy_transaction_state(grant))
      return false;
    shadow.detach_transaction_observers();
    p.reward_slot = slot;
    s.effects.Append(grant_effects);
  }
  for (int n = 0; n < oldsrv::config::kMainInventoryItemCount; ++n) {
    const Inven_Item *a = live->GetInvenRef(1, n), *b = shadow.GetInvenRef(1, n);
    if (!a || !b)
      return false;
    if (!std::memcmp(a, b, sizeof(item)))
      continue;
    if (p.slot_count >= 2 || n >= oldsrv::config::kMainInventoryPrimaryItemCount)
      return false;
    db::Slot& v = p.slots[p.slot_count++];
    v.index = n;
    std::memcpy(v.before, a, sizeof(item));
    std::memcpy(v.after, b, sizeof(item));
  }
  if (!HashInventory(u, *live, p.before_sha) || !HashInventory(u, shadow, p.after_sha) ||
      !db::HashPlan(p) || !db::ValidPlan(p) || !s.effects.Prepare(*u))
    return false;
  out = p;
  return true;
}


bool Submit(Session& s, const db::Message& m, bool fence) {
  s.request = m;
  s.waiting = true;
  s.last = Clock::now();
  return fence ? db::QueueFenced(m) : db::Queue(m);
}


void BeginLoad(CUser* u, Session& s) {
  if (!Eligible(u) || !Open() || s.waiting || s.failed || u->get_state() != 3 ||
      u->isLocked4DataLoad() || HasOtherInventoryOwner(u) || !u->lock4DataLoad())
    return;
  s.locked = true;
  s.began = Clock::now();
  db::Message m;
  FillMessageHeader(m, u, s, db::kLoad);
  (void)Submit(s, m, false);
}


bool Apply(CUser* u, Session& s, const db::Message& m) {
  const db::Plan& p = m.plan;
  if (!s.locked || !db::ValidPlan(p) || p.origin_character != s.character ||
      p.origin_group != s.group || p.account != s.account)
    return false;
  if (m.phase == db::kWaitingMail) {
    (void)event11_remaining_mail::Submit(p.envelope);
    // The legacy mail worker and this feature worker are independent queues.
    // Wait for its callback or the bounded Tick retry instead of immediately
    // feeding an unfulfilled receipt back into the feature queue.
    s.request = m;
    s.request.operation = db::kReceipt;
    s.request.code = db::kOk;
    s.waiting = true;
    s.last = Clock::now();
    return true;
  }
  if (m.phase != db::kPrepared)
    return false;
  if (!MatchesInventoryImage(u, p, true)) {
    if (!MatchesInventoryImage(u, p, false))
      return false;
    CInventory* live = u->getCurCharacInvenW();
    InventoryMemory bm, am;
    CInventory before, after;
    before.SetInventoryMemory(&bm);
    after.SetInventoryMemory(&am);
    if (!before.copy_transaction_state(*live) || !after.copy_transaction_state(*live))
      return false;
    after.detach_transaction_observers();
    for (unsigned i = 0; i < p.slot_count; ++i) {
      Inven_Item* slot = after.GetInvenRef(1, p.slots[i].index);
      if (!slot)
        return false;
      std::memcpy(slot, p.slots[i].after, sizeof(Inven_Item));
    }
    uint8_t sha[32];
    if (!HashInventory(u, after, sha) || std::memcmp(sha, p.after_sha, 32) ||
        !live->commit_transaction_state(before, after))
      return false;
  }
  // Reconstruct publication effects from the immutable journal after reconnect.
  s.effects.Clear();
  for (unsigned i = 0; i < p.slot_count; ++i) {
    Inven_Item before, after;
    std::memcpy(&before, p.slots[i].before, sizeof(before));
    std::memcpy(&after, p.slots[i].after, sizeof(after));
    if (p.kind == db::kPull && p.slots[i].index == p.ticket_slot)
      s.effects.RecordItemDelete(1, before.get_add_info() - 1, 1, before, 3);
    if (!p.via_mail && p.slots[i].index == p.reward_slot) {
      s.effects.RecordDatabaseItemAdd(after.item_id_, 1, 3);
      s.effects.RecordItemAdd(1, after.get_add_info(), 1, after, 13);
    }
  }
  if (!s.effects.Prepare(*u))
    return false;
  db::Message next = m;
  next.operation = db::kFinalize;
  next.code = db::kOk;
  s.snapshot = next;
  if (event11_inventory_snapshot::Save(u, 380) != 1)
    return false;
  (void)Submit(s, next, true);
  return true;
}


void Prepare(CUser* u, Session& s, const policy::SwordRequest* request) {
  if (!u->lock4DataLoad()) {
    SendError(u);
    return;
  }
  s.locked = true;
  s.began = Clock::now();
  db::Message m;
  FillMessageHeader(m, u, s, db::kPrepare);
  if (!BuildInventoryPlan(u, s, request, m.plan)) {
    UnlockInventory(u, s);
    s.last = Clock::now();
    if (request)
      SendError(u);
    return;
  }
  s.requested = request != 0;
  s.snapshot = m;
  if (event11_inventory_snapshot::Save(u, 380) != 1) {
    FailSession(u, s);
    return;
  }
  (void)Submit(s, m, true);
}


} // namespace


const policy::SwordRules& Config() {
  return rules;
}


bool Initialize(bool mail) {
  if (initialized)
    return ready;
  initialized = true;
  // Without the registered lock owner the locked save below would be rejected
  // again; keeping the event off is safer than reaching the disconnect branch.
  if (!event11_inventory_snapshot::RegisterOwner(380, &OwnsDataLoadLock)) {
    CLog::instance()->logNotice("[event380] save permit owner registration failed");
    return false;
  }
  if (!mail || !G_CDataManager() || !LoadRules() || !random_generator.Open())
    return false;
  uint32_t i = 0;
  if (!random_generator.Next(rules.success_rewards.size(), i))
    return false;
  initial_item = rules.success_rewards.find(i)->second.item;
  ready = event11_remaining_mail::SetListener(380, OnMailResult);
  return ready;
}


bool IsReadyForUser(CUser* u) {
  if (!Eligible(u) || !Open())
    return false;
  auto i = sessions.find(u->GetUID());
  return i != sessions.end() && MatchesSession(u, *i->second) && i->second->loaded &&
         !i->second->failed;
}


bool HasPendingUser(int uid) {
  auto i = sessions.find(uid);
  return i != sessions.end() && (i->second->locked || i->second->waiting);
}


void OnCharacterReady(CUser* u) {
  if (!Eligible(u))
    return;
  auto i = sessions.find(u->GetUID());
  if (i != sessions.end() && MatchesSession(u, *i->second))
    return;
  std::unique_ptr<Session> v(new Session());
  Session& s = *v;
  s.owner = u;
  s.unique = u->get_unique_id();
  s.account = u->get_acc_id();
  s.character = u->getCurCharacNo();
  s.group = u->GetServerGroup();
  s.token = Next();
  sessions[u->GetUID()] = std::move(v);
  BeginLoad(u, s);
}


void OnDisconnect(CUser* u) {
  if (!u)
    return;
  auto i = sessions.find(u->GetUID());
  if (i != sessions.end() && MatchesSession(u, *i->second)) {
    if (i->second->waiting || i->second->locked)
      increase_chance_lottery::InvalidateCharacterCache(u);
    sessions.erase(i);
  }
}


int OnRequest(CUser* u, PacketBuf& p) {
  uint8_t bytes[32];
  policy::SwordRequest req;
  if (!u || p.get_binary(reinterpret_cast<char*>(bytes), 32) != 1 ||
      !p.is_business_read_complete() || p.getLastError() != 0 ||
      !policy::ReadSwordRequest(bytes, 32, req)) {
    SendError(u);
    return 0;
  }
  auto i = sessions.find(u->GetUID());
  if (!IsReadyForUser(u) || i == sessions.end() || i->second->waiting || u->get_state() != 3 ||
      u->isLocked4DataLoad() || u->CheckInTrade() || HasOtherInventoryOwner(u)) {
    SendError(u);
    return 0;
  }
  Session& s = *i->second;
  if (req.action == 1 && req.slot == 0 && req.displayed_item == 0 && req.count == 0) {
    s.requested = true;
    BeginLoad(u, s);
    return 0;
  }
  if (req.action != 2 || req.count != 1 || req.slot < 0 ||
      req.slot >= oldsrv::config::kMainInventoryPrimaryItemCount || req.displayed_item <= 0 ||
      s.snapshot.pending_id) {
    SendError(u);
    return 0;
  }
  if (static_cast<uint32_t>(req.displayed_item) != s.snapshot.pool_item) {
    SendReply(u, s.snapshot.pool_item);
    return 0;
  }
  Prepare(u, s, &req);
  return 0;
}


void OnDatabaseResult(CUser* u, const db::Message& m) {
  if (m.operation == db::kPoolInfo) {
    if (m.magic != db::kMagic || m.version != db::kVersion || m.campaign != db::kCampaign ||
        !pool_waiting || m.session_token != pool_request.session_token ||
        m.initial_poll != pool_request.initial_poll)
      return;
    pool_waiting = false;
    pool_last = Clock::now();
    if (m.code != db::kOk || m.notice_count > 4)
      return;
    pool_seen = true;
    pool_cursor = m.cursor;
    for (auto& row : sessions) {
      Session& s = *row.second;
      CUser* user = G_CGameManager()->getUser(row.first, 0);
      if (!MatchesSession(user, s) || !Eligible(user))
        continue;
      if (!s.waiting) {
        s.snapshot.pool_item = m.pool_item;
        s.snapshot.pool_revision = m.pool_revision;
      }
      for (unsigned n = 0; n < m.notice_count; ++n)
        if (std::memchr(m.notices[n].name, 0, 30))
          SendNotice(user, 3, m.notices[n].item, m.notices[n].name, m.pool_item);
    }
    return;
  }
  if (m.operation == db::kClear) {
    auto it = clears.find(ClearKey(m.server_group, m.account_id, m.run_key));
    if (it == clears.end())
      return;
    const db::Message& w = it->second.message;
    if (m.magic != w.magic || m.version != w.version || m.session_token != w.session_token ||
        m.unique_id != w.unique_id || m.character_id != w.character_id)
      return;
    if (m.code == db::kDatabaseError)
      return;
    clears.erase(it);
    for (auto& x : sessions)
      if (x.second->account == m.account_id)
        x.second->loaded = false;
    return;
  }
  if (!u)
    return;
  auto i = sessions.find(u->GetUID());
  if (i == sessions.end())
    return;
  Session& s = *i->second;
  if (s.failed || !MatchesDatabaseReply(u, s, m) || !s.waiting ||
      m.operation != s.request.operation)
    return;
  if (m.operation != db::kLoad && (m.plan.attempt_id != s.request.plan.attempt_id ||
                                   std::memcmp(m.plan.plan_sha, s.request.plan.plan_sha, 32)))
    return;
  s.last = Clock::now();
  if (m.code == db::kDatabaseError || (m.code == db::kBusy && m.operation != db::kPrepare)) {
    return;
  }
  if (m.code != db::kOk) {
    s.waiting = false;
    s.loaded = false;
    UnlockInventory(u, s);
    if (s.requested)
      SendError(u);
    s.requested = false;
    s.effects.Clear();
    return;
  }
  s.snapshot = m;
  if (m.phase == db::kPrepared || m.phase == db::kWaitingMail) {
    if (!Apply(u, s, m))
      FailSession(u, s);
    return;
  }
  if (m.operation == db::kLoad) {
    s.waiting = false;
    s.loaded = true;
    UnlockInventory(u, s);
    if (s.requested) {
      SendReply(u, m.pool_item);
      s.requested = false;
    }
    return;
  }
  if (m.phase != db::kDone) {
    FailSession(u, s);
    return;
  }
  if (!m.plan.via_mail && !MatchesInventoryImage(u, m.plan, true)) {
    FailSession(u, s);
    return;
  }
  s.effects.Publish(*u);
  s.effects.Clear();
  for (unsigned n = 0; n < m.plan.slot_count; ++n)
    u->SendUpdateItemList(
        static_cast<CUser::eSendTarget>(1), static_cast<ENUM_ITEMSPACE>(0), m.plan.slots[n].index);
  s.waiting = false;
  s.loaded = false;
  UnlockInventory(u, s);
  if (s.requested) {
    SendReply(u, m.pool_item);
    if (m.plan.kind == db::kPull) {
      Inven_Item reward;
      std::memcpy(&reward, m.plan.reward, sizeof(reward));
      SendNotice(u, m.plan.won ? 1 : 2, static_cast<uint32_t>(reward.item_id_), 0, 0);
    }
  }
  s.requested = false;
}


void OnProperDungeonClear(CUser* u, int dungeon_index, uint64_t run) {
  if (!Eligible(u) || !Open() || !run)
    return;
  CDungeon* dungeon = G_CDataManager()->get_dungeon(dungeon_index);
  if (!dungeon || dungeon->isNoFatigueDungeon() || dungeon->isEventDungeon())
    return;
  OnCharacterReady(u);
  auto i = sessions.find(u->GetUID());
  if (i == sessions.end())
    return;
  ClearKey key(u->GetServerGroup(), u->get_acc_id(), run);
  if (clears.count(key))
    return;
  ClearIntent x;
  FillMessageHeader(x.message, u, *i->second, db::kClear);
  x.message.run_key = run;
  x.last = Clock::now();
  clears[key] = x;
  (void)db::Queue(x.message);
}


void OnMailResult(const SIG_MAILBOX_PERSISTENCE_CONTEXT& c, bool persisted) {
  if (!persisted || c.consumer != 10)
    return;
  for (auto& row : sessions) {
    Session& s = *row.second;
    if (s.request.operation == db::kReceipt && s.request.plan.via_mail &&
        !std::memcmp(s.request.plan.envelope.token, c.delivery_token, 16))
      s.last = Clock::now() - std::chrono::seconds(3);
  }
}


void Tick() {
  if (!ready || !G_CGameManager())
    return;
  const auto now = Clock::now();
  for (auto& row : clears)
    if (now - row.second.last >= std::chrono::seconds(2)) {
      (void)db::Queue(row.second.message);
      row.second.last = now;
    }
  for (auto i = sessions.begin(); i != sessions.end();) {
    int uid = i->first;
    Session& s = *i->second;
    CUser* u = G_CGameManager()->getUser(uid, 0);
    if (!MatchesSession(u, s)) {
      sessions.erase(i++);
      continue;
    }
    ++i;
    if (s.failed)
      continue;
    if (s.waiting) {
      if (now - s.began >= std::chrono::seconds(30)) {
        FailSession(u, s);
        continue;
      }
      if (now - s.last >= std::chrono::seconds(2)) {
        if (s.request.operation == db::kReceipt)
          (void)event11_remaining_mail::Submit(s.request.plan.envelope);
        bool fence = s.request.operation == db::kPrepare || s.request.operation == db::kFinalize;
        (void)Submit(s, s.request, fence);
      }
      continue;
    }
    if (now - s.last < std::chrono::seconds(1))
      continue;
    if (!s.loaded) {
      BeginLoad(u, s);
      continue;
    }
    if (Open() && s.snapshot.due && !s.snapshot.pending_id && u->get_state() == 3 &&
        !u->isLocked4DataLoad() && !u->CheckInTrade() && !HasOtherInventoryOwner(u))
      Prepare(u, s, 0);
  }
  if (Open() && G_CEnvironment() && G_GameWorld() &&
      event367_db::ChannelAllowed(G_GameWorld()->GetChannelType()) &&
      now - pool_last >= std::chrono::seconds(2)) {
    if (!pool_waiting) {
      std::memset(&pool_request, 0, sizeof(pool_request));
      pool_request.magic = db::kMagic;
      pool_request.version = db::kVersion;
      pool_request.campaign = db::kCampaign;
      pool_request.operation = db::kPoolInfo;
      pool_request.user_idx = -1;
      pool_request.server_group = G_CEnvironment()->get_server_group();
      pool_request.initial_item = initial_item;
      pool_request.cursor = pool_cursor;
      pool_request.initial_poll = !pool_seen;
      pool_request.session_token = Next();
    }
    pool_waiting = db::Queue(pool_request);
    pool_last = now;
  }
}


} // namespace event380_runtime
