#include "old_game/player/core/cuser.h"

#include "common/config.h"
#include <stdint.h>
#include <cstring>

#include "infra/log/format/trace.h"
#include "old_game/economy/inventory/avatar_inventory_expansion.h"
#include "old_game/player/core/character_tag_data.h"

namespace {

int GetItemIdByAddInfo(const Inven_Item* items,
                       int item_count,
                       uint32_t add_info) {
    for (int index = 0; index < item_count; ++index) {
        const Inven_Item& item = items[index];
        if (static_cast<uint32_t>(item.add_info_) == add_info && add_info) {
            return item.item_id_;
        }
    }
    return 0;
}

}  // namespace

// IDA_EA: 0x8690226
// IDA_NAME: _ZN5CUser17setTagCharacInvenEP21TAG_CHARAC_INVEN_DATA
// DEMANGLED: CUser::setTagCharacInven(TAG_CHARAC_INVEN_DATA *)
int CUser::setTagCharacInven(TAG_CHARAC_INVEN_DATA* data) {
    if (!data || !getTagCharacR()) {
        return 0;
    }

    CInventory* const inventory = getTagCharacInvenW();
    CCargo* const cargo = getTagCharacCargoW();
    if (!inventory || !cargo) {
        return 0;
    }

    const int expansion_slot_count = static_cast<int>(
        data->avatar_inventory_expansion_slot_count);
    const int open_slot_count =
        avatar_inventory_expansion::GetAccessibleSlotCount(
            expansion_slot_count);
    if (open_slot_count <= 0 ||
        data->avatar_count < 0 ||
        data->avatar_count > oldsrv::config::kAvatarDetailItemCount ||
        inventory->get_avatar_inventory_expansion_slot_count() < 0) {
        return 0;
    }
    for (int slot = open_slot_count;
         slot < oldsrv::config::kAvatarInventoryItemCount;
         ++slot) {
        if (data->avatar_equipment[slot].item_id_ != 0) {
            cMyTrace trace("int CUser::setTagCharacInven(TAG_CHARAC_INVEN_DATA*)",
                           0,
                           5);
            trace("reject locked TAG avatar slot=%d item_id=%d open=%d physical=%d",
                  slot,
                  data->avatar_equipment[slot].item_id_,
                  open_slot_count,
                  oldsrv::config::kAvatarInventoryItemCount);
            return 0;
        }
    }

    // Publish the raw 210-record table first.  Only after every input gate and
    // the physical copy succeed may the formal expansion scalar become
    // visible to the TAG inventory.
    if (!inventory->SetInvenData(2,
                                 data->avatar_equipment,
                                 sizeof(data->avatar_equipment)) ||
        !inventory->set_avatar_inventory_expansion_slot_count(
            expansion_slot_count)) {
        return 0;
    }
    Inven_Item equipment[oldsrv::config::kEquipmentTransferItemCount] = {};
    std::memcpy(equipment,
                data->avatar_inventory,
                sizeof(data->avatar_inventory));
    inventory->SetInvenData(0, equipment, sizeof(equipment));

    unsigned long clear_avatar[
        oldsrv::config::kPersistedClearAvatarCount] = {};
    std::memcpy(clear_avatar,
                data->clear_avatar,
                sizeof(data->clear_avatar));
    inventory->SetClearAvatar(clear_avatar);

    const uint32_t changed_count = static_cast<uint32_t>(data->avatar_count);
    {
        for (uint32_t changed = 0; changed < changed_count; ++changed) {
            const AvatarDetailInfo& detail = data->avatar_detail[changed];
            const uint32_t changed_add_info = detail.clear_avatar_id;
            if (!changed_add_info) {
                continue;
            }

            const int item_id = GetItemIdByAddInfo(
                data->avatar_equipment,
                oldsrv::config::kAvatarInventoryItemCount,
                changed_add_info);
            const uint32_t source_add_info = detail.ui_id;
            for (int slot = 0;
                 slot < oldsrv::config::kPersistedClearAvatarCount;
                 ++slot) {
                if (static_cast<uint32_t>(
                        data->avatar_inventory[slot].add_info_) ==
                    source_add_info) {
                    inventory->SetClearAvatar(slot, item_id);
                }
            }
        }
    }

    const int cargo_capacity = static_cast<int>(data->cargo_capacity);
    cargo->SetCapacity(cargo_capacity ? cargo_capacity : 8);
    return 1;
}
