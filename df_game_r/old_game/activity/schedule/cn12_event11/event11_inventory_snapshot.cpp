#include "event11_inventory_snapshot.h"
#ifndef EVENT11_SNAPSHOT_TEST
#include "common/config.h"
#include "old_game/player/core/cuser.h"
#include "old_game/economy/inventory/inventory.h"
#include "infra/security/policy/checksum.h"
#endif
#include <cstring>
#include <vector>

namespace event11_inventory_snapshot {
namespace {
struct OwnerEntry {
  int event_id;
  LockOwner owns_lock;
};

OwnerEntry owners[] = {{116, 0}, {363, 0}, {367, 0}, {380, 0}, {425, 0}, {433, 0}};

struct Permit {
  CUser* user;
  int uid;
  uint32_t unique;
  int account;
  int character;
  int group;
  int event_id;
  bool consumed;
};

thread_local Permit* current_permit = 0;


LockOwner FindOwner(int event_id) {
  for (const auto& entry : owners) {
    if (entry.event_id == event_id)
      return entry.owns_lock;
  }
  return 0;
}


bool LoadedAndLocked(CUser* user) {
  return user && user->GetUID() >= 0 && user->get_unique_id() != 0 &&
         user->get_acc_id() > 0 && user->getCurCharacNo() > 0 && user->get_state() == 3 &&
         user->isLocked4DataLoad() && user->IsCharacInfoLoaded(static_cast<CACHE_SECTION>(1)) &&
         user->IsCharacInfoLoaded(static_cast<CACHE_SECTION>(11));
}


class PermitScope {
public:
  explicit PermitScope(Permit& permit) {
    current_permit = &permit;
  }


  ~PermitScope() {
    current_permit = 0;
  }

private:
  PermitScope(const PermitScope&) = delete;
  PermitScope& operator=(const PermitScope&) = delete;
};
} // namespace


bool RegisterOwner(int event_id, LockOwner owner) {
  if (!owner)
    return false;
  for (auto& entry : owners) {
    if (entry.event_id != event_id)
      continue;
    if (entry.owns_lock && entry.owns_lock != owner)
      return false;
    entry.owns_lock = owner;
    return true;
  }
  return false;
}


bool ConsumeSavePermit(CUser* user) {
  Permit* permit = current_permit;
  if (!permit || permit->consumed || !LoadedAndLocked(user) || permit->user != user ||
      permit->uid != user->GetUID() ||
      permit->unique != static_cast<uint32_t>(user->get_unique_id()) ||
      permit->account != user->get_acc_id() || permit->character != user->getCurCharacNo() ||
      permit->group != user->GetServerGroup())
    return false;
  LockOwner owner = FindOwner(permit->event_id);
  if (!owner || !owner(user))
    return false;
  permit->consumed = true;
  return true;
}


int Save(CUser* user, int event_id) {
  LockOwner owner = FindOwner(event_id);
  if (current_permit || !owner || !LoadedAndLocked(user) || !owner(user))
    return 0;
  Permit permit = {user,
                   user->GetUID(),
                   static_cast<uint32_t>(user->get_unique_id()),
                   user->get_acc_id(),
                   user->getCurCharacNo(),
                   user->GetServerGroup(),
                   event_id,
                   false};
  PermitScope scope(permit);
  const int result = user->SaveInventory();
  return result == 1 && permit.consumed ? 1 : 0;
}


#ifndef EVENT11_SNAPSHOT_TEST
bool Hash(CUser& user, const CInventory& inventory, uint8_t output[32]) {
  if (!output || !inventory.GetInvenStart(1))
    return false;
  Inven_Item equipment[oldsrv::config::kEquipmentTransferItemCount];
  Inven_Item items[oldsrv::config::kMainInventoryItemCount];
  for (int index = 0; index < oldsrv::config::kEquipmentTransferItemCount; ++index) {
    const Inven_Item* item = inventory.GetEquipmentSlotR(index);
    if (!item)
      return false;
    equipment[index] = *item;
  }
  std::memcpy(items, inventory.GetInvenStart(1), sizeof(items));
  CInventory::RemoveKCItem(equipment, items);
  if (user.get_state() == 10)
    CInventory::RemoveFPItem(equipment, items);
  for (int type = 1; type <= 2; ++type) {
    std::vector<InstanceRentalSystem::RentalInfo> rentals;
    if (user.getCurrentCharacRentalInfo(rentals, type) != 1)
      continue;
    for (const auto& rental : rentals) {
      int slot = 0;
      bool equipped = false;
      if (inventory.CheckExistItemInInventoryOrEquipment(rental.item_id, slot, equipped) != 1 ||
          equipped)
        continue;
      if (slot < 0 || slot >= oldsrv::config::kMainInventoryItemCount)
        return false;
      items[slot].reset();
    }
  }
  CNChecksumSha256 checksum;
  return checksum.MakeChecksumFromMemory(reinterpret_cast<const unsigned char*>(items),
                                        sizeof(items),
                                        output,
                                        32) == CHECKSUM_RESULT_OK;
}
#endif
} // namespace event11_inventory_snapshot
