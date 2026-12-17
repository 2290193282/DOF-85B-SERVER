#include "old_game/dungeon/tower/tower_quickslot_runtime.h"

#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/map/datamanager/map_runtime.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/player/core/cuser.h"
#include "old_game/pvp/battlefield/battle_field.h"
#include "old_game/social/party/party.h"
#include "infra/log/format/log_manager.h"

#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <new>

namespace tower_quickslot {
namespace {

const int kFirst = oldsrv::config::kMainInventoryQuickSlotFirst;
const int kLast = oldsrv::config::kMainInventoryQuickSlotLast;
const int kCount = 6;
static_assert(kFirst == 3 && kLast == 8, "native tower bank owns exactly six quickslots");
static_assert(sizeof(Inven_Item) == 61, "tower bank must preserve full persisted records");

struct Bank {
  CUser* owner;
  CInventory* inventory;
  CParty* party;
  WongWork::CDeathTower* tower;
  int uid, group, party_index, tower_index;
  uint32_t unique, account, character;
  uint64_t epoch;
  unsigned char normal[kCount][sizeof(Inven_Item)];
};

std::map<int, Bank> banks;
std::mutex bank_mutex;
uint64_t next_epoch = 1;
thread_local ScopedUseReply* use_reply = 0;
thread_local ScopedInsertContext* insert_context = 0;


bool IsQuickSlot(int slot) {
  return slot >= kFirst && slot <= kLast;
}


bool HasIdentity(CUser* user) {
  return user && user->GetUID() >= 0 && user->get_unique_id() != 0 && user->get_acc_id() > 0 &&
         user->getCurCharacNo() > 0 && user->GetServerGroup() >= 0 && user->GetServerGroup() < 18 &&
         user->getCurCharacInvenR();
}


bool Matches(CUser* user, const Bank& bank) {
  return HasIdentity(user) && user == bank.owner && user->GetUID() == bank.uid &&
         user->get_unique_id() == bank.unique &&
         static_cast<uint32_t>(user->get_acc_id()) == bank.account &&
         static_cast<uint32_t>(user->getCurCharacNo()) == bank.character &&
         user->GetServerGroup() == bank.group && user->getCurCharacInvenR() == bank.inventory;
}


bool OwnsTower(CUser* user, WongWork::CDeathTower* tower) {
  if (!HasIdentity(user) || user->get_state() != 10 || !tower || user->getDeathTower() != tower ||
      !user->GetParty() || !tower->ownsMoveMapRequest(user))
    return false;
  const CDungeon* const dungeon = tower->getCDungeonMGr()->getDungeon();
  return dungeon && dungeon->limitOfStackableItemInTower() == 1;
}


bool Active(CUser* user, const Bank& bank) {
  return Matches(user, bank) && user->GetParty() == bank.party &&
         user->GetPartyIndex() == bank.party_index &&
         user->getDeathTowerIndex() == bank.tower_index && OwnsTower(user, bank.tower);
}


bool QuickRows(CInventory* inventory, Inven_Item* rows[kCount]) {
  if (!inventory)
    return false;
  for (int index = 0; index < kCount; ++index) {
    rows[index] = inventory->GetInvenRef(1, kFirst + index);
    if (!rows[index])
      return false;
  }
  return true;
}


bool CatalogItem(const Inven_Item& item) {
  // PVF c1146797: IDs6516..6525 are the complete FP [waste instant item] catalog.
  // The server parser maps this literal to type0; client enum53 is independent.
  if (item.item_id_ < 6516 || item.item_id_ > 6525 || item.item_category_ != 2 ||
      item.get_add_info() <= 0)
    return false;
  CItem* const prototype = G_CDataManager()->find_item(item.item_id_);
  return prototype && prototype->vtable_ && prototype->is_stackable() == 1 &&
         static_cast<CStackableItem*>(prototype)->GetItemType() == 0;
}


bool SafeTemporaryRows(const Bank& bank, Inven_Item* rows[kCount]) {
  for (int index = 0; index < kCount; ++index) {
    if (rows[index]->item_id_ && !CatalogItem(*rows[index])) {
      LogManager::logFormat(
          1,
          "tower_quickslot_runtime.cpp",
          __PRETTY_FUNCTION__,
          0,
          "[TOWER_QUICKSLOT][INVARIANT_REJECT] uid=%d charac=%u epoch=%llu slot=%d item=%d count=%d",
          bank.uid,
          bank.character,
          static_cast<unsigned long long>(bank.epoch),
          kFirst + index,
          rows[index]->item_id_,
          rows[index]->get_add_info());
      return false;
    }
  }
  return true;
}


bool Restore(CUser* user, const Bank& bank) {
  Inven_Item* rows[kCount];
  if (!Matches(user, bank) || !QuickRows(bank.inventory, rows) || !SafeTemporaryRows(bank, rows) ||
      user->getCurCharacInvenW() != bank.inventory)
    return false;
  for (int index = 0; index < kCount; ++index)
    std::memcpy(rows[index], bank.normal[index], sizeof(Inven_Item));
  return true;
}


bool Detached(const Inven_Item* copied, size_t count, const CInventory* inventory) {
  if (!copied || count <= static_cast<size_t>(kLast) ||
      count > std::numeric_limits<size_t>::max() / sizeof(Inven_Item))
    return false;
  const uintptr_t begin = reinterpret_cast<uintptr_t>(copied);
  const size_t bytes = count * sizeof(Inven_Item);
  if (begin > std::numeric_limits<uintptr_t>::max() - bytes)
    return false;
  const uintptr_t end = begin + bytes;
  const Inven_Item* const live_items = inventory->GetInvenStart(1);
  const uintptr_t live = reinterpret_cast<uintptr_t>(live_items);
  const size_t live_bytes = oldsrv::config::kMainInventoryItemCount * sizeof(Inven_Item);
  return live_items && live <= std::numeric_limits<uintptr_t>::max() - live_bytes &&
         !(begin < live + live_bytes && live < end);
}


} // namespace


bool Begin(CUser* user, WongWork::CDeathTower* expected_tower) {
  std::lock_guard<std::mutex> guard(bank_mutex);
  if (!OwnsTower(user, expected_tower))
    return false;
  auto found = banks.find(user->GetUID());
  if (found != banks.end())
    return Active(user, found->second) && found->second.tower == expected_tower;
  Inven_Item* rows[kCount];
  if (!QuickRows(user->getCurCharacInvenR(), rows) ||
      next_epoch == std::numeric_limits<uint64_t>::max())
    return false;
  Bank bank = {};
  bank.owner = user;
  bank.inventory = user->getCurCharacInvenR();
  bank.party = user->GetParty();
  bank.tower = expected_tower;
  bank.uid = user->GetUID();
  bank.group = user->GetServerGroup();
  bank.party_index = user->GetPartyIndex();
  bank.tower_index = user->getDeathTowerIndex();
  bank.unique = user->get_unique_id();
  bank.account = user->get_acc_id();
  bank.character = user->getCurCharacNo();
  bank.epoch = next_epoch;
  for (int index = 0; index < kCount; ++index)
    std::memcpy(bank.normal[index], rows[index], sizeof(Inven_Item));
  if (user->getCurCharacInvenW() != bank.inventory)
    return false;
  try {
    if (!banks.insert(std::make_pair(bank.uid, bank)).second)
      return false;
  } catch (const std::bad_alloc&) {
    return false;
  }
  ++next_epoch;
  for (int index = 0; index < kCount; ++index)
    std::memset(rows[index], 0, sizeof(Inven_Item));
  return true;
}


uint64_t Epoch(CUser* user) {
  if (!user)
    return 0;
  std::lock_guard<std::mutex> guard(bank_mutex);
  const auto found = banks.find(user->GetUID());
  return found != banks.end() && Matches(user, found->second) ? found->second.epoch : 0;
}


bool End(CUser* user, uint64_t expected_epoch) {
  if (!user)
    return false;
  std::lock_guard<std::mutex> guard(bank_mutex);
  auto found = banks.find(user->GetUID());
  if (found == banks.end())
    return expected_epoch == 0;
  if (!expected_epoch || found->second.epoch != expected_epoch || !Restore(user, found->second))
    return false;
  banks.erase(found);
  return true;
}


bool RestoreBeforeCharacterChange(CUser* user) {
  if (!user)
    return false;
  std::lock_guard<std::mutex> guard(bank_mutex);
  auto found = banks.find(user->GetUID());
  if (found == banks.end()) {
    for (const auto& row : banks) {
      if (row.second.owner == user)
        return false;
    }
    return true;
  }
  if (!Restore(user, found->second))
    return false;
  banks.erase(found);
  return true;
}


bool ProjectSavedQuickSlots(CUser* user,
                            const CInventory* source_inventory,
                            int server_group,
                            uint32_t character,
                            Inven_Item* copied_main,
                            size_t item_count) {
  if (!HasIdentity(user) || source_inventory != user->getCurCharacInvenR() ||
      server_group != user->GetServerGroup() ||
      character != static_cast<uint32_t>(user->getCurCharacNo()) || !copied_main ||
      item_count <= static_cast<size_t>(kLast))
    return false;
  std::lock_guard<std::mutex> guard(bank_mutex);
  const auto found = banks.find(user->GetUID());
  if (found == banks.end()) {
    for (const auto& row : banks) {
      if (row.second.owner == user)
        return false;
    }
    return true;
  }
  const Bank& bank = found->second;
  Inven_Item* rows[kCount];
  if (!Matches(user, bank) || source_inventory != bank.inventory || server_group != bank.group ||
      character != bank.character || !QuickRows(bank.inventory, rows) ||
      !SafeTemporaryRows(bank, rows) || !Detached(copied_main, item_count, bank.inventory))
    return false;
  for (int index = 0; index < kCount; ++index)
    std::memcpy(&copied_main[kFirst + index], bank.normal[index], sizeof(Inven_Item));
  return true;
}


bool IsActive(const CUser* user) {
  if (!user)
    return false;
  CUser* const actor = const_cast<CUser*>(user);
  std::lock_guard<std::mutex> guard(bank_mutex);
  const auto found = banks.find(actor->GetUID());
  return found != banks.end() && Active(actor, found->second);
}


bool NormalizeSpace(CUser* user, int wire_space, int slot, int* canonical_space) {
  if (!canonical_space)
    return false;
  if (wire_space != 29) {
    *canonical_space = wire_space;
    return true;
  }
  if (!IsQuickSlot(slot) || !IsActive(user))
    return false;
  *canonical_space = 0;
  return true;
}


bool IsAllowedItem(const CUser* user, const Inven_Item& item) {
  return IsActive(user) && CatalogItem(item);
}


ScopedUseReply::ScopedUseReply(CUser* user, int slot, int wire_space)
    : previous_(use_reply), user_(user), epoch_(0), slot_(slot), enabled_(false) {
  int canonical = -1;
  if (wire_space == 29 && NormalizeSpace(user, wire_space, slot, &canonical)) {
    epoch_ = Epoch(user);
    enabled_ = epoch_ != 0;
  }
  use_reply = this;
}


ScopedUseReply::~ScopedUseReply() {
  if (use_reply == this)
    use_reply = previous_;
}


int ReplyItemSpace(CUser* user, int canonical_space) {
  if (canonical_space == 0 && use_reply && use_reply->enabled_ && use_reply->user_ == user &&
      IsQuickSlot(use_reply->slot_) && use_reply->epoch_ == Epoch(user) && IsActive(user))
    return 29;
  return canonical_space;
}


ScopedInsertContext::ScopedInsertContext(CUser* recipient)
    : previous_(insert_context), user_(recipient), inventory_(0), uid_(-1), group_(-1), unique_(0),
      account_(0), character_(0), epoch_(0), valid_(false) {
  if (HasIdentity(recipient)) {
    inventory_ = recipient->getCurCharacInvenR();
    uid_ = recipient->GetUID();
    group_ = recipient->GetServerGroup();
    unique_ = recipient->get_unique_id();
    account_ = recipient->get_acc_id();
    character_ = recipient->getCurCharacNo();
    epoch_ = Epoch(recipient);
    valid_ = true;
  }
  insert_context = this;
}


ScopedInsertContext::~ScopedInsertContext() {
  if (insert_context == this)
    insert_context = previous_;
}


bool AllowAutomaticQuickSlot(CUser* parent, const Inven_Item& item) {
  CUser* actor = parent;
  if (!actor && insert_context) {
    const ScopedInsertContext& context = *insert_context;
    actor = context.user_;
    if (!context.valid_ || !HasIdentity(actor) || actor->GetUID() != context.uid_ ||
        actor->get_unique_id() != context.unique_ ||
        static_cast<uint32_t>(actor->get_acc_id()) != context.account_ ||
        static_cast<uint32_t>(actor->getCurCharacNo()) != context.character_ ||
        actor->GetServerGroup() != context.group_ ||
        actor->getCurCharacInvenR() != context.inventory_ || Epoch(actor) != context.epoch_)
      return false;
  }
  if (!actor)
    return true;
  {
    std::lock_guard<std::mutex> guard(bank_mutex);
    const auto found = banks.find(actor->GetUID());
    if (found == banks.end()) {
      for (const auto& row : banks) {
        if (row.second.owner == actor)
          return false;
      }
      return true;
    }
    if (!Matches(actor, found->second))
      return false;
  }
  return IsAllowedItem(actor, item);
}


} // namespace tower_quickslot
