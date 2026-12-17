#include "old_game/economy/inventory/inventory.h"

#include "common/config.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/economy/inventory/inventory_public_abi.h"
#include "old_game/economy/equipment/item_option.h"
#include "old_data/PVF/equipment/item_upgrade.h"
#include "old_game/economy/trade/item_trade_notification_protocol.h"
#include "old_game/economy/inventory/integrated_pvp_item_attr.h"
#include "old_game/progression/career/monster_card_upgrade_state.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/packet_guard.h"

#include <stdint.h>

// IDA_EA: 0x850BEE2
// IDA_NAME: _ZNK6CCargo12MakeItemListEP11PacketGuard
// DEMANGLED: CCargo::MakeItemList(PacketGuard *)const
int CCargo::MakeItemList(PacketGuard* packet) const {
    if (!packet || !packet->get() || !cargo_) {
        return 0;
    }

    const int capacity = GetCapacity();
    if (capacity < 0 ||
        capacity > oldsrv::config::kCargoInventoryItemCount) {
        return 0;
    }

    // A non-empty locked suffix is a persistent-data inconsistency, not an
    // item that may be exposed by walking the complete physical array.
    for (int slot = capacity;
         slot < oldsrv::config::kCargoInventoryItemCount;
         ++slot) {
        if (cargo_[slot].item_id_) {
            return 0;
        }
    }

    int emitted_count = 0;
    for (int slot = 0; slot < capacity; ++slot) {
        if (cargo_[slot].item_id_) {
            ++emitted_count;
        }
    }
    if (GetItemCount() != emitted_count) {
        return 0;
    }

    PacketGuard candidate;
    if (!candidate.get() ||
        candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             ENUM_NOTIPACKET_ITEM_LIST) != 1 ||
        candidate.put_byte(2) != 1 ||
        candidate.put_short(capacity) != 1 ||
        candidate.put_short(emitted_count) != 1) {
        return 0;
    }
    for (int slot = 0; slot < capacity; ++slot) {
        const Inven_Item& item = cargo_[slot];
        if (!item.item_id_) {
            continue;
        }
        if (!MakeItemPacket(&candidate, slot)) {
            return 0;
        }
    }
    if (candidate.finalize(true) == 0 || !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return 0;
    }
    return item_trade_notification::CommitFinalizedItemNotification(
               *packet->get(), *candidate.get())
               ? 1
               : 0;
}

// IDA_EA: 0x850C160
// IDA_NAME: _ZNK6CCargo14MakeItemPacketEP11PacketGuardi
// DEMANGLED: CCargo::MakeItemPacket(PacketGuard *,int)const


int CCargo::MakeItemPacket(PacketGuard* destination, int slot) const {
  PacketGuard record;
  PacketGuard* const packet = &record;
  if (!destination || !destination->get() || !packet->get() || !cargo_ || slot < 0 ||
      slot >= oldsrv::config::kCargoInventoryItemCount) {
    return 0;
  }
  const auto commit_record = [destination, packet]() -> int {
    return item_trade_notification::CommitItemNotificationRecord(*destination->get(),
                                                                 *packet->get())
               ? 1
               : 0;
  };

  const Inven_Item& item = cargo_[slot];
  const Inven_Item& projected_item = item.item_id_ ? item : g_emptySlot;
  item_trade_notification::ItemNotificationTail tail = {};
  if (!item_trade_notification::ProjectItemNotificationTail(projected_item, &tail) ||
      (item.item_id_ &&
       !item_trade_notification::PreflightItemNotificationThirdChronicle(owner_, item))) {
    return 0;
  }

  packet->put_short(slot);
  if (item.item_id_) {
    packet->put_int(item.item_id_);
    packet->put_int(item.add_info_);
    packet->put_byte(GetIntegratedPvPItemAttr(item));
    packet->put_short(item.avatar_select_);
    packet->put_byte(item.seal_or_state_);
    if (G_GameWorld()->IsEnchantRevisionChannel()) {
      packet->put_int(0);
    } else {
      packet->put_int(item.item_category_ == 1 ? item.GetEnchantCardId() : item.extend_info_);
    }
    // NOTI13 uses the same scalar record grammar for cargo and bag:
    // enchant grade:u8, amplification type:u8, amplification value:u16.
    // The old type/lock pair erased the presentation after sorting.
    packet->put_byte(item.item_category_ == 1 ? item.GetEnchantCardUpgradeCount()
                                              : monster_card_upgrade_state::WireGrade(item));
    packet->put_byte(item.amplify_option_.getAbilityType());
    packet->put_short(item.amplify_option_.getAbilityValue());
    if (!item_trade_notification::AppendItemNotificationThirdChronicle(*packet, owner_, item) ||
        !item_trade_notification::AppendItemNotificationTail(*packet->get(), tail)) {
      return 0;
    }
    return commit_record();
  }

  packet->put_int(-1);
  packet->put_int(0);
  packet->put_byte(0);
  packet->put_short(0);
  packet->put_byte(0);
  packet->put_int(0);
  packet->put_byte(0);
  packet->put_byte(0);
  packet->put_short(0);
  packet->put_byte(0);
  if (!item_trade_notification::AppendItemNotificationTail(*packet->get(), tail)) {
    return 0;
  }
  return commit_record();
}
