#include "old_game/economy/inventory/charm_energy_runtime.h"

#include <algorithm>
#include <cstring>
#include <stdint.h>

#include "common/config.h"
#include "common/manager/global_lifecycle.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_game/economy/equipment/equipment_material_mutation.h"
#include "old_game/economy/inventory/charm_energy_policy.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"


namespace {

struct ChargingRequest {
  uint32_t opaque[4];
  int32_t first_slot;
  int32_t second_slot;
};


bool ReadRequest(PacketBuf& packet, ChargingRequest& request) {
  // Current-CN sender @0x004fe7e0 writes precisely 24 bytes. The first
  // sixteen are uninitialized opaque UI storage, never an authority source.
  for (int index = 0; index < 4; ++index) {
    if (packet.get_int(request.opaque[index]) != 1) return false;
  }
  return packet.get_int(request.first_slot) == 1 &&
         packet.get_int(request.second_slot) == 1 &&
         packet.is_business_read_complete();
}


bool BuildResponse(PacketGuard& packet, int result, int charm_slot,
                    int energy) {
  // Native CN consumer @0x004fe4d0 reads a 20-byte body after the generic
  // presence byte. +4 result, +8 Charm index, +16 current energy; +0/+12
  // are opaque at this consumer and have no executable pointer semantics.
  return packet.get() &&
         packet.put_header(1, ENUM_CMDPACKET_CHARGING_CHARM_ENERGY) == 1 &&
         packet.put_byte(1) == 1 && packet.put_int(0) == 1 &&
         packet.put_int(result) == 1 && packet.put_int(charm_slot) == 1 &&
         packet.put_int(0) == 1 && packet.put_int(energy) == 1 &&
         packet.finalize(true) != 0 && packet.is_finallized() &&
         packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}


void SendFailure(CUser* user, int result) {
  PacketGuard packet;
  if (user && BuildResponse(packet, result, -1, -1)) user->Send(packet);
}


CEquipItem* FindCharm(const Inven_Item& item) {
  if (item.item_category_ != 1 || item.item_id_ <= 0) return 0;
  CItem* const prototype = G_CDataManager()->find_item(item.item_id_);
  if (!prototype || !prototype->vtable_ || prototype->is_stackable()) return 0;
  CEquipItem* const equipment = static_cast<CEquipItem*>(prototype);
  return equipment->GetItemType() == oldsrv::config::kEquipmentTypeCharm
             ? equipment : 0;
}


CStackableItem* FindChargingItem(const Inven_Item& item) {
  if (item.item_category_ != 2 || item.item_id_ <= 0 || item.add_info_ <= 0)
    return 0;
  CItem* const prototype = G_CDataManager()->find_item(item.item_id_);
  if (!prototype || prototype->is_stackable() != 1) return 0;
  CStackableItem* const material = static_cast<CStackableItem*>(prototype);
  return material->stackable_action_type_ == 113 &&
                 material->action_values().size() == 2u
             ? material : 0;
}


bool Restore(CInventory* inventory, int slot, const Inven_Item& before) {
  (void)inventory->update_item(static_cast<INVEN_TYPE>(1), slot, before);
  const Inven_Item* const current = inventory->GetInvenRef(1, slot);
  return current && std::memcmp(current, &before, sizeof(before)) == 0;
}

}  // namespace


namespace charm_energy {

void ConsumeForRoom(CUser* user) {
  if (!user || !user->getCurCharacR()) return;
  CInventory* const inventory = user->getCurCharacInvenW();
  if (!inventory) return;
  for (int slot = oldsrv::config::kMainInventoryQuickSlotFirst;
       slot <= oldsrv::config::kMainInventoryQuickSlotLast; ++slot) {
    const Inven_Item* const current = inventory->GetInvenRef(1, slot);
    if (!current) continue;
    const Inven_Item before = *current;
    CEquipItem* const charm = FindCharm(before);
    if (!charm) continue;
    uint16_t energy = 0;
    if (before.seal_or_state_ != 0 ||
        !PlanRoomConsumption(before.avatar_select_, charm->get_endurance(),
                             &energy)) return;
    Inven_Item after = before;
    after.avatar_select_ = energy;
    (void)inventory->update_item(static_cast<INVEN_TYPE>(1), slot, after);
    const Inven_Item* const committed = inventory->GetInvenRef(1, slot);
    if (!committed || std::memcmp(committed, &after, sizeof(after)) != 0 ||
        user->SaveInventoryOnly() != 1) {
      (void)Restore(inventory, slot, before);
      return;
    }
    // NOTI897 is a confirmed current-client tombstone. NOTI14 updates the
    // real equipment endurance, its usability gate and subsequent save blob.
    user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                             static_cast<ENUM_ITEMSPACE>(0), slot);
    return;
  }
}

}  // namespace charm_energy


Dispatcher_ChargingCharmEnergy::Dispatcher_ChargingCharmEnergy()
    : IDispatcher() {}


Dispatcher_ChargingCharmEnergy::~Dispatcher_ChargingCharmEnergy() {}


int Dispatcher_ChargingCharmEnergy::dispatch_template(CUser* user,
                                                       PacketBuf& packet) {
  ChargingRequest request = {};
  if (!ReadRequest(packet, request)) {
    SendFailure(user, 1);
    return 0;
  }
  if (!user || user->get_state() != 3 || !user->getCurCharacR() ||
      user->CheckInTrade() || user->get_charac_level() < 5 ||
      request.first_slot < oldsrv::config::kMainInventoryQuickSlotFirst ||
      request.first_slot > oldsrv::config::kMainInventoryLastSlot ||
      request.second_slot < oldsrv::config::kMainInventoryQuickSlotFirst ||
      request.second_slot > oldsrv::config::kMainInventoryLastSlot ||
      request.first_slot == request.second_slot) {
    SendFailure(user, 1);
    return 0;
  }
  CInventory* const inventory = user->getCurCharacInvenW();
  if (!inventory || user->CheckItemLock(1, request.first_slot) ||
      user->CheckItemLock(1, request.second_slot)) {
    SendFailure(user, 1);
    return 0;
  }
  int target_slot = request.first_slot;
  int source_slot = request.second_slot;
  Inven_Item target_before = inventory->GetInvenSlot(1, target_slot);
  Inven_Item source_before = inventory->GetInvenSlot(1, source_slot);
  // Each wire operand is only an inventory index. Resolve the roles from
  // trusted prototypes; opaque UI bytes and sender operand order grant nothing.
  if (!FindCharm(target_before) && FindCharm(source_before)) {
    std::swap(target_slot, source_slot);
    std::swap(target_before, source_before);
  }
  CEquipItem* const charm = FindCharm(target_before);
  CStackableItem* const source = FindChargingItem(source_before);
  if (!charm || !source || target_before.seal_or_state_ != 0 ||
      charm->getUsableLevel() > user->get_charac_level() ||
      source->getUsableLevel() > user->get_charac_level() ||
      source->verifyUsablePlace(user) != 1 ||
      source->verifyUsableServerType() != 1) {
    SendFailure(user, 1);
    return 0;
  }
  uint16_t energy = 0;
  if (!charm_energy::PlanRecharge(target_before.avatar_select_,
                                 charm->get_endurance(),
                                 source->action_values()[0],
                                 source->action_values()[1], &energy)) {
    SendFailure(user, 4);
    return 0;
  }
  Inven_Item target_after = target_before;
  target_after.avatar_select_ = energy;
  PacketGuard response;
  if (!BuildResponse(response, 0, target_slot, energy)) return 0;
  Inven_Item source_after;
  if (equipment::CommitEquipmentTransformWithMaterial(
          inventory, static_cast<uint16_t>(target_slot), target_before,
          target_after, static_cast<uint16_t>(source_slot), source_before,
          1, static_cast<eItemDelReason>(3), false, &source_after) !=
      equipment::EQUIPMENT_MATERIAL_MUTATION_COMMITTED) {
    SendFailure(user, 1);
    return 0;
  }
  if (user->SaveInventory() != 1) {
    const bool target_restored = Restore(inventory, target_slot, target_before);
    const bool source_restored = Restore(inventory, source_slot, source_before);
    if (target_restored && source_restored) SendFailure(user, 1);
    return 0;
  }
  user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                           static_cast<ENUM_ITEMSPACE>(0), source_slot);
  user->SendUpdateItemList(static_cast<CUser::eSendTarget>(1),
                           static_cast<ENUM_ITEMSPACE>(0), target_slot);
  user->Send(response);
  return 0;
}
