#include "common/config.h"
#include "old_game/economy/inventory/inventory.h"

#include "old_game/economy/equipment/item_option.h"
#include "old_game/economy/inventory/item_lock_runtime.h"
#include "old_game/economy/inventory/inventory_status_notification_protocol.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/title_book_runtime.h"
#include "infra/network/packet/packet_guard.h"

#include <vector>


// IDA_EA: 0x84FAC70
// IDA_NAME: _ZNK10CInventory12FindItemLockEhR14ENUM_ITEMSPACERi
// DEMANGLED: CInventory::FindItemLock(unsigned char,ENUM_ITEMSPACE &,int &)const
int CInventory::FindItemLock(unsigned char lock,
                             ENUM_ITEMSPACE& item_space,
                             int& slot) const {
    item_space = static_cast<ENUM_ITEMSPACE>(3);
    for (slot = 0;
         slot < oldsrv::config::kAddressableEquipmentSlotCount;
         ++slot) {
        const Inven_Item* const item = GetEquipmentSlotR(slot);
        if (!item) {
            return 0;
        }
        if (static_cast<unsigned char>(
                item->amplify_option_.GetLock()) == lock) {
            return 1;
        }
    }

    item_space = static_cast<ENUM_ITEMSPACE>(0);
    for (slot = 0;
         slot < oldsrv::config::kMainInventoryItemCount;
         ++slot) {
        if (static_cast<unsigned char>(
                stackable_items_[slot].amplify_option_.GetLock()) == lock) {
            return 1;
        }
    }

    item_space = static_cast<ENUM_ITEMSPACE>(7);
    for (slot = 0;
         slot < oldsrv::config::kCreatureInventoryEquipmentFirst;
         ++slot) {
        if (static_cast<unsigned char>(
                creature_items_[slot].amplify_option_.GetLock()) == lock) {
            return 1;
        }
    }

    item_space = static_cast<ENUM_ITEMSPACE>(1);
    const int avatar_open_slot_count = get_avatar_inventory_open_slot_count();
    for (slot = 0; slot < avatar_open_slot_count; ++slot) {
        if (static_cast<unsigned char>(
                avatar_items_[slot].amplify_option_.GetLock()) == lock) {
            return 1;
        }
    }
    return 0;
}

// IDA_EA: 0x850C836
// IDA_NAME: _ZNK6CCargo12FindItemLockEhR14ENUM_ITEMSPACERi
// DEMANGLED: CCargo::FindItemLock(unsigned char,ENUM_ITEMSPACE &,int &)const
int CCargo::FindItemLock(unsigned char lock,
                         ENUM_ITEMSPACE& item_space,
                         int& slot) const {
    item_space = static_cast<ENUM_ITEMSPACE>(2);
    for (slot = 0; slot <= 151; ++slot) {
        if (static_cast<unsigned char>(
                cargo_[slot].amplify_option_.GetLock()) == lock) {
            return 1;
        }
    }
    return 0;
}

// IDA_EA: 0x850BD50
// IDA_NAME: _ZNK6CCargo16SendItemLockListEv
// DEMANGLED: CCargo::SendItemLockList(void)const
void CCargo::SendItemLockList() const {
    if (!owner_) {
        return;
    }

    std::vector<inventory_status_notification::ItemLockEntry> entries;
    entries.reserve(152u);

    for (int slot = 0; slot <= 151; ++slot) {
        const unsigned char lock = static_cast<unsigned char>(
            cargo_[slot].amplify_option_.GetLock());
        if (!lock) {
            continue;
        }

        item_lock::CItemLock* const lock_data =
            reinterpret_cast<item_lock::CItemLock*>(
                owner_->GetCharacExpandDataR(
                    static_cast<ENUM_CHARAC_EXPAND_TYPE>(2)));
        unsigned char lock_type = 0;
        int remaining_seconds = 0;
        if (lock_data && lock_data->GetItemLockNotificationEntry(
                             lock, lock_type, remaining_seconds)) {
            inventory_status_notification::ItemLockEntry entry;
            entry.item_space = 2u;
            entry.item_slot = static_cast<uint16_t>(slot);
            entry.lock_state = lock_type;
            entry.remaining_seconds = remaining_seconds;
            entries.push_back(entry);
        }
    }

    PacketGuard packet;
    PacketBuf* const packet_buf = packet.get();
    if (packet_buf &&
        inventory_status_notification::BuildItemLockListNotification(
            *packet_buf,
            entries.empty() ? 0 : &entries[0],
            entries.size())) {
        owner_->Send(packet);
    }
}

// IDA_EA: 0x8641124
// IDA_NAME: _ZNK10CTitleBook12findItemLockEhR14ENUM_ITEMSPACERi
// DEMANGLED: CTitleBook::findItemLock(unsigned char,ENUM_ITEMSPACE &,int &)const
int CTitleBook::findItemLock(unsigned char lock,
                             ENUM_ITEMSPACE& item_space,
                             int& slot) const {
    const int logical_max[5] = {70, 160, 50, 100, 40};
    for (int category = 0; category < 5; ++category) {
        for (int index = 0; index < logical_max[category]; ++index) {
            int physical_category = category;
            int physical_slot = index;
            // Keep this lookup identical to CTitleBook's logical mapping:
            // CN12 adds specific[140..159] in unused despair[100..119],
            // without relocating the persisted PvP tail in specific bank.
            if (category == 1 && index >= 140) {
                physical_category = 2;
                physical_slot = 100 + (index - 140);
            } else if (category == 2) {
                physical_category = 1;
                physical_slot = 140 + index;
            } else if (category >= 3) {
                physical_category = category - 1;
            }
            if (static_cast<unsigned char>(
                    category_slots_[physical_category][physical_slot]
                        .amplify_option_.GetLock()) ==
                lock) {
                item_space = static_cast<ENUM_ITEMSPACE>(category + 19);
                slot = index;
                return 1;
            }
        }
    }
    return 0;
}
