#include "old_game/economy/trade/private_store_notification_projection.h"

#include "common/manager/data_manager.h"
#include "common/manager/global_lifecycle.h"
#include "old_data/db/core/db_runtime_payloads.h"
#include "old_game/economy/equipment/equipment_emblem_state.h"
#include "old_game/economy/equipment/item_growth_state.h"
#include "old_game/world/region/game_world.h"

namespace private_store {

namespace {

uint32_t PackRandomOptionValue(const RandomOptionField& field) {
    return static_cast<uint32_t>(field.option_index_) |
           (static_cast<uint32_t>(field.first_value_) << 8) |
           (static_cast<uint32_t>(field.second_value_) << 16);
}

bool ProjectCompactValues(
    const Inven_Item& item,
    PrivateStoreItemNotificationRecord* destination) {
    destination->random_option_count = 0u;
    destination->random_option_values[0] = 0;
    destination->random_option_values[1] = 0;
    if (equipment_emblem_state::UsesEquipmentEmblemCompactWire(item)) {
        return equipment_emblem_state::ProjectCompactWireValues(
            item,
            &destination->random_option_count,
            destination->random_option_values);
    }

    const RandomOption& source =
        item.chronicle_random_option_.random_option();
    for (int slot = 0; slot < 3; ++slot) {
        const RandomOptionField* field = &source.option_fields_[slot];
        if (source.changed_option_.option_index_ != 0u &&
            (source.changed_option_seed_.seed_ & 3u) ==
                static_cast<uint8_t>(slot)) {
            field = &source.changed_option_;
        }
        if (field->option_index_ == 0u) continue;
        if (destination->random_option_count >=
            kPrivateStoreNotificationMaximumRandomOptions) {
            return false;
        }
        destination->random_option_values[
            destination->random_option_count++] =
                static_cast<int32_t>(PackRandomOptionValue(*field));
    }
    return true;
}

void ProjectRawRandomOption(
    const RandomOption& source,
    item_trade_notification::RawRandomOptionWire* output) {
    item_trade_notification::RawRandomOptionWire projected = {};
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
}

bool ProjectItem(const PrivateStoreItem& stored_item,
                 uint16_t store_item_slot,
                 bool suppress_upgrade_separate,
                 PrivateStoreItemNotificationRecord* output) {
    if (!output) {
        return false;
    }

    PrivateStoreItemNotificationRecord projected = {};
    const Inven_Item& item = stored_item.item;
    projected.store_item_slot = store_item_slot;
    projected.item_price = stored_item.price;
    projected.item_id = item.item_id_;
    projected.item_add_info = item.get_add_info();
    projected.item_attr = static_cast<uint8_t>(item.GetItemAttr());
    projected.avatar_select = item.avatar_select_;
    // NOTI85 is client-visible; the persisted owner keeps the encoded grade.
    projected.extend_info = item.item_category_ == 1u
        ? item.GetEnchantCardId() : item.extend_info_;
    projected.amplify_type = static_cast<uint8_t>(
        item.amplify_option_.getAbilityType());
    projected.amplify_lock = static_cast<uint8_t>(
        item.amplify_option_.GetLock());
    projected.amplify_value = static_cast<uint16_t>(
        item.amplify_option_.getAbilityValue());
    projected.chronicle_random_value = static_cast<int32_t>(
        item.chronicle_random_option_.value_);
    if (!ProjectCompactValues(item, &projected)) {
        return false;
    }
    projected.equipment_effect_id = item.GetEquipmentEffectId();
    ProjectRawRandomOption(
        item.chronicle_random_option_.random_option(),
        &projected.raw_random_option);
    projected.upgrade_separate = suppress_upgrade_separate
        ? 0u
        : static_cast<uint8_t>(
              item.upgrade_separate_.GetUpgradeSeparate());
    projected.trade_restriction = static_cast<uint8_t>(
        item.upgrade_separate_.IsTradeRestriction());
    projected.reserved0 = static_cast<uint8_t>(
        item.reserved_capacity_.value_0_ & 0xFFu);
    item_growth_state::State growth;
    if (!item_growth_state::ResolveForSerialization(
            item.item_id_, item.globally_unique_id_, &growth)) {
        return false;
    }
    projected.growth_progress = growth.progress;
    projected.growth_fatigue = growth.fatigue_state;
    projected.reserved4 = item.reserved_capacity_.value_2_;
    *output = projected;
    return true;
}

}  // namespace

bool ProjectPrivateStoreInfoNotification(
    const SIG_PRIVATE_STORE& store,
    PrivateStoreInfoNotification* output) {
    if (!output || !G_GameWorld() || !G_CDataManager()) {
        return false;
    }

    PrivateStoreInfoNotification projected = {};
    projected.store_open_flag = store.loaded;
    const bool suppress_upgrade_separate =
        G_GameWorld()->IsIntegratedPvPBaseChannel() &&
        !G_CDataManager()->GetUpgradeRevisionPvPChannel();

    for (int slot = 0; slot < kPrivateStoreNotificationMaximumItems; ++slot) {
        const PrivateStoreItem& stored_item = store.item[slot];
        if (stored_item.state != 3u) {
            continue;
        }
        if (projected.listed_item_count >=
            kPrivateStoreNotificationMaximumItems ||
            !ProjectItem(
                stored_item, static_cast<uint16_t>(slot),
                suppress_upgrade_separate,
                &projected.listed_items[projected.listed_item_count])) {
            return false;
        }
        ++projected.listed_item_count;
    }

    *output = projected;
    return true;
}

}  // namespace private_store
