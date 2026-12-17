#include "old_game/economy/mail/mail_trade_runtime.h"
#include "old_game/economy/trade/private_store_display_transaction.h"
#include "common/config.h"

#include <climits>
#include <cstring>
#include <new>
#include <set>
#include <utility>
#include <vector>

#include "common/manager/global_lifecycle.h"
#include "old_game/economy/inventory/item.h"
#include "infra/log/format/trace.h"
#include "old_game/appearance/pet/creature.h"
#include "old_game/player/core/cuser.h"
#include "old_game/player/core/lottery_transaction_effect_journal.h"

namespace {

bool CopyPrivateStoreSourceItem(CUser* seller,
                                const private_store::PrivateStoreItem& entry,
                                Inven_Item* destination) {
    if (!seller || !destination) {
        return false;
    }

    const Inven_Item* source = 0;
    switch (entry.inventory_space) {
        case 0:
            source = seller->getCurCharacInvenR()->GetInvenRef(
                1, entry.inventory_slot);
            break;
        case 1:
            source = seller->getCurCharacInvenR()->GetInvenRef(
                2, entry.inventory_slot);
            break;
        case 2:
            if (seller->getCurCharacCargoR()) {
                source = seller->getCurCharacCargoR()->GetCargoRef(
                    entry.inventory_slot);
            }
            break;
        case 3:
            source = seller->getCurCharacInvenR()->GetInvenRef(
                0, entry.inventory_slot);
            break;
        default:
            return false;
    }
    if (!source || !source->getKey()) {
        return false;
    }
    std::memcpy(destination, source, sizeof(*destination));
    return true;
}

}  // namespace

namespace private_store {

struct PrivateStoreDisplayTransaction::Impl {
    struct CargoDeleteEffect {
        CargoDeleteEffect()
            : item(), deleted_count(0), remaining_count(0) {}
        Inven_Item item;
        int deleted_count;
        int remaining_count;
    };

    Impl(CPrivateStore* store_value, uint16_t doll_slot_value)
        : store(store_value),
          doll_slot(doll_slot_value),
          expected_inventory(),
          desired_inventory(),
          expected_memory(),
          desired_memory(),
          expected_store_items(),
          desired_store_items(),
          expected_cargo(),
          desired_cargo(),
          cargo_effects(),
          equipment_slots(),
          inventory_effects(),
          has_cargo(false),
          prepared(false),
          committed(false),
          published(false) {
        expected_inventory.SetInventoryMemory(&expected_memory);
        desired_inventory.SetInventoryMemory(&desired_memory);
        std::memset(expected_cargo, 0, sizeof(expected_cargo));
        std::memset(desired_cargo, 0, sizeof(desired_cargo));
    }

    bool PrepareEntry(int slot,
                      std::set<std::pair<uint8_t, uint16_t> >& sources,
                      long long& total_price) {
        PrivateStoreItem original;
        std::memcpy(&original,
                    &expected_store_items[slot],
                    sizeof(original));
        if (original.GetState() != 1) {
            return true;
        }

        const std::pair<uint8_t, uint16_t> source_key(
            original.inventory_space, original.inventory_slot);
        if (!sources.insert(source_key).second) {
            return false;
        }

        const int requested_count = original.item.get_add_info();
        Inven_Item source_item;
        if (!CopyPrivateStoreSourceItem(store->seller,
                                        original,
                                        &source_item)) {
            return false;
        }

        PrivateStoreItem prepared_item;
        std::memcpy(&prepared_item, &original, sizeof(prepared_item));
        std::memcpy(&prepared_item.item, &source_item, sizeof(source_item));
        if (!store->CheckValidItem(prepared_item, requested_count)) {
            return false;
        }
        prepared_item.state = 2;
        if (prepared_item.item.item_category_ == 8u) {
            if (store->seller->getCurCharacInvenR()
                    ->GetAvatarItemMgrR()
                    ->GetExpireDate(prepared_item.item.get_add_info())) {
                return false;
            }
        } else {
            prepared_item.item.set_add_info(requested_count);
        }

        CItem* const item =
            G_CDataManager()->find_item(prepared_item.item.getKey());
        if (!item || prepared_item.price <= 0) {
            return false;
        }
        const long long line_price = item->is_stackable()
            ? static_cast<long long>(prepared_item.price) * requested_count
            : static_cast<long long>(prepared_item.price);
        if (line_price <= 0 || line_price > INT_MAX ||
            total_price > INT_MAX - line_price) {
            return false;
        }
        total_price += line_price;

        switch (prepared_item.inventory_space) {
            case 0:
                if (!lottery_transaction::PreviewDeleteInventoryItem(
                        desired_inventory,
                        static_cast<INVEN_TYPE>(1),
                        prepared_item.inventory_slot,
                        prepared_item.item.get_add_info(),
                        static_cast<eItemDelReason>(11),
                        inventory_effects)) {
                    return false;
                }
                break;
            case 1:
                // AddItem rejects avatar items in this source tree.  A stale
                // DB/client entry must fail closed instead of partially
                // mutating the avatar manager's separate ownership table.
                return false;
            case 2: {
                if (!has_cargo ||
                    prepared_item.inventory_slot >=
                        oldsrv::config::kCargoInventoryItemCount) {
                    return false;
                }
                Inven_Item& cargo_item =
                    desired_cargo[prepared_item.inventory_slot];
                if (cargo_item.getKey() != prepared_item.item.getKey()) {
                    return false;
                }
                CargoDeleteEffect effect;
                std::memcpy(&effect.item, &cargo_item, sizeof(cargo_item));
                effect.deleted_count = cargo_item.isEquipableItemType()
                    ? 1
                    : prepared_item.item.get_add_info();
                if (cargo_item.isEquipableItemType() ||
                    cargo_item.get_add_info() == effect.deleted_count) {
                    cargo_item.reset();
                    effect.remaining_count = 0;
                } else {
                    const int remaining =
                        cargo_item.get_add_info() - effect.deleted_count;
                    if (remaining <= 0) {
                        return false;
                    }
                    cargo_item.set_add_info(remaining);
                    effect.remaining_count = remaining;
                }
                cargo_effects.push_back(effect);
                break;
            }
            case 3: {
                Inven_Item* const equipment = desired_inventory.GetInvenRef(
                    0, prepared_item.inventory_slot);
                if (!equipment ||
                    equipment->getKey() != prepared_item.item.getKey()) {
                    return false;
                }
                Inven_Item before;
                std::memcpy(&before, equipment, sizeof(before));
                equipment->reset();
                inventory_effects.RecordItemDelete(
                    0, 0, 1, before, static_cast<int>(eItemDelReason(11)));
                inventory_effects.RecordEventWeaponRemoved(
                    static_cast<unsigned int>(before.item_id_));
                equipment_slots.push_back(prepared_item.inventory_slot);
                break;
            }
            default:
                return false;
        }

        prepared_item.state = 3;
        std::memcpy(&desired_store_items[slot],
                    &prepared_item,
                    sizeof(prepared_item));
        return true;
    }

    CPrivateStore* store;
    uint16_t doll_slot;
    CInventory expected_inventory;
    CInventory desired_inventory;
    InventoryMemory expected_memory;
    InventoryMemory desired_memory;
    PrivateStoreItem expected_store_items[14];
    PrivateStoreItem desired_store_items[14];
    Inven_Item expected_cargo[oldsrv::config::kCargoInventoryItemCount];
    Inven_Item desired_cargo[oldsrv::config::kCargoInventoryItemCount];
    std::vector<CargoDeleteEffect> cargo_effects;
    std::vector<uint16_t> equipment_slots;
    lottery_transaction::InventoryEffectJournal inventory_effects;
    bool has_cargo;
    bool prepared;
    bool committed;
    bool published;
};

PrivateStoreDisplayTransaction::PrivateStoreDisplayTransaction(
    CPrivateStore* store,
    uint16_t doll_slot)
    : impl_(new (std::nothrow) Impl(store, doll_slot)) {}

PrivateStoreDisplayTransaction::~PrivateStoreDisplayTransaction() {
    if (impl_ && impl_->committed && !impl_->published) {
        Rollback();
    }
    delete impl_;
}

bool PrivateStoreDisplayTransaction::Prepare() {
    if (!impl_ || impl_->prepared || !impl_->store ||
        !impl_->store->seller || !impl_->store->manager ||
        impl_->store->state != 1 || impl_->store->items.size() < 14u) {
        return false;
    }

    CUser* const seller = impl_->store->seller;
    if (seller->get_state() <= 2 || !seller->getCurCharacR() ||
        !seller->getCurCharacInvenR() || !seller->getCurCharacInvenW() ||
        seller->isLocked4DataLoad()) {
        return false;
    }
    if (impl_->store->isDollCreated()) {
        if (impl_->doll_slot == 0xffffu ||
            impl_->store->CheckPrivateStoreDoll(impl_->doll_slot) != 0) {
            return false;
        }
    } else if (impl_->doll_slot != 0xffffu) {
        return false;
    }

    CInventory* const live_inventory = seller->getCurCharacInvenW();
    if (!impl_->expected_inventory.copy_transaction_state(*live_inventory) ||
        !impl_->desired_inventory.copy_transaction_state(*live_inventory)) {
        return false;
    }
    impl_->desired_inventory.set_parent(0);

    std::memcpy(impl_->expected_store_items,
                &impl_->store->items[0],
                sizeof(impl_->expected_store_items));
    std::memcpy(impl_->desired_store_items,
                impl_->expected_store_items,
                sizeof(impl_->desired_store_items));

    for (int slot = 0; slot < 14; ++slot) {
        if (impl_->expected_store_items[slot].GetState() == 1 &&
            impl_->expected_store_items[slot].inventory_space == 2) {
            impl_->has_cargo = true;
            break;
        }
    }
    if (impl_->has_cargo) {
        CCargo* const cargo = seller->getCurCharacCargoW();
        if (!cargo || !cargo->get_cargo(impl_->expected_cargo)) {
            return false;
        }
        std::memcpy(impl_->desired_cargo,
                    impl_->expected_cargo,
                    sizeof(impl_->desired_cargo));
    }

    std::set<std::pair<uint8_t, uint16_t> > sources;
    long long total_price = 0;
    int prepared_item_count = 0;
    for (int slot = 0; slot < 14; ++slot) {
        if (impl_->expected_store_items[slot].GetState() == 1) {
            ++prepared_item_count;
        }
        if (!impl_->PrepareEntry(slot, sources, total_price)) {
            return false;
        }
    }
    if (prepared_item_count == 0 || total_price <= 0 ||
        total_price > INT_MAX) {
        return false;
    }

    if (impl_->store->isDollCreated()) {
        const std::pair<uint8_t, uint16_t> doll_source(0, impl_->doll_slot);
        if (!sources.insert(doll_source).second) {
            return false;
        }
        const Inven_Item before = impl_->desired_inventory.GetInvenSlot(
            1, impl_->doll_slot);
        if (!before.getKey() ||
            impl_->desired_inventory.use_item(impl_->doll_slot, 1, 1) != 0) {
            return false;
        }
        const Inven_Item after = impl_->desired_inventory.GetInvenSlot(
            1, impl_->doll_slot);
        impl_->inventory_effects.RecordItemDelete(
            1,
            after.getKey() ? after.get_add_info() : 0,
            1,
            after.getKey() ? after : before,
            static_cast<int>(eItemDelReason(3)));
    }

    if (!impl_->inventory_effects.Prepare(*seller)) {
        return false;
    }
    impl_->prepared = true;
    return true;
}

bool PrivateStoreDisplayTransaction::CopyPreparedItems(
    PrivateStoreItem* destination,
    unsigned int item_count) const {
    if (!impl_ || !impl_->prepared || !destination || item_count != 14u) {
        return false;
    }
    std::memcpy(destination,
                impl_->desired_store_items,
                sizeof(impl_->desired_store_items));
    return true;
}

bool PrivateStoreDisplayTransaction::Commit() {
    if (!impl_ || !impl_->prepared || impl_->committed || !impl_->store ||
        !impl_->store->seller || impl_->store->items.size() < 14u ||
        std::memcmp(&impl_->store->items[0],
                    impl_->expected_store_items,
                    sizeof(impl_->expected_store_items)) != 0) {
        return false;
    }

    CUser* const seller = impl_->store->seller;
    CCargo* const cargo = seller->getCurCharacCargoW();
    if (impl_->has_cargo) {
        Inven_Item current_cargo[oldsrv::config::kCargoInventoryItemCount];
        if (!cargo || !cargo->get_cargo(current_cargo) ||
            std::memcmp(current_cargo,
                        impl_->expected_cargo,
                        sizeof(current_cargo)) != 0) {
            return false;
        }
    }

    CInventory* const inventory = seller->getCurCharacInvenW();
    if (!inventory ||
        !inventory->commit_transaction_state(impl_->expected_inventory,
                                             impl_->desired_inventory)) {
        return false;
    }
    if (impl_->has_cargo && !cargo->set_cargo(impl_->desired_cargo)) {
        (void)inventory->commit_transaction_state(impl_->desired_inventory,
                                                  impl_->expected_inventory);
        return false;
    }

    std::memcpy(&impl_->store->items[0],
                impl_->desired_store_items,
                sizeof(impl_->desired_store_items));
    impl_->committed = true;
    return true;
}

void PrivateStoreDisplayTransaction::Rollback() {
    if (!impl_ || !impl_->committed || !impl_->store ||
        !impl_->store->seller) {
        return;
    }
    std::memcpy(&impl_->store->items[0],
                impl_->expected_store_items,
                sizeof(impl_->expected_store_items));
    if (impl_->has_cargo) {
        (void)impl_->store->seller->getCurCharacCargoW()->set_cargo(
            impl_->expected_cargo);
    }
    (void)impl_->store->seller->getCurCharacInvenW()
        ->commit_transaction_state(impl_->desired_inventory,
                                   impl_->expected_inventory);
    impl_->committed = false;
}

void PrivateStoreDisplayTransaction::Publish() {
    if (!impl_ || !impl_->committed || impl_->published || !impl_->store ||
        !impl_->store->seller) {
        return;
    }
    CUser* const seller = impl_->store->seller;
    impl_->inventory_effects.Publish(*seller);
    for (std::vector<Impl::CargoDeleteEffect>::const_iterator effect =
             impl_->cargo_effects.begin();
         effect != impl_->cargo_effects.end();
         ++effect) {
        seller->history_log().ItemDelCargo(
            effect->item.getKey(),
            effect->deleted_count,
            effect->remaining_count,
            static_cast<eItemDelReason>(11));
    }
    for (std::vector<uint16_t>::const_iterator slot =
             impl_->equipment_slots.begin();
         slot != impl_->equipment_slots.end();
         ++slot) {
        seller->send_equip(*slot);
    }
    if (impl_->store->isDollCreated()) {
        seller->SendUpdateItem(static_cast<CUser::eSendTarget>(1),
                               static_cast<ENUM_ITEMSPACE>(0),
                               impl_->doll_slot);
    }
    impl_->published = true;
}

// IDA_EA: 0x85C9BB8
// IDA_NAME: _ZN13private_store13CPrivateStore14CheckValidItemE10INVEN_TYPEii
// DEMANGLED: private_store::CPrivateStore::CheckValidItem(INVEN_TYPE,int,int)
int CPrivateStore::CheckValidItem(INVEN_TYPE inventory_type,
                                  int inventory_slot,
                                  int item_count) {
    CInventory* const inventory = seller->getCurCharacInvenR();
    const int item_space = static_cast<int>(inventory_type);
    if (inventory->CheckValidSlot(item_space, inventory_slot) != 1) return 0;

    const Inven_Item item = inventory->GetInvenSlot(item_space, inventory_slot);
    if (!item.getKey()) return 0;

    if (item_space == 1) {
        if (!item.isEquipableItemType() && item.get_add_info() - item_count < 0) {
            return 0;
        }
    } else if (item_space == 2) {
        if (item.item_category_ != 8u) return 0;
        const int key = item.get_add_info();
        if (WongWork::CAvatarItemMgr::IsTempKey(key)) return 0;
        if (inventory->GetAvatarItemMgrR()->GetExpireDate(key)) return 0;
    }
    return 1;
}

// IDA_EA: 0x85C9CC2
// IDA_NAME: _ZN13private_store13CPrivateStore14CheckValidItemEii
// DEMANGLED: private_store::CPrivateStore::CheckValidItem(int,int)
int CPrivateStore::CheckValidItem(int cargo_slot, int item_count) {
    CCargo* const cargo = seller->getCurCharacCargoR();
    if (!cargo->IsOperatorable(cargo_slot)) return 0;

    const Inven_Item item = cargo->get_cargo_slot(cargo_slot);
    if (!item.getKey()) return 0;
    return item.isEquipableItemType() || item.get_add_info() - item_count >= 0;
}

// IDA_EA: 0x85C9D4E
// IDA_NAME: _ZN13private_store13CPrivateStore14CheckValidItemERNS_16PrivateStoreItemEi
// DEMANGLED: private_store::CPrivateStore::CheckValidItem(private_store::PrivateStoreItem &,int)
int CPrivateStore::CheckValidItem(PrivateStoreItem& store_item,
                                  int original_count) {
    CItem* const item = G_CDataManager()->find_item(store_item.item.getKey());
    if (!item) return 0;

    const int attach_type = item->GetAttachType();
    if (attach_type == 3) {
        if (store_item.item.GetItemAttr() != 1) return 0;
    } else if (attach_type != 0) {
        if (attach_type != 7 || !store_item.item.GetTradeLimitCount()) return 0;
    }

    if (IsCreatureItemType(store_item.item.item_category_)) return 0;
    if (item->vtable_->is_avatar_item(item)) return 0;
    if (item->is_stackable() && store_item.item.get_add_info() < original_count) {
        return 0;
    }

    switch (store_item.inventory_space) {
        case 0:
            return CheckValidItem(static_cast<INVEN_TYPE>(1),
                                  store_item.inventory_slot,
                                  store_item.item.get_add_info());
        case 1:
            return CheckValidItem(static_cast<INVEN_TYPE>(2),
                                  store_item.inventory_slot,
                                  store_item.item.get_add_info());
        case 2:
            return CheckValidItem(store_item.inventory_slot,
                                  store_item.item.get_add_info());
        case 3:
            return CheckValidItem(static_cast<INVEN_TYPE>(0),
                                  store_item.inventory_slot, 1);
        default:
            return 0;
    }
}

// IDA_EA: 0x85C9F22
// IDA_NAME: _ZN13private_store13CPrivateStore11GetItemInfoEP5CUserRNS_16PrivateStoreItemE
// DEMANGLED: private_store::CPrivateStore::GetItemInfo(CUser *,private_store::PrivateStoreItem &)
int CPrivateStore::GetItemInfo(CUser* user, PrivateStoreItem& store_item) {
    const int original_count = store_item.item.get_add_info();
    Inven_Item item;
    switch (store_item.inventory_space) {
        case 0:
            item = user->getCurCharacInvenR()->GetInvenSlot(
                1, store_item.inventory_slot);
            break;
        case 1:
            item = user->getCurCharacInvenR()->GetInvenSlot(
                2, store_item.inventory_slot);
            break;
        case 2:
            item = user->getCurCharacCargoR()->get_cargo_slot(
                store_item.inventory_slot);
            break;
        case 3:
            item = user->getCurCharacInvenR()->GetInvenSlot(
                0, store_item.inventory_slot);
            break;
        case 7:
            item = user->getCurCharacInvenR()->GetInvenSlot(
                3, store_item.inventory_slot);
            break;
        default:
            return 0;
    }
    store_item.item.setCopy(item);
    return store_item.item.getKey() && CheckValidItem(store_item, original_count);
}

// IDA_EA: 0x85C68B4
// IDA_NAME: _ZN13private_store13CPrivateStore10DeleteItemERNS_16PrivateStoreItemE
// DEMANGLED: private_store::CPrivateStore::DeleteItem(private_store::PrivateStoreItem &)
int CPrivateStore::DeleteItem(PrivateStoreItem& store_item) {
    cMyTrace trace("bool private_store::CPrivateStore::DeleteItem(private_store::PrivateStoreItem&)",
                   1239, 0);
    trace("PrivateStore del charac_name(%s)(%d), item_id(%d), add_info(%d), upgrade(%d), reseal_count(%d), sell_price(%d)",
          seller->getCurCharacName(), seller->getCurCharacNo(),
          store_item.item.getKey(), store_item.item.get_add_info(),
          store_item.item.GetUpgrade(), store_item.item.GetReSealCount(),
          store_item.price);

    switch (store_item.inventory_space) {
        case 0:
            if (seller->getCurCharacInvenW()->delete_item(
                    static_cast<INVEN_TYPE>(1), store_item.inventory_slot,
                    store_item.item.get_add_info(),
                    static_cast<eItemDelReason>(11), true) != 1) {
                error_handler.Do(17);
                return 0;
            }
            break;
        case 1:
            if (seller->getCurCharacInvenW()->delete_item(
                    static_cast<INVEN_TYPE>(2), store_item.inventory_slot, 1,
                    static_cast<eItemDelReason>(4), true) != 1) {
                error_handler.Do(17);
                return 0;
            }
            seller->getCurCharacInvenR()->SendAvatarEvent(
                54, store_item.item.get_add_info(), 3,
                static_cast<int>(store_item.inventory_slot) +
                    oldsrv::config::kAvatarInventorySlotBase,
                0);
            break;
        case 2:
            if (static_cast<CCargo*>(seller->getCurCharacCargoW())->delete_item(
                    store_item.inventory_slot, store_item.item.get_add_info(),
                    static_cast<eItemDelReason>(11)) != 1) {
                error_handler.Do(17);
                return 0;
            }
            break;
        case 3:
            if (seller->getCurCharacInvenW()->delete_item(
                    static_cast<INVEN_TYPE>(0), store_item.inventory_slot, 1,
                    static_cast<eItemDelReason>(11), true) != 1) {
                error_handler.Do(17);
                return 0;
            }
            seller->send_equip(store_item.inventory_slot);
            break;
    }
    return 1;
}

// IDA_EA: 0x85C7246
// IDA_NAME: _ZN13private_store13CPrivateStore9MoveItemsEv
// DEMANGLED: private_store::CPrivateStore::MoveItems(void)
int CPrivateStore::MoveItems() {
    if (isDollCreated()) {
        error_handler.Do(17);
        return 0;
    }
    PrivateStoreDisplayTransaction transaction(this, 0xffffu);
    if (!transaction.Prepare() || !transaction.Commit()) {
        error_handler.Do(17);
        return 0;
    }
    transaction.Publish();
    return 1;
}

}  // namespace private_store
