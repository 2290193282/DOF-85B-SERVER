#include "old_data/PVF/equipment/item_upgrade.h"

#include <utility>
#include <vector>

#include "common/manager/server_utility.h"
#include "old_data/PVF/data/data_manager.h"
#include "old_data/PVF/etc/equipment_grade_sample.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/player/core/cuser.h"

namespace WongWork {

// IDA_EA: 0x85491D6
// IDA_NAME: _ZN8WongWork12CItemUpgrade20ProcUpgradeChronicleEP5CUsersjsjcRSt6vectorIiSaIiEE
// DEMANGLED: WongWork::CItemUpgrade::ProcUpgradeChronicle(CUser *,short,unsigned int,short,unsigned int,char,std::vector<int,std::allocator<int>> &)
int CItemUpgrade::ProcUpgradeChronicle(CUser* user,
                                       int16_t material_slot,
                                       uint32_t material_item_id,
                                       int16_t target_slot,
                                       uint32_t target_item_id,
                                       uint8_t grade_sample,
                                       std::vector<int>& changed_slots) {
    (void)material_item_id;
    (void)target_item_id;
    CInventory* const write_inventory = user->getCurCharacInvenW();
    const Inven_Item material = write_inventory->GetInvenSlot(
        static_cast<INVEN_TYPE>(1), material_slot);
    const Inven_Item target = write_inventory->GetInvenSlot(
        static_cast<INVEN_TYPE>(1), target_slot);
    CStackableItem* const material_prototype =
        static_cast<CStackableItem*>(G_CDataManager()->find_item(
            static_cast<int>(material.item_id_)));
    CEquipItem* const target_prototype =
        static_cast<CEquipItem*>(G_CDataManager()->find_item(
            static_cast<int>(target.item_id_)));

    // The dispatcher has already checked both IDs and concrete prototype
    // kinds.  This body deliberately starts at the same direct PVF list
    // access as 0x85491D6 instead of introducing another validation layer.
    const std::vector<std::pair<int, int> >& required_items =
        *reinterpret_cast<const std::vector<std::pair<int, int> >*>(
            target_prototype->GetEmancipateMaterialList());
    if (user->getCurCharacInvenR()->CheckNeedItemList(required_items) != 1) {
        return 22;
    }

    CInventory trial_inventory;
    InventoryMemory trial_memory;
    trial_inventory.SetInventoryMemory(&trial_memory);
    trial_inventory.setCopy(*user->getCurCharacInvenRefR());
    if (trial_inventory.tryDeleteEventItems(required_items) != 1) {
        return 17;
    }

    bool equipment_changed = false;
    write_inventory->delete_event_items(
        required_items,
        changed_slots,
        equipment_changed,
        static_cast<eMoneySubReason>(12),
        static_cast<eItemDelReason>(12),
        false);

    int sampled_grade = 0;
    const unsigned int random_index = get_rand_int(100);
    if (random_index < 100u && grade_sample <= 4u) {
        // The old body indexes the imported vector directly.  The PVF parser
        // supplies the 100 entries per grade required by this transaction.
        sampled_grade = static_cast<int>(
            G_CDataManager()->get_equipment_grade_sample()
                ->grades[grade_sample][random_index]);
    }

    stEquipConditionForChronicle preserved;
    const int emancipate = material_prototype->GetEmancipate();
    int result = 0;
    if (emancipate == 1 &&
        (result = user->getCurCharacInvenR()->CheckEquipmentItemCondition(
             static_cast<INVEN_TYPE>(1), target_slot, preserved)) != 0) {
        return result;
    }

    const std::vector<std::pair<int, int> >& output_items =
        *reinterpret_cast<const std::vector<std::pair<int, int> >*>(
            target_prototype->GetEmancipateResultList());
    if (output_items.size() > 1u) {
        return 17;
    }
    const std::pair<int, int>& output = *output_items.begin();
    if (output.second > 1 || write_inventory->GetItemType(output.first) != 1) {
        return 17;
    }

    Inven_Item generated;
    generated.item_id_ = output.first;
    target_prototype->vtable_->make_item(target_prototype, generated);
    if (emancipate == 1) {
        if (preserved.upgrade <= 30u) {
            generated.SetUpgrade(preserved.upgrade);
        }
        if (preserved.has_ability != 0 && preserved.ability_type != 0) {
            generated.amplify_option_.assign(preserved.ability_type,
                                             preserved.ability_value);
        }
        generated.extend_info_ = preserved.extend_info;
    }
    generated.set_add_info(sampled_grade);

    write_inventory->delete_item(static_cast<INVEN_TYPE>(1), target_slot, 1,
                                 static_cast<eItemDelReason>(12), true);
    user->SendUpdateItem(static_cast<CUser::eSendTarget>(1),
                         static_cast<ENUM_ITEMSPACE>(0), target_slot);
    write_inventory->delete_item(static_cast<INVEN_TYPE>(1), material_slot, 1,
                                 static_cast<eItemDelReason>(12), true);
    write_inventory->insert_item_special_slot(
        generated,
        1,
        target_slot,
        static_cast<eMoneyAddReason>(7),
        static_cast<eItemAddReason>(9));
    user->SendUpdateItem(static_cast<CUser::eSendTarget>(1),
                         static_cast<ENUM_ITEMSPACE>(0), target_slot);
    return 0;
}

}  // namespace WongWork
