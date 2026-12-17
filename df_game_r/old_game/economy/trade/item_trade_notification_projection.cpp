#include "old_game/economy/trade/item_trade_notification_protocol.h"

#include "common/config.h"
#include "common/manager/data_manager.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/economy/equipment/equipment_emblem_state.h"
#include "old_game/economy/equipment/item_growth_state.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/item_timeout_runtime.h"
#include "old_game/player/core/cuser.h"
#include "old_game/world/region/game_world.h"
#include "old_data/PVF/equipment/item_upgrade.h"
#include "infra/network/packet/packet_guard.h"

namespace item_trade_notification {
namespace {

uint32_t PackRandomOptionValue(const RandomOptionField& field) {
    // The clean client consumes an opaque little-endian i32 while the
    // official 0828 owner exposes exactly these three bytes.  Preserve those
    // bytes losslessly and keep the unowned high byte zero; do not invent a
    // DNF12-only business meaning.
    return static_cast<uint32_t>(field.option_index_) |
           (static_cast<uint32_t>(field.first_value_) << 8) |
           (static_cast<uint32_t>(field.second_value_) << 16);
}

bool ProjectLegacyRandomOptionValues(const RandomOption& options,
                                     ItemNotificationTail* tail) {
    tail->random_option_count = 0u;
    tail->random_option_values[0] = 0;
    tail->random_option_values[1] = 0;

    for (int slot = 0; slot < 3; ++slot) {
        const RandomOptionField* field = &options.option_fields_[slot];
        if (options.changed_option_.option_index_ != 0u &&
            (options.changed_option_seed_.seed_ & 3u) ==
                static_cast<uint8_t>(slot)) {
            field = &options.changed_option_;
        }
        if (field->option_index_ == 0u) {
            continue;
        }
        if (tail->random_option_count >= kMaximumRandomOptionValues) {
            // The client caller owns only two i32 slots.  Reject an
            // unrepresentable third source value instead of silently choosing
            // which business option to discard.
            return false;
        }
        tail->random_option_values[tail->random_option_count] =
            static_cast<int32_t>(PackRandomOptionValue(*field));
        ++tail->random_option_count;
    }
    return true;
}

bool ProjectRawRandomOption(const RandomOption& source,
                            RawRandomOptionWire* output) {
    if (!output) return false;
    RawRandomOptionWire projected = {};
    projected.changed_slot = 0xffu;
    for (int slot = 0; slot < 3; ++slot) {
        const RandomOptionField& field = source.option_fields_[slot];
        if (field.option_index_ == 0u) continue;
        const uint8_t index = projected.option_count++;
        projected.option_index[index] = field.option_index_;
        projected.first_value[index] = field.first_value_;
        projected.second_value[index] = field.second_value_;
    }
    projected.initial_seed = source.initial_seed_.seed_;
    if (source.changed_option_.option_index_ != 0u) {
        projected.changed_slot = source.changed_option_seed_.seed_ & 3u;
        projected.changed_seed = source.changed_option_seed_.seed_;
        projected.changed_option_index = source.changed_option_.option_index_;
        projected.changed_first_value = source.changed_option_.first_value_;
        projected.changed_second_value = source.changed_option_.second_value_;
    }
    *output = projected;
    return true;
}

}  // namespace

CreaturePeriodResolution ResolveItemNotificationCreaturePeriod(
    const CInventory* inventory,
    const Inven_Item& item,
    int current_tick,
    int32_t* creature_period) {
    if (!creature_period) {
        return CREATURE_PERIOD_REJECT;
    }
    *creature_period = 0;
    if (item.item_id_ <= 0) {
        return CREATURE_PERIOD_ABSENT;
    }
    // Stackable type ids and equipment type ids are separate vocabularies.
    // For example stackable [booster] is 16, which collides numerically with
    // equipment shoes; type 24 has the same collision with creature gear.
    // Only category-5 creature equipment may select the optional period tail.
    if (item.item_category_ != 5u) {
        return CREATURE_PERIOD_ABSENT;
    }

    CDataManager* const data_manager = G_CDataManager();
    if (!data_manager) {
        return CREATURE_PERIOD_REJECT;
    }
    CItem* const item_script = data_manager->find_item(
        static_cast<unsigned int>(item.item_id_));
    if (!item_script || !item_script->vtable_ ||
        !item_script->vtable_->get_item_type) {
        return CREATURE_PERIOD_REJECT;
    }
    // The official server importer stores [creature] as semantic equipment
    // semantic type 24.  The clean DNF12 client compares the same recovered
    // prototype field against 0x18; creature_type_domain_mapping.json pins
    // the direct mapping so SupportWeapon(23) cannot be mistaken for a pet.
    if (item_script->vtable_->get_item_type(item_script) !=
        oldsrv::config::kEquipmentTypeCreature) {
        return CREATURE_PERIOD_ABSENT;
    }

    if (!inventory) {
        return CREATURE_PERIOD_REJECT;
    }
    const user_creature::CCreatureMgr* const creature_manager =
        inventory->GetCreatureMgrR();
    if (!creature_manager) {
        return CREATURE_PERIOD_REJECT;
    }
    const int resolved_period = creature_manager->GetRemainDate(
        item.get_add_info(), current_tick);
    if (resolved_period < 0) {
        return CREATURE_PERIOD_REJECT;
    }
    *creature_period = resolved_period;
    return CREATURE_PERIOD_PRESENT;
}

bool PreflightItemNotificationThirdChronicle(const CUser* user,
                                             const Inven_Item& item) {
    if (!user) {
        return false;
    }
    CDataManager* const data_manager = G_CDataManager();
    if (!data_manager || !data_manager->get_item_upgrade()) {
        return false;
    }

    const uint8_t first_flags =
        item.chronicle_random_option_.enchanted_skill_options_[0].flags_;
    if ((first_flags & 1u) == 0u) {
        return true;
    }
    CItem* const prototype = data_manager->find_item(
        static_cast<unsigned int>(item.item_id_));
    return prototype && prototype->vtable_ &&
           prototype->vtable_->get_item_type;
}

bool AppendItemNotificationThirdChronicle(PacketGuard& packet,
                                          CUser* user,
                                          const Inven_Item& item) {
    if (!packet.get() ||
        !PreflightItemNotificationThirdChronicle(user, item)) {
        return false;
    }
    CDataManager* const data_manager = G_CDataManager();
    WongWork::CItemUpgrade* const item_upgrade =
        data_manager->get_item_upgrade();
    const int before = packet.get_index();
    item_upgrade->make3rdChroniclePacket(user, item, &packet);
    return packet.get_index() > before &&
           packet.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool ProjectItemNotificationTail(const Inven_Item& item,
                                 ItemNotificationTail* tail) {
    if (!tail) {
        return false;
    }
    GameWorld* const world = G_GameWorld();
    CDataManager* const data_manager = G_CDataManager();
    if (!world || !data_manager) {
        return false;
    }

    if (!ProjectEquipmentExpirationTimeForWire(
            item, &tail->chronicle_random_value)) return false;
    const CItem* const item_prototype =
        item.item_id_ > 0 ? data_manager->find_item(item.item_id_) : 0;
    const bool client_has_equipment_emblem_socket_vector =
        item_prototype && item_prototype->vtable_ &&
        item_prototype->vtable_->get_item_type &&
        equipment_emblem_state::SocketCountForEquipmentType(
            item_prototype->vtable_->get_item_type(item_prototype)) != 0u;
    const bool uses_equipment_emblem_compact_domain =
        item.item_category_ == 1u &&
        (equipment_emblem_state::UsesEquipmentEmblemCompactWire(item) ||
         client_has_equipment_emblem_socket_vector);
    if (uses_equipment_emblem_compact_domain) {
        // ABACA consumes this early u8+i32[] block as CEquipItem's equipment
        // socket vector for every equipment type present in the CN socket
        // table, independently of the server's rarity/opening policy.  An
        // unmarked item in that client domain therefore projects count=0 via
        // ProjectCompactWireValues; a marker-owned item projects -1/real
        // emblem ids.  The independent raw RandomOption block below remains
        // authoritative for every magic-seal property.
        if (!equipment_emblem_state::ProjectCompactWireValues(
                item, &tail->random_option_count,
                tail->random_option_values)) {
            return false;
        }
    } else {
        if (!ProjectLegacyRandomOptionValues(
                item.chronicle_random_option_.random_option(), tail)) {
            return false;
        }
    }

    // The target consumes the equipment effect and then the original raw
    // RandomOption block after its packed i32 value list.  Both owners are
    // already persisted inside the canonical 0x3d-byte Inven_Item.
    tail->equipment_effect_id = item.GetEquipmentEffectId();
    if (!ProjectRawRandomOption(
            item.chronicle_random_option_.random_option(),
            &tail->raw_random_option)) {
        return false;
    }

    if (world->IsIntegratedPvPBaseChannel() &&
        !data_manager->GetUpgradeRevisionPvPChannel()) {
        tail->upgrade_separate = 0u;
    } else {
        tail->upgrade_separate = static_cast<uint8_t>(
            item.upgrade_separate_.GetUpgradeSeparate());
    }
    tail->trade_restriction = static_cast<uint8_t>(
        item.upgrade_separate_.IsTradeRestriction());
    tail->reserved0 = static_cast<uint8_t>(
        item.reserved_capacity_.value_0_ & 0xffu);

    item_growth_state::State growth;
    if (!item_growth_state::ResolveForSerialization(
            item.item_id_, item.globally_unique_id_, &growth)) {
        return false;
    }
    tail->growth_progress = growth.progress;
    tail->growth_fatigue = growth.fatigue_state;
    tail->reserved4 = item.reserved_capacity_.value_2_;
    return true;
}

bool AppendProjectedItemNotificationTail(PacketBuf& packet,
                                         const Inven_Item& item) {
    return AppendProjectedItemNotificationTail(
        packet, item, ITEM_NOTIFICATION_RAW_OPTION_FULL);
}

bool AppendProjectedItemNotificationTail(PacketBuf& packet,
                                         const Inven_Item& item,
                                         ItemNotificationRawOptionProfile profile) {
    ItemNotificationTail tail = {};
    return ProjectItemNotificationTail(item, &tail) &&
           AppendItemNotificationTail(packet, tail, profile);
}

bool AppendProjectedEmptyItemNotificationRecord(PacketBuf& packet,
                                                uint16_t item_slot,
                                                int32_t item_id,
                                                int32_t item_value,
                                                const Inven_Item& empty_item) {
    ItemNotificationTail tail = {};
    return ProjectItemNotificationTail(empty_item, &tail) &&
           AppendEmptyItemNotificationRecord(
               packet, item_slot, item_id, item_value, tail);
}

}  // namespace item_trade_notification
