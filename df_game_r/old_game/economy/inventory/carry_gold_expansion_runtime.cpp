#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "old_game/economy/inventory/carry_gold_expansion_policy.h"
#include "old_data/db/inventory/db_carry_gold_expansion.h"
#include "old_game/economy/inventory/account_item_state_notification_protocol.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/appearance/pet/creature_growth_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"
#include "old_game/activity/reward/increase_chance_lottery_runtime.h"
#include "old_game/appearance/avatar/avatar_emblem_mutation_runtime.h"
#include "old_game/progression/career/expert_job_giveup_runtime.h"
#include "old_game/dungeon/raid/raid_inventory_reward.h"
#include "old_game/economy/equipment/cn_rental_runtime.h"
#include "infra/concurrent/thread/mutex.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/PacketEnum.h"

#include <atomic>
#include <chrono>
#include <climits>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <vector>

namespace carry_gold {
namespace {
namespace db = carry_gold_db;

struct Session {
  CUser* owner;
  uint32_t account, character, login_tick;
  uint32_t unique_id;
  uint64_t generation;
  int group;
  uint8_t stage;
  bool installed;


  Session()
      : owner(0), account(0), character(0), login_tick(0), unique_id(0), generation(0), group(-1),
        stage(0), installed(false) {
  }


};

struct Pending {
  CUser* owner;
  db::Request request;
  uint32_t live_money;
  bool failed, published;
  std::time_t began, last_attempt;
  PacketBuf command_packet, stage_packet, money_packet;
  lottery_transaction::InventoryEffectJournal effects;


  Pending()
      : owner(0), live_money(0), failed(false), published(false), began(std::time(0)),
        last_attempt(began) {
    std::memset(&request, 0, sizeof(request));
  }


};

Mutex mutex;

struct Epoch {
  CUser* owner;
  uint32_t unique;
  uint64_t generation;
};

std::map<int, Epoch> epochs;
uint64_t epoch_sequence = 0;
std::map<int, Session> sessions;
std::map<int, std::shared_ptr<Pending>> pending;
std::map<int, std::shared_ptr<Pending>> waiting_loads;
__thread Pending* load_save_permit = 0;
__thread bool load_save_available = false;
__thread Pending* wallet_apply_permit = 0;
std::atomic<uint32_t> sequence(1);
const uint32_t nonce =
    static_cast<uint32_t>(std::chrono::high_resolution_clock::now().time_since_epoch().count()) ^
    static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&sequence));


uint64_t NewToken() {
  uint32_t next = sequence.fetch_add(1);
  if (!next)
    next = sequence.fetch_add(1);
  return (uint64_t(std::time(0)) << 32) | uint64_t(next * 0x9e3779b9u ^ nonce);
}


bool SameIdentity(CUser* user, const db::Request& request) {
  return user && user->getCurCharacR() && user->GetUID() == request.user_idx &&
                        user->GetServerGroup() == request.server_group &&
                        uint32_t(user->get_acc_id()) == request.account_id &&
                        uint32_t(user->getCurCharacNo()) == request.charac_no &&
                        uint32_t(user->GetLoginTick()) == request.login_tick &&
                        uint32_t(user->get_unique_id()) == request.unique_id;
}


bool Matches(CUser* user, const db::Request& request) {
  if (!SameIdentity(user, request))
    return false;
  MutexGuard lock(&mutex);
  const std::map<int, Epoch>::const_iterator e = epochs.find(request.user_idx);
  return e != epochs.end() && e->second.owner == user && e->second.unique == request.unique_id &&
         e->second.generation == request.session_generation;
}


bool Matches(CUser* user, const Session& session) {
  return user && user == session.owner && user->getCurCharacR() &&
         uint32_t(user->get_acc_id()) == session.account &&
         uint32_t(user->getCurCharacNo()) == session.character &&
         uint32_t(user->GetLoginTick()) == session.login_tick &&
         uint32_t(user->get_unique_id()) == session.unique_id &&
         user->GetServerGroup() == session.group && epochs.count(user->GetUID()) &&
         epochs[user->GetUID()].owner == user &&
         epochs[user->GetUID()].generation == session.generation;
}


bool OtherOwner(CUser* user) {
  return creature_growth::HasPendingUser(user->GetUID()) ||
         avatar_emblem_mutation::HasPendingUser(user->GetUID()) ||
         increase_chance_lottery::HasPendingUser(user->GetUID()) ||
         expert_job_giveup::HasPendingUser(user) ||
         raid_inventory_reward::HasPendingUser(user->GetUID()) ||
         cn_rental::HasPendingUser(user->GetUID());
}


bool BuildCommand(PacketGuard& packet, uint8_t stage, uint32_t code) {
  // Current-CN @0x00b1eff0 reads twelve response bytes after presence:
  // opaque i32, stage:u8 + three pad bytes, result:i32. No pointer is sent.
  return packet.get() && packet.put_header(1, ENUM_CMDPACKET_UPGRADE_CARRY_GOLD) == 1 &&
         packet.put_byte(1) == 1 && packet.put_int(0) == 1 && packet.put_byte(stage) == 1 &&
         packet.put_byte(0) == 1 && packet.put_byte(0) == 1 && packet.put_byte(0) == 1 &&
         packet.put_int(static_cast<int>(code)) == 1 && packet.finalize(true) != 0 &&
         packet.is_finallized() && packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}


void Error(CUser* user, uint8_t stage, uint32_t code) {
  PacketGuard packet;
  if (user && BuildCommand(packet, stage, code))
    user->Send(packet);
}


bool Send(CUser* user, PacketBuf& buffer) {
  PacketGuard packet(&buffer);
  return user && packet.is_finallized() && !packet.getLastError() && user->Send(packet) == 1;
}


void Fail(CUser* user, Pending& operation) {
  operation.failed = true;
  if (!Matches(user, operation.request))
    return;
  (void)user->lock4DataLoad();
  increase_chance_lottery::InvalidateCharacterCache(user);
  user->DisConnSig(static_cast<DISCONN_SIG>(6), false, 0);
}


bool Ready(CUser* user) {
  return user && user->getCurCharacR() && user->GetUID() >= 0 && user->get_unique_id() != 0 &&
         user->get_acc_id() > 0 && user->getCurCharacNo() > 0 && user->GetServerGroup() >= 0 &&
         user->GetServerGroup() < 18 && !user->isLocked4DataLoad() && user->get_state() == 3 &&
         user->getCurCharacInvenR() && !user->CheckInTrade();
}


bool ReadyForLoad(CUser* user) {
  return user && user->getCurCharacR() && user->GetUID() >= 0 && user->get_unique_id() != 0 &&
         user->get_acc_id() > 0 && user->getCurCharacNo() > 0 && user->GetServerGroup() >= 0 &&
         user->GetServerGroup() < 18 && !user->isLocked4DataLoad() && user->get_state() >= 3 &&
         user->get_state() <= 5 && user->getCurCharacInvenR() && !user->CheckInTrade();
}


struct LoadSavePermit {
  explicit LoadSavePermit(Pending* operation) {
    load_save_permit = operation;
    load_save_available = true;
  }
  ~LoadSavePermit() {
    load_save_available = false;
    load_save_permit = 0;
  }
};


struct WalletApplyPermit {
  Pending* previous;
  explicit WalletApplyPermit(Pending* operation) : previous(wallet_apply_permit) {
    wallet_apply_permit = operation;
  }
  ~WalletApplyPermit() {
    wallet_apply_permit = previous;
  }
};


bool TryBeginLoad(const std::shared_ptr<Pending>& p) {
  CUser* const user = p ? p->owner : 0;
  if (!p || p->failed || !Matches(user, p->request) || !ReadyForLoad(user) || OtherOwner(user))
    return false;
  {
    MutexGuard lock(&mutex);
    const std::map<int, std::shared_ptr<Pending>>::const_iterator wait = waiting_loads.find(user->GetUID());
    if (pending.count(user->GetUID()) || wait == waiting_loads.end() || wait->second != p)
      return false;
  }
  p->live_money = static_cast<uint32_t>(user->getCurCharacMoney());
  {
    LoadSavePermit permit(p.get());
    if (user->SaveInventory() != 1)
      return false;
  }
  {
    MutexGuard lock(&mutex);
    const std::map<int, std::shared_ptr<Pending>>::const_iterator wait = waiting_loads.find(user->GetUID());
    if (pending.count(user->GetUID()) || wait == waiting_loads.end() || wait->second != p)
      return false;
    pending[user->GetUID()] = p;
  }
  (void)user->lock4DataLoad();
  increase_chance_lottery::InvalidateCharacterCache(user);
  if (!db::Queue(p->request)) {
    {
      MutexGuard lock(&mutex);
      const std::map<int, std::shared_ptr<Pending>>::iterator active = pending.find(user->GetUID());
      if (active != pending.end() && active->second == p)
        pending.erase(active);
    }
    if (Matches(user, p->request))
      (void)user->unlock4DataLoad();
    return false;
  }
  p->began = p->last_attempt = std::time(0);
  return true;
}


bool Prepare(CUser* user, Pending& operation) {
  PacketGuard command(&operation.command_packet), state(&operation.stage_packet);
  if (!BuildCommand(command, operation.request.target_stage, 0) ||
      !account_item_state_protocol::BuildUpgradeCarryGoldNotification(
          state, operation.request.target_stage))
    return false;
  // Serialize the future money row without touching the live wallet or its
  // audit observers. Allocation failure is still before the durable intent.
  InventoryMemory memory;
  CInventory preview;
  if (!preview.SetInventoryMemory(&memory) ||
      !preview.copy_transaction_state(*user->getCurCharacInvenR()))
    return false;
  preview.set_money(operation.request.after_money);
  preview.set_parent(user);
  PacketGuard money(&operation.money_packet);
  if (money.put_header(0, ENUM_NOTIPACKET_UPDATE_ITEM_LIST) != 1 || money.put_byte(0) != 1 ||
      money.put_short(1) != 1 ||
      preview.MakeItemPacket(static_cast<INVEN_TYPE>(1), 0, money) != 1 || money.getLastError() ||
      !money.finalize(true))
    return false;
  // Reason zero is the native generic debit bucket; the carry-gold DB journal
  // supplies the exact business purpose and immutable fee/stage identity.
  operation.effects.RecordMoneySubtract(operation.request.after_money, kUpgradeFee, kUpgradeFee, 0);
  return operation.effects.Prepare(*user);
}


bool Begin(CUser* user, uint32_t operation, uint8_t target_stage) {
  if (!Ready(user) || HasPendingUser(user->GetUID()) || OtherOwner(user))
    return false;
  std::shared_ptr<Pending> p(new Pending);
  p->owner = user;
  p->request.magic = db::kMagic;
  p->request.version = db::kVersion;
  p->request.operation = operation;
  p->request.token = NewToken();
  p->request.user_idx = user->GetUID();
  p->request.server_group = user->GetServerGroup();
  p->request.account_id = user->get_acc_id();
  p->request.charac_no = user->getCurCharacNo();
  p->request.login_tick = static_cast<uint32_t>(user->GetLoginTick());
  p->request.unique_id = static_cast<uint32_t>(user->get_unique_id());
  p->live_money = static_cast<uint32_t>(user->getCurCharacMoney());
  if (operation == db::kApply) {
    Session session;
    {
      MutexGuard lock(&mutex);
      const std::map<int, Session>::const_iterator it = sessions.find(user->GetUID());
      if (it == sessions.end() || !Matches(user, it->second))
        return false;
      session = it->second;
    }
    if (!session.installed || user->get_charac_level() < kMinimumLevel)
      return false;
    p->request.session_generation = session.generation;
    p->request.before_stage = session.stage;
    p->request.target_stage = target_stage;
    p->request.before_money = p->live_money;
    if (!PlanPurchase(session.stage, target_stage, p->live_money, &p->request.after_money) ||
        !Prepare(user, *p))
      return false;
  } else {
    MutexGuard lock(&mutex);
    if (++epoch_sequence == 0)
      ++epoch_sequence;
    p->request.session_generation = epoch_sequence;
  }
  if (!db::ValidRequest(p->request) || user->SaveInventory() != 1)
    return false;
  // All snapshots queued before this one drain before the queue-6 operation.
  // A live fence prevents later saves until durable completion and its ACK.
  {
    MutexGuard lock(&mutex);
    if (pending.count(user->GetUID()))
      return false;
    Epoch epoch = {user, p->request.unique_id, p->request.session_generation};
    epochs[user->GetUID()] = epoch;
    pending[user->GetUID()] = p;
  }
  (void)user->lock4DataLoad();
  increase_chance_lottery::InvalidateCharacterCache(user);
  if (!db::Queue(p->request)) {
    {
      MutexGuard lock(&mutex);
      pending.erase(user->GetUID());
    }
    (void)user->unlock4DataLoad();
    return false;
  }
  return true;
}


void Finish(CUser* user, const std::shared_ptr<Pending>& p) {
  {
    MutexGuard lock(&mutex);
    pending.erase(p->request.user_idx);
    const std::map<int, std::shared_ptr<Pending>>::iterator wait = waiting_loads.find(p->request.user_idx);
    if (wait != waiting_loads.end() && wait->second == p)
      waiting_loads.erase(wait);
  }
  if (Matches(user, p->request))
    (void)user->unlock4DataLoad();
}


} // namespace


bool HasPendingUser(int user_idx) {
  MutexGuard lock(&mutex);
  return pending.count(user_idx) != 0 || waiting_loads.count(user_idx) != 0;
}


bool CanMutateWallet(CUser* user) {
  if (!user)
    return true;
  MutexGuard lock(&mutex);
  const std::map<int, std::shared_ptr<Pending>>::const_iterator wait = waiting_loads.find(user->GetUID());
  if (wait != waiting_loads.end() && wait->second->owner == user && SameIdentity(user, wait->second->request))
    return false;
  const std::map<int, std::shared_ptr<Pending>>::const_iterator active = pending.find(user->GetUID());
  if (active != pending.end() && active->second->owner == user && SameIdentity(user, active->second->request)) {
    const Pending& p = *active->second;
    const std::map<int, Epoch>::const_iterator epoch = epochs.find(user->GetUID());
    return wallet_apply_permit == &p && !p.failed && !p.published &&
           p.request.operation == db::kApply && epoch != epochs.end() &&
           epoch->second.owner == user && epoch->second.unique == p.request.unique_id &&
           epoch->second.generation == p.request.session_generation;
  }
  const std::map<int, Session>::const_iterator s = sessions.find(user->GetUID());
  if (s != sessions.end() && Matches(user, s->second))
    return true;
  const std::map<int, Epoch>::const_iterator epoch = epochs.find(user->GetUID());
  // No bound carry selection means the original inventory loader still owns
  // its installation. A bound-but-unverified selection remains fail closed.
  return epoch == epochs.end() || epoch->second.owner != user ||
         epoch->second.unique != static_cast<uint32_t>(user->get_unique_id());
}


bool ConsumeSavePermit(CUser* user, bool inventory_only) {
  if (inventory_only || !load_save_available || !load_save_permit ||
      load_save_permit->owner != user || load_save_permit->request.operation != db::kLoad ||
      !Matches(user, load_save_permit->request))
    return false;
  load_save_available = false;
  return true;
}


void ClearLiveSidecar(CUser* user) {
  if (!user)
    return;
  MutexGuard lock(&mutex);
  const std::map<int, std::shared_ptr<Pending>>::iterator p = pending.find(user->GetUID());
  if (p != pending.end() && p->second->owner == user)
    pending.erase(p);
  const std::map<int, std::shared_ptr<Pending>>::iterator wait = waiting_loads.find(user->GetUID());
  if (wait != waiting_loads.end() && wait->second->owner == user)
    waiting_loads.erase(wait);
  const std::map<int, Session>::iterator s = sessions.find(user->GetUID());
  if (s != sessions.end() && s->second.owner == user)
    sessions.erase(s);
  const std::map<int, Epoch>::iterator e = epochs.find(user->GetUID());
  if (e != epochs.end() && e->second.owner == user) {
    if (++epoch_sequence == 0)
      ++epoch_sequence;
    epochs.erase(e);
  }
}


void LoadState(CUser* user) {
  if (!user || !user->getCurCharacR() || user->GetUID() < 0 || !user->get_unique_id() ||
      user->get_acc_id() <= 0 || user->getCurCharacNo() <= 0 || !user->getCurCharacInvenR())
    return;
  std::shared_ptr<Pending> p;
  {
    MutexGuard lock(&mutex);
    if (pending.count(user->GetUID()))
      return;
    const std::map<int, std::shared_ptr<Pending>>::const_iterator wait = waiting_loads.find(user->GetUID());
    if (wait != waiting_loads.end() && wait->second->owner == user && SameIdentity(user, wait->second->request)) {
      p = wait->second;
    } else {
      p.reset(new Pending);
      p->owner = user;
      p->request.magic = db::kMagic;
      p->request.version = db::kVersion;
      p->request.operation = db::kLoad;
      p->request.token = NewToken();
      p->request.user_idx = user->GetUID();
      p->request.server_group = user->GetServerGroup();
      p->request.account_id = user->get_acc_id();
      p->request.charac_no = user->getCurCharacNo();
      p->request.login_tick = static_cast<uint32_t>(user->GetLoginTick());
      p->request.unique_id = static_cast<uint32_t>(user->get_unique_id());
      if (++epoch_sequence == 0)
        ++epoch_sequence;
      p->request.session_generation = epoch_sequence;
      Epoch epoch = {user, p->request.unique_id, p->request.session_generation};
      epochs[user->GetUID()] = epoch;
      sessions.erase(user->GetUID());
      waiting_loads[user->GetUID()] = p;
    }
  }
  // Register before attempting. Other read-only login owners can keep the
  // user unlocked until their display replies finish; this load is retried.
  p->last_attempt = std::time(0);
  (void)TryBeginLoad(p);
}


int LimitForUser(CUser* user, int legacy_limit) {
  if (!user || !user->getCurCharacR() || user->get_charac_level() < kMinimumLevel ||
      legacy_limit == INT_MAX)
    return legacy_limit;
  MutexGuard lock(&mutex);
  const std::map<int, Session>::const_iterator s = sessions.find(user->GetUID());
  return s != sessions.end() && Matches(user, s->second) && s->second.installed && s->second.stage
             ? static_cast<int>(LimitForStage(s->second.stage))
             : legacy_limit;
}


void TickPendingFailures() {
  std::vector<std::shared_ptr<Pending>> work;
  std::vector<std::shared_ptr<Pending>> waiting;
  {
    MutexGuard lock(&mutex);
    for (std::map<int, std::shared_ptr<Pending>>::const_iterator i = pending.begin();
         i != pending.end();
         ++i)
      work.push_back(i->second);
    for (std::map<int, std::shared_ptr<Pending>>::const_iterator i = waiting_loads.begin();
         i != waiting_loads.end(); ++i)
      if (!pending.count(i->first))
        waiting.push_back(i->second);
  }
  const std::time_t now = std::time(0);
  for (size_t i = 0; i < waiting.size(); ++i) {
    Pending& p = *waiting[i];
    if (!Matches(p.owner, p.request)) {
      MutexGuard lock(&mutex);
      const std::map<int, std::shared_ptr<Pending>>::iterator old = waiting_loads.find(p.request.user_idx);
      if (old != waiting_loads.end() && old->second == waiting[i])
        waiting_loads.erase(old);
      continue;
    }
    if (p.failed || now - p.began >= 60) {
      Fail(p.owner, p);
      continue;
    }
    if (now - p.last_attempt >= 1) {
      p.last_attempt = now;
      (void)TryBeginLoad(waiting[i]);
    }
  }
  for (size_t i = 0; i < work.size(); ++i) {
    Pending& p = *work[i];
    if (!Matches(p.owner, p.request))
      continue;
    if (p.failed || now - p.began >= 60) {
      Fail(p.owner, p);
      continue;
    }
    if (now - p.last_attempt >= 5) {
      p.last_attempt = now;
      (void)db::Queue(p.request);
    }
  }
}


int Purchase(CUser* user, uint8_t target_stage) {
  if (!user)
    return 0;
  Session session;
  bool found = false;
  {
    MutexGuard lock(&mutex);
    const std::map<int, Session>::const_iterator it = sessions.find(user->GetUID());
    if (it != sessions.end() && Matches(user, it->second)) {
      session = it->second;
      found = true;
    }
  }
  if (HasPendingUser(user->GetUID()))
    return 0;
  if (!found) {
    LoadState(user);
    Error(user, 0, db::kRecoveryPending);
    return 0;
  }
  if (target_stage == session.stage && Ready(user) && session.installed) {
    Error(user, session.stage, 0);
    return 0; // exact-stage retry, no new fee
  }
  if (!Begin(user, db::kApply, target_stage))
    Error(user, session.stage, db::kInvalid);
  return 0;
}


int OnReply(CUser* user, const db::Result& result) {
  std::shared_ptr<Pending> p;
  {
    MutexGuard lock(&mutex);
    const std::map<int, std::shared_ptr<Pending>>::const_iterator it =
        pending.find(result.request.user_idx);
    if (it == pending.end())
      return 0;
    p = it->second;
  }
  if (!p || p->failed || p->owner != user || !Matches(user, p->request) ||
      std::memcmp(&p->request, &result.request, sizeof(p->request)) ||
      result.stage > kMaximumStage || result.reserved[0] || result.reserved[1] ||
      result.reserved[2])
    return 0;
  if (result.code != db::kSuccess) {
    if (result.code == db::kDatabaseFailure || result.code == db::kRecoveryPending)
      return 0;
    if (p->request.operation == db::kLoad && result.code == db::kNotInstalled) {
      Session session;
      session.owner = user;
      session.account = p->request.account_id;
      session.character = p->request.charac_no;
      session.login_tick = p->request.login_tick;
      session.unique_id = p->request.unique_id;
      session.generation = p->request.session_generation;
      session.group = p->request.server_group;
      {
        MutexGuard lock(&mutex);
        sessions[user->GetUID()] = session;
      }
      PacketGuard state;
      if (!account_item_state_protocol::BuildUpgradeCarryGoldNotification(state, 0) ||
          user->Send(state) != 1) {
        Fail(user, *p);
        return 0;
      }
    } else
      Error(user, p->request.before_stage, result.code);
    if (p->request.operation == db::kLoad && result.code != db::kNotInstalled) {
      Fail(user, *p);
      return 0;
    }
    Finish(user, p);
    return 0;
  }
  if (p->request.operation == db::kLoad) {
    if (uint32_t(user->getCurCharacMoney()) != result.money) {
      Fail(user, *p);
      return 0;
    }
    Session session;
    session.owner = user;
    session.account = p->request.account_id;
    session.character = p->request.charac_no;
    session.login_tick = p->request.login_tick;
    session.unique_id = p->request.unique_id;
    session.generation = p->request.session_generation;
    session.group = p->request.server_group;
    session.stage = result.stage;
    session.installed = true;
    {
      MutexGuard lock(&mutex);
      sessions[user->GetUID()] = session;
    }
    PacketGuard state;
    if (!account_item_state_protocol::BuildUpgradeCarryGoldNotification(state, result.stage) ||
        user->Send(state) != 1) {
      Fail(user, *p);
      return 0;
    }
    Finish(user, p);
    return 0;
  }
  if (result.stage != p->request.target_stage || result.money != p->request.after_money) {
    Fail(user, *p);
    return 0;
  }
  if (p->request.operation == db::kFinalize) {
    Finish(user, p);
    return 0;
  }
  if (p->published || uint32_t(user->getCurCharacMoney()) != p->request.before_money) {
    Fail(user, *p);
    return 0;
  }
  CInventory* const inventory = user->getCurCharacInvenW();
  if (!inventory) {
    Fail(user, *p);
    return 0;
  }
  {
    // This is the only live mutation allowed while our own durable purchase
    // fence is active. No callback or audit runs inside this assignment scope.
    WalletApplyPermit permit(p.get());
    inventory->set_money(result.money);
  }
  if (uint32_t(inventory->get_money()) != result.money) {
    Fail(user, *p);
    return 0;
  }
  {
    MutexGuard lock(&mutex);
    sessions[user->GetUID()].stage = result.stage;
  }
  if (!Send(user, p->money_packet) || !Send(user, p->stage_packet) ||
      !Send(user, p->command_packet)) {
    Fail(user, *p);
    return 0;
  }
  p->effects.Publish(*user);
  p->published = true;
  p->request.operation = db::kFinalize;
  p->last_attempt = std::time(0);
  (void)db::Queue(p->request);
  return 0;
}


} // namespace carry_gold


int Dispatcher_UpgradeCarryGold::dispatch_template(CUser* user, PacketBuf& packet) {
  // BeginCommand writes its separate 13B wire header. The raw producer then
  // appends 14B business data, with only byte13 initialized to next-stage.
  unsigned char ignored = 0, stage = 0;
  for (int i = 0; i < 13; ++i)
    if (packet.get_byte(ignored) != 1)
      return 0;
  if (packet.get_byte(stage) != 1 || !packet.is_business_read_complete() || stage < 1u ||
      stage > carry_gold::kMaximumStage)
    return 0;
  return carry_gold::Purchase(user, stage);
}


int carry_gold_db::Reply::dispatch_sig(CUser* user, char* payload, int payload_size) {
  if (!payload || payload_size != static_cast<int>(sizeof(Result)))
    return 0;
  Result result;
  std::memcpy(&result, payload, sizeof(result));
  if (!ValidRequest(result.request))
    return 0;
  return carry_gold::OnReply(user, result);
}
