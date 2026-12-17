#include "old_game/economy/equipment/avatar_equipment_value_types.h"
#include "common/config.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/dungeon/tower/tower_quickslot_runtime.h"
#include "old_game/player/core/cuser.h"

#include "common/manager/os_api.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/economy/inventory/inventory_public_abi.h"
#include "old_data/PVF/equipment/item_upgrade.h"
#include "old_game/economy/trade/item_trade_notification_protocol.h"
#include "infra/log/format/trace.h"
#include "infra/network/packet/packet_guard.h"

// IDA_EA: 0x84FD7B6
// IDA_NAME: _ZNK10CInventory12MakeItemListE10INVEN_TYPEPv
// DEMANGLED: CInventory::MakeItemList(INVEN_TYPE,void *)const


int CInventory::MakeItemList(INVEN_TYPE inventory_type, void* output) const {
  if (!parent_ || !output) {
    return 0;
  }
  if (inventory_type == static_cast<INVEN_TYPE>(1) && parent_->getCurCharacInvenR() == this) {
    // Native NOTI13 swaps its current tower six rows into a local bank
    // before loading the ordinary list. Only the copied normal view may
    // carry the saved ordinary six; never swap the live inventory to send.
    CInventory normal_view;
    InventoryMemory memory;
    if (!normal_view.SetInventoryMemory(&memory) || !normal_view.copy_transaction_state(*this)) {
      return 0;
    }
    if (!tower_quickslot::ProjectSavedQuickSlots(parent_,
                                                 this,
                                                 parent_->GetServerGroup(),
                                                 static_cast<uint32_t>(parent_->getCurCharacNo()),
                                                 normal_view.GetInvenStart(1),
                                                 oldsrv::config::kMainInventoryItemCount)) {
      return 0;
    }
    normal_view.set_parent(parent_);
    // Detached view differs from the actor's live inventory, so this
    // reuses the canonical serializer exactly once without recursion.
    return normal_view.MakeItemList(inventory_type, output);
  }

  if ((inventory_type == static_cast<INVEN_TYPE>(1) && !stackable_items_) ||
      (inventory_type == static_cast<INVEN_TYPE>(3) && !creature_items_) ||
      (inventory_type != static_cast<INVEN_TYPE>(1) &&
       inventory_type != static_cast<INVEN_TYPE>(2) &&
       inventory_type != static_cast<INVEN_TYPE>(3))) {
    return 0;
  }

  int avatar_open_slot_count = -1;
  int avatar_expansion_slot_count = -1;
  if (inventory_type == static_cast<INVEN_TYPE>(2)) {
    avatar_expansion_slot_count = get_avatar_inventory_expansion_slot_count();
    avatar_open_slot_count = get_avatar_inventory_open_slot_count();
    if (!avatar_items_ || avatar_expansion_slot_count < 0 || avatar_expansion_slot_count > 0xFFFF ||
        avatar_expansion_slot_count % oldsrv::config::kAvatarInventoryExpansionSlotStep != 0 ||
        avatar_open_slot_count < oldsrv::config::kAvatarInventoryBaseSlotCount ||
        avatar_open_slot_count > oldsrv::config::kAvatarInventoryItemCount) {
      return 0;
    }

    // Check the locked physical suffix before writing even the header.
    // Hidden records are an integrity failure, not records to omit from
    // the client projection and reveal after a later ticket purchase.
    for (int slot = avatar_open_slot_count; slot < oldsrv::config::kAvatarInventoryItemCount;
         ++slot) {
      // The inventory persistence/load contract defines an empty slot
      // by item_id_ == 0.  Deleted records may retain non-key metadata;
      // treating those bytes as a live hidden item would permanently
      // block the client projection even though the slot is empty.
      if (avatar_items_[slot].item_id_ != 0) {
        cMyTrace trace("int CInventory::MakeItemList(INVEN_TYPE, void*) const", 0, 5);
        trace("locked avatar slot is not empty slot=%d item_id=%d open=%d physical=%d",
              slot,
              avatar_items_[slot].item_id_,
              avatar_open_slot_count,
              oldsrv::config::kAvatarInventoryItemCount);
        return 0;
      }
    }
  }

  PacketGuard& packet = *static_cast<PacketGuard*>(output);
  if (packet.put_header(ENUM_PACKETCLASS_NOTIPACKET, ENUM_NOTIPACKET_ITEM_LIST) != 1) {
    return 0;
  }

  switch (inventory_type) {
  case static_cast<INVEN_TYPE>(2): {
    if (packet.put_byte(1) != 1 || packet.put_short(avatar_expansion_slot_count) != 1) {
      return 0;
    }
    int count_index = packet.get_index();
    int count = 0;
    if (packet.put_short(0) != 1) {
      return 0;
    }
    const Inven_Item* const table = avatar_items_;
    for (int slot = 0; slot < avatar_open_slot_count; ++slot) {
      const Inven_Item& item = table[slot];
      if (!item.item_id_)
        continue;
      if (!MakeItemPacket(inventory_type, slot, packet)) {
        return 0;
      }
      ++count;
    }
    if (packet.put_short(count_index, count) != 1) {
      return 0;
    }
    break;
  }

  case static_cast<INVEN_TYPE>(3): {
    // NOTI13 itemspace 7 owns a u16 record count.  The creature list is
    // sparse: only non-empty creature_items_ records are serialized, and
    // the count is incremented once for each emitted MakeItemPacket row.
    packet.put_byte(7);
    int count_index = packet.get_index();
    int count = 0;
    packet.put_short(0);
    for (int slot = 0; slot < oldsrv::config::kCreatureInventoryItemCount; ++slot) {
      if (!creature_items_[slot].item_id_)
        continue;
      if (!MakeItemPacket(inventory_type, slot, packet)) {
        return 0;
      }
      ++count;
    }
    packet.put_short(count_index, count);
    break;
  }

  case static_cast<INVEN_TYPE>(1): {
    packet.put_byte(0);
    packet.put_short(get_inventory_capacity());
    int count_index = packet.get_index();
    int count = 3;
    packet.put_short(6);
    packet.put_short(0);
    packet.put_int(0);
    packet.put_int(money_);
    packet.put_byte(0);
    packet.put_short(0);
    packet.put_byte(0);
    packet.put_int(0);
    packet.put_byte(0);
    packet.put_byte(0);
    packet.put_short(0);
    packet.put_byte(0);
    if (!item_trade_notification::AppendProjectedItemNotificationTail(*packet.get(), g_emptySlot) ||
        !MakeItemPacket(inventory_type, 1, packet) || !MakeItemPacket(inventory_type, 2, packet)) {
      return 0;
    }
    for (int slot = 3; slot <= oldsrv::config::kMainInventoryLastSlot; ++slot) {
      if (!stackable_items_[slot].item_id_)
        continue;
      if (!MakeItemPacket(inventory_type, slot, packet)) {
        return 0;
      }
      ++count;
    }
    packet.put_short(count_index, count);
    break;
  }

  default:
    return 0;
  }

  return packet.finalize(true) != 0 && packet.is_finallized() &&
                 packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE
             ? 1
             : 0;
}


