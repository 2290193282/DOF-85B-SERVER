#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/account_cargo_extra_slots.h"

#include "common/manager/data_manager.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/economy/inventory/inventory_public_abi.h"
#include "old_game/economy/equipment/item_option.h"
#include "old_game/economy/inventory/integrated_pvp_item_attr.h"
#include "old_data/PVF/equipment/item_upgrade.h"
#include "old_data/Login/account_cargo/account_cargo_upgrade_policy.h"
#include "old_game/economy/trade/item_trade_notification_protocol.h"
#include "old_game/progression/career/monster_card_upgrade_state.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/packet_guard.h"

#include <stdint.h>

// IDA_EA: 0x828A88A
// IDA_NAME: _ZN13CAccountCargo12SendItemListEv
// DEMANGLED: CAccountCargo::SendItemList(void)
int CAccountCargo::SendItemList() {
    // Cash-tier CMD64 is terminal on the target client; it never follows the
    // purchase with CMD306.  If an earlier server left a legitimate tier
    // token in the owner's inventory, opening the account vault resumes the
    // same silent durable receipt/CAS path before returning the current list.
    (void)account_cargo_upgrade::BeginOwnedCashTokenRecovery(user_);
    PacketGuard packet;
    const unsigned int physical_capacity=account_cargo_extra::kTotalSlots;
    if (!packet.get() || !user_ || capacity_ > physical_capacity) {
        return 0;
    }
    packet.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                      ENUM_NOTIPACKET_ITEM_LIST);
    packet.put_byte(12);
    packet.put_short(static_cast<int>(capacity_));
    packet.put_int(static_cast<int>(money_));
    packet.put_short(GetItemCount());
    for (unsigned int slot = 0; slot < capacity_; ++slot) {
        const Inven_Item& item = *account_cargo_extra::SlotConst(this,items_,slot);
        if (!item.item_id_) continue;
        if (!MakeItemPacket(&packet, static_cast<int>(slot))) {
            return 0;
        }
    }
    if (packet.finalize(true) == 0 || !packet.is_finallized() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return 0;
    }
    return user_->Send(packet);
}

// IDA_EA: 0x828AB1C
// IDA_NAME: _ZNK13CAccountCargo14MakeItemPacketEP11PacketGuardi
// DEMANGLED: CAccountCargo::MakeItemPacket(PacketGuard *,int)const


int CAccountCargo::MakeItemPacket(PacketGuard* destination, int slot) const {
  PacketGuard record;
  PacketGuard* const packet = &record;
  const unsigned int physical_capacity = account_cargo_extra::kTotalSlots;
  if (!destination || !destination->get() || !packet->get() || slot < 0 ||
      static_cast<unsigned int>(slot) >= capacity_ ||
      static_cast<unsigned int>(slot) >= physical_capacity || capacity_ > physical_capacity) {
    return 0;
  }
  const auto commit_record = [destination, packet]() -> int {
    return item_trade_notification::CommitItemNotificationRecord(*destination->get(),
                                                                 *packet->get())
               ? 1
               : 0;
  };

  const Inven_Item& item = *account_cargo_extra::SlotConst(this, items_, slot);
  const Inven_Item& projected_item = item.item_id_ ? item : g_emptySlot;
  item_trade_notification::ItemNotificationTail tail = {};
  if (!item_trade_notification::ProjectItemNotificationTail(projected_item, &tail) ||
      (item.item_id_ &&
       !item_trade_notification::PreflightItemNotificationThirdChronicle(user_, item))) {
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
    // Cargo and bag share the native NOTI13/14 scalar grammar.
    // Amplification lock is not a notification field in this client.
    packet->put_byte(item.item_category_ == 1 ? item.GetEnchantCardUpgradeCount()
                                              : monster_card_upgrade_state::WireGrade(item));
    packet->put_byte(item.amplify_option_.getAbilityType());
    packet->put_short(item.amplify_option_.getAbilityValue());
    // Keep incremental item updates byte-identical to the world-entry
    // record: CItemUpgrade owns the third Chronicle list.
    if (!item_trade_notification::AppendItemNotificationThirdChronicle(*packet, user_, item) ||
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
