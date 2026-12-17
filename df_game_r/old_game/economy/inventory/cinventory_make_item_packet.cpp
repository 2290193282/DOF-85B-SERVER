#include "common/types/compiler_symbol.h"
#include "old_game/economy/equipment/avatar_equipment_value_types.h"
#include "old_game/economy/equipment/equipment_type_owner_policy.h"
#include "old_game/appearance/pet/creature.h"
#include "common/config.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/os_api.h"
#include "old_game/economy/inventory/inventory_public_abi.h"
#include "old_game/economy/equipment/item_option.h"
#include "old_game/economy/inventory/item.h"
#include "old_data/PVF/equipment/item_upgrade.h"
#include "common/manager/user.h"
#include "infra/log/format/trace.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/progression/career/monster_card_upgrade_state.h"
#include "old_game/economy/trade/item_trade_notification_protocol.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "infra/network/packet/packet_guard.h"

#include <cstdio>
#include <stdint.h>

namespace {

void LogMainInventoryItemRecord(int slot, const PacketGuard& packet) {
    if (!packet.get()) {
        return;
    }
    const int record_size =
        packet.get_index() - PacketBuf::PACKET_INDEX_BEGIN;
    if (record_size <= 0) {
        return;
    }

    const unsigned char* const bytes = reinterpret_cast<const unsigned char*>(
        packet.get()->get_buf_ptr(PacketBuf::PACKET_INDEX_BEGIN));
    if (!bytes) {
        return;
    }

    enum { kMaximumLoggedRecordBytes = 96 };
    const int logged_size =
        record_size < kMaximumLoggedRecordBytes
            ? record_size
            : kMaximumLoggedRecordBytes;
    char hexadecimal[kMaximumLoggedRecordBytes * 3 + 1] = {};
    int output_offset = 0;
    for (int index = 0; index < logged_size; ++index) {
        output_offset += std::snprintf(
            hexadecimal + output_offset,
            sizeof(hexadecimal) - static_cast<size_t>(output_offset),
            "%02X%s",
            bytes[index],
            index + 1 == logged_size ? "" : " ");
    }
    LogManager::logFormat(
        1,
        "cinventory_make_item_packet.cpp",
        "void LogMainInventoryItemRecord(int, const PacketGuard&)",
        0,
        "[WORLD_ENTRY][NOTI13_RECORD] slot=%d size=%d bytes=%s",
        slot,
        record_size,
        hexadecimal);
}

item_trade_notification::ItemNotificationRawOptionProfile
ResolveItemNotificationRawOptionProfile(const PacketGuard& destination) {
    PacketBuf* const raw = destination.get();
    if (!raw || raw->get_index() < PacketBuf::PACKET_HEADER_SIZE) {
        return item_trade_notification::ITEM_NOTIFICATION_RAW_OPTION_FULL;
    }
    const SC_Header* const header = reinterpret_cast<const SC_Header*>(
        raw->get_packet(0));
    if (header && header->cmd == ENUM_PACKETCLASS_CMDPACKET &&
        header->type == ENUM_CMDPACKET_USE_VENDING_MACHINE) {
        return item_trade_notification::ITEM_NOTIFICATION_RAW_OPTION_COMPACT;
    }
    return item_trade_notification::ITEM_NOTIFICATION_RAW_OPTION_FULL;
}

}  // namespace


extern int GetIntegratedPvPItemAttrAt(const Inven_Item& item,
                                      int inventory_type,
                                      int slot)
    __asm__(DNF_COMPILER_SYMBOL("_Z24GetIntegratedPvPItemAttrRK10Inven_Item10INVEN_TYPEi"));
// IDA_EA: 0x84FC6BC
// IDA_NAME: _ZNK10CInventory14MakeItemPacketE10INVEN_TYPEiR11PacketGuard
// DEMANGLED: CInventory::MakeItemPacket(INVEN_TYPE,int,PacketGuard &)const
// Active reconstructed-tree ABI:
// _ZNK10CInventory14MakeItemPacketE10INVEN_TYPEiR11PacketGuardE.
int CInventory::MakeItemPacket(INVEN_TYPE inventory_type,
                               int slot,
                               PacketGuard& destination) const {
    if (slot < 0) {
        return 0;
    }

    // Reject an invalid owner/slot pair before converting the signed slot or
    // touching any backing table.  The avatar open-slot boundary is kept in
    // its own branch so expansion state cannot widen main, equipment or
    // creature inventory access.
    if (inventory_type == static_cast<INVEN_TYPE>(0)) {
        if (!equipment_type_owner_policy::HasAddressableEquipmentSlot(slot)) {
            return 0;
        }
    } else if (inventory_type == static_cast<INVEN_TYPE>(1)) {
        if (slot >= oldsrv::config::kMainInventoryItemCount ||
            (slot > 2 && !stackable_items_)) {
            return 0;
        }
    } else if (inventory_type == static_cast<INVEN_TYPE>(2)) {
        const int open_slot_count = get_avatar_inventory_open_slot_count();
        if (!avatar_items_ ||
            open_slot_count < oldsrv::config::kAvatarInventoryBaseSlotCount ||
            open_slot_count > oldsrv::config::kAvatarInventoryItemCount ||
            slot >= open_slot_count) {
            return 0;
        }
    } else if (inventory_type == static_cast<INVEN_TYPE>(3)) {
        if (!creature_items_ ||
            slot >= oldsrv::config::kCreatureInventoryItemCount) {
            return 0;
        }
    } else {
        return 0;
    }

    const unsigned int item_slot = static_cast<unsigned int>(slot);

    // A record has target-client conditional fields near its tail.  Build it
    // off-packet and append only after every prototype lookup, projection and
    // write succeeds, so aggregate NOTI13/14 callers never retain a half row.
    PacketGuard packet;
    if (!destination.get() || !packet.get()) {
        return 0;
    }
    const item_trade_notification::ItemNotificationRawOptionProfile
        raw_option_profile =
            ResolveItemNotificationRawOptionProfile(destination);
    const auto commit_record =
        [&destination, &packet, inventory_type, slot]() -> int {
        if (inventory_type == static_cast<INVEN_TYPE>(1)) {
            LogMainInventoryItemRecord(slot, packet);
        }
        return item_trade_notification::CommitItemNotificationRecord(
                   *destination.get(), *packet.get())
                   ? 1
                   : 0;
    };

    if (inventory_type == 1) {
        const Inven_Item* const projected_item =
            slot > 2 ? &stackable_items_[item_slot] : &g_emptySlot;
        item_trade_notification::ItemNotificationTail tail = {};
        if (!item_trade_notification::ProjectItemNotificationTail(
                *projected_item, &tail) ||
            (projected_item->item_id_ != 0 &&
             !item_trade_notification::
                 PreflightItemNotificationThirdChronicle(
                     parent_, *projected_item))) {
            return 0;
        }
        packet.put_short(slot);
        if (slot != 0) {
            if (slot == 1) {
                packet.put_int(1);
                packet.put_int(coin_ + pay_coin_ + event_coin_);
                packet.put_byte(0);
                packet.put_short(0);
                packet.put_byte(0);
                packet.put_int(0);
                packet.put_byte(0);
                packet.put_byte(0);
                packet.put_short(0);
                packet.put_byte(0);
                if (!item_trade_notification::AppendItemNotificationTail(
                        *packet.get(), tail, raw_option_profile)) {
                    return 0;
                }
            } else if (slot == 2) {
                packet.put_int(2);
                packet.put_int(parent_->GetWinPoint());
                packet.put_byte(0);
                packet.put_short(0);
                packet.put_byte(0);
                packet.put_int(0);
                packet.put_byte(0);
                packet.put_byte(0);
                packet.put_short(0);
                packet.put_byte(0);
                if (!item_trade_notification::AppendItemNotificationTail(
                        *packet.get(), tail, raw_option_profile)) {
                    return 0;
                }
            } else {
                const Inven_Item* const item = &stackable_items_[item_slot];
                if (item->item_id_ != 0) {
                    packet.put_int(item->item_id_);
                    packet.put_int(item->add_info_);
                    packet.put_byte(
                        monster_card_upgrade_state::IsMonsterCard(item->item_id_)
                            ? monster_card_upgrade_state::WireItemAttr(*item)
                            : GetIntegratedPvPItemAttrAt(
                                  *item, inventory_type, slot));
                    packet.put_short(item->avatar_select_);
                    packet.put_byte(item->seal_or_state_);
                    if (G_GameWorld()->IsEnchantRevisionChannel()) {
                        packet.put_int(0);
                    } else {
                        packet.put_int(item->item_category_ == 1
                                           ? item->GetEnchantCardId()
                                           : item->extend_info_);
                    }
                    const stAmplifyOption_t* const amplify =
                        &item->amplify_option_;
                    // CN 2015 NOTI14 record order is:
                    // enchant_upgrade_count:u8, amplify_type:u8,
                    // amplify_value:u16.  The lock bit is not part of this
                    // notification (it belongs to later transaction
                    // payloads); emitting it here shifts the client item
                    // object and hides the card-derived attributes.
                    packet.put_byte(item->item_category_ == 1
                        ? item->GetEnchantCardUpgradeCount()
                        : monster_card_upgrade_state::WireGrade(*item));
                    packet.put_byte(amplify->getAbilityType());
                    packet.put_short(amplify->getAbilityValue());
                    if (!item_trade_notification::
                            AppendItemNotificationThirdChronicle(
                                packet, parent_, *item) ||
                        !item_trade_notification::AppendItemNotificationTail(
                            *packet.get(), tail, raw_option_profile)) {
                        return 0;
                    }
                } else {
                    packet.put_item_idx(static_cast<unsigned long>(-1));
                    packet.put_int(item->add_info_);
                    packet.put_byte(GetIntegratedPvPItemAttrAt(
                        *item, inventory_type, slot));
                    packet.put_short(item->avatar_select_);
                    packet.put_byte(item->seal_or_state_);
                    if (G_GameWorld()->IsEnchantRevisionChannel()) {
                        packet.put_int(0);
                    } else {
                        packet.put_int(item->extend_info_);
                    }
                    const stAmplifyOption_t* const amplify =
                        &item->amplify_option_;
                    packet.put_byte(0);
                    packet.put_byte(amplify->getAbilityType());
                    packet.put_short(amplify->getAbilityValue());
                    packet.put_byte(0);
                    if (!item_trade_notification::AppendItemNotificationTail(
                            *packet.get(), tail, raw_option_profile)) {
                        return 0;
                    }
                }
            }
        } else {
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
            if (!item_trade_notification::AppendItemNotificationTail(
                    *packet.get(), tail, raw_option_profile)) {
                return 0;
            }
        }
        return commit_record();
    }

    if (inventory_type == 2) {
        const Inven_Item* const item = &avatar_items_[item_slot];
        if (item->item_id_ == 0) {
            cMyTrace trace(
                "bool CInventory::MakeItemPacket(INVEN_TYPE, int, PacketGuard&) const",
                1952,
                5);
            trace("[%s][%d]",
                  "bool CInventory::MakeItemPacket(INVEN_TYPE, int, PacketGuard&) const");
            return 0;
        }

        const WongWork::CAvatarItemMgr* const avatar_manager =
            &avatar_item_manager_;
        const int avatar_period = avatar_manager->GetRemainDate(
            item->add_info_, OS_API::GetDateTimeTick());
        item_trade_notification::ItemNotificationTail tail = {};
        if (avatar_period < 0 ||
            !item_trade_notification::ProjectItemNotificationTail(
                *item, &tail) ||
            !item_trade_notification::
                PreflightItemNotificationThirdChronicle(parent_, *item)) {
            return 0;
        }

        packet.put_short(slot);
        packet.put_int(item->item_id_);
        packet.put_int(avatar_period);
        packet.put_byte(item->GetItemAttr());
        packet.put_short(item->avatar_select_);
        packet.put_byte(item->seal_or_state_);
        packet.put_int(item->extend_info_);
        packet.put_byte(0);
        packet.put_byte(0);
        packet.put_short(0);
        // The CN client consumes two length-prefixed avatar-owned blocks
        // before the Third-Chronicle list (HandleItemListNotification calls
        // sub_FC7540 and ReadLengthPrefixedItemExpansionByFormat for
        // item-space 1).  The first is the five-socket 0x1e-byte record and
        // the second is the 0x04-byte colour/expansion record.  Omitting
        // either prefix shifts the tail; the client then treats arbitrary
        // bytes as the random-option count and corrupts its two-slot array.
        static_assert(sizeof(stAvatarEmblemInfo_t) == 0x1eu,
                      "avatar socket payload must remain 30 bytes");
        static_assert(sizeof(stAvatarExpansionInfo_t) == 0x04u,
                      "avatar expansion payload must remain 4 bytes");
        const stAvatarEmblemInfo_t* const jewel =
            avatar_manager->getJewelSocketData(item->add_info_);
        stAvatarEmblemInfo_t empty_jewel;
        empty_jewel.init();
        const stAvatarExpansionInfo_t* const expansion =
            avatar_manager->GetExpansionInfo(item->add_info_);
        stAvatarExpansionInfo_t empty_expansion;
        empty_expansion.init();
        if (packet.put_int(static_cast<int>(sizeof(stAvatarEmblemInfo_t))) != 1 ||
            packet.put_binary(reinterpret_cast<const char*>(
                                  jewel ? jewel : &empty_jewel),
                              static_cast<int>(sizeof(stAvatarEmblemInfo_t))) != 1 ||
            packet.put_int(static_cast<int>(sizeof(stAvatarExpansionInfo_t))) != 1 ||
            packet.put_binary(reinterpret_cast<const char*>(
                                  expansion ? expansion : &empty_expansion),
                              static_cast<int>(sizeof(stAvatarExpansionInfo_t))) != 1) {
            return 0;
        }
        if (!item_trade_notification::AppendItemNotificationThirdChronicle(
                packet, parent_, *item) ||
            !item_trade_notification::AppendItemNotificationTail(
                *packet.get(), tail, raw_option_profile)) {
            return 0;
        }
        return commit_record();
    }

    if (inventory_type == 3) {
        const Inven_Item* const item = &creature_items_[item_slot];
        if (item->item_id_ == 0) {
            cMyTrace trace(
                "bool CInventory::MakeItemPacket(INVEN_TYPE, int, PacketGuard&) const",
                2049,
                5);
            trace("[%s][%d]",
                  "bool CInventory::MakeItemPacket(INVEN_TYPE, int, PacketGuard&) const");
            return 0;
        }

        int32_t creature_period = 0;
        const item_trade_notification::CreaturePeriodResolution
            period_resolution =
                item_trade_notification::ResolveItemNotificationCreaturePeriod(
                    this,
                    *item,
                    OS_API::GetDateTimeTick(),
                    &creature_period);
        item_trade_notification::ItemNotificationTail tail = {};
        if (period_resolution ==
                item_trade_notification::CREATURE_PERIOD_REJECT ||
            !item_trade_notification::ProjectItemNotificationTail(
                *item, &tail) ||
            !item_trade_notification::
                PreflightItemNotificationThirdChronicle(parent_, *item)) {
            return 0;
        }

        packet.put_short(slot);
        packet.put_int(item->item_id_);
        packet.put_int(item->add_info_);
        packet.put_byte(item->GetItemAttr());
        packet.put_short(item->avatar_select_);
        packet.put_byte(item->seal_or_state_);
        packet.put_int(item->extend_info_);
        packet.put_byte(0);
        packet.put_byte(0);
        packet.put_short(0);
        // NOTI13 itemspace 7 has a variable tail: the client consumes the
        // remain date only for a creature prototype. Resolve the CItem owner
        // instead of treating the persisted category as a wire discriminator.
        if (period_resolution ==
            item_trade_notification::CREATURE_PERIOD_PRESENT) {
            packet.put_int(creature_period);
        }
        if (!item_trade_notification::AppendItemNotificationThirdChronicle(
                packet, parent_, *item) ||
            !item_trade_notification::AppendItemNotificationTail(
                *packet.get(), tail, raw_option_profile)) {
            return 0;
        }
        return commit_record();
    }

    if (inventory_type != 0) {
        return 0;
    }

    const Inven_Item* const item = GetEquipmentSlotR(slot);
    if (!item) {
        return 0;
    }
    if (item->item_id_ == 0) {
        cMyTrace trace(
            "bool CInventory::MakeItemPacket(INVEN_TYPE, int, PacketGuard&) const",
            2180,
            5);
        trace("[%s][%d]",
              "bool CInventory::MakeItemPacket(INVEN_TYPE, int, PacketGuard&) const");
        return 0;
    }

    int32_t creature_period = 0;
    const item_trade_notification::CreaturePeriodResolution
        period_resolution =
            item_trade_notification::ResolveItemNotificationCreaturePeriod(
                this,
                *item,
                OS_API::GetDateTimeTick(),
                &creature_period);
    item_trade_notification::ItemNotificationTail tail = {};
    if (period_resolution ==
            item_trade_notification::CREATURE_PERIOD_REJECT ||
        !item_trade_notification::ProjectItemNotificationTail(*item, &tail) ||
        !item_trade_notification::PreflightItemNotificationThirdChronicle(
            parent_, *item)) {
        return 0;
    }

    packet.put_short(slot);
    packet.put_int(item->item_id_);
    packet.put_int(item->add_info_);
    if (G_GameWorld()->IsIntegratedPvPBaseChannel() &&
        !G_CDataManager()->GetUpgradeRevisionPvPChannel()) {
        unsigned char item_attr = 0;
        const unsigned int reseal_equipment_mask =
            oldsrv::config::kOrdinaryEquipmentTypeMask &
            ~(1u << oldsrv::config::kEquipmentTypeTitle);
        if (item_slot < static_cast<unsigned int>(
                            oldsrv::config::kEquipmentTypeVocabularyCount) &&
            ((1u << item_slot) & reseal_equipment_mask) != 0u) {
            item_attr = static_cast<unsigned char>(32 * item->GetReSealCount());
        } else {
            item_attr = static_cast<unsigned char>(item->GetItemAttr());
        }
        packet.put_byte(item_attr);
    } else {
        packet.put_byte(item->GetItemAttr());
    }
    packet.put_short(item->avatar_select_);
    packet.put_byte(item->seal_or_state_);
    if (G_GameWorld()->IsEnchantRevisionChannel()) {
        packet.put_int(0);
    } else {
        packet.put_int(item->item_category_ == 1
                           ? item->GetEnchantCardId()
                           : item->extend_info_);
    }
    const stAmplifyOption_t* const amplify = &item->amplify_option_;
    // Full equipment records use the same CN 2015 tail as NOTI14:
    // enchant_upgrade_count:u8, amplify_type:u8, amplify_value:u16.
    // `amplify_lock` is not serialized in this record.
    packet.put_byte(item->item_category_ == 1
                        ? item->GetEnchantCardUpgradeCount() : 0);
    packet.put_byte(amplify->getAbilityType());
    packet.put_short(amplify->getAbilityValue());
    if (period_resolution ==
        item_trade_notification::CREATURE_PERIOD_PRESENT) {
        packet.put_int(creature_period);
    }
    if (!item_trade_notification::AppendItemNotificationThirdChronicle(
            packet, parent_, *item) ||
        !item_trade_notification::AppendItemNotificationTail(
            *packet.get(), tail, raw_option_profile)) {
        return 0;
    }
    return commit_record();
}
