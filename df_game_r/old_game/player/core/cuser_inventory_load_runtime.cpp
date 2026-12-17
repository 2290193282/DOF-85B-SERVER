#include "old_game/player/core/cuser.h"

#include "common/config.h"
#include "old_data/db/inventory/load_inventory_payload.h"

#include <cstring>

namespace {

// The fixed SetInvenData(0) transfer remains 27 records.  Only the semantic
// 0..23 prefix is live after the vocabulary expansion: SupportWeapon has its
// own Knight deck persistence and creature/artifact types 24..27 are owned by
// creature_inventory[238..241].  The remaining embedded records are retained
// solely to preserve CInventory's recovered byte prefix.
struct EquipmentLoadTable {
    Inven_Item avatar[oldsrv::config::kAvatarEquipmentTypeCount];
    Inven_Item equipment[oldsrv::config::kOrdinaryEquipmentTypeCount];
    Inven_Item support_weapon;
    Inven_Item reserved[3];
};

static_assert(sizeof(EquipmentLoadTable) ==
                  oldsrv::config::kEquipmentTransferItemCount *
                      sizeof(Inven_Item),
              "CUser::SetInventory equipment transfer must stay 27 records");

void ClearProjectedRecord(Inven_Item& item) {
    item.reset();
    item.globally_unique_id_.reset();
}

void ClearEquipmentLoadTable(EquipmentLoadTable& table) {
    for (int index = 0;
         index < oldsrv::config::kAvatarEquipmentTypeCount;
         ++index) {
        ClearProjectedRecord(table.avatar[index]);
    }
    for (int index = 0;
         index < oldsrv::config::kOrdinaryEquipmentTypeCount;
         ++index) {
        ClearProjectedRecord(table.equipment[index]);
    }
    ClearProjectedRecord(table.support_weapon);
    for (int index = 0; index < 3; ++index) {
        ClearProjectedRecord(table.reserved[index]);
    }
}

}  // namespace

// IDA_EA: 0x864D160
// IDA_NAME: _ZN5CUser12SetInventoryEP18SIG_LOAD_INVENTORY
// DEMANGLED: CUser::SetInventory(SIG_LOAD_INVENTORY *)
int CUser::SetInventory(SIG_LOAD_INVENTORY* payload) {
    if (!payload || !getCurCharacR()) {
        return 0;
    }

    EquipmentLoadTable equipment_load;
    ClearEquipmentLoadTable(equipment_load);
    std::memcpy(equipment_load.avatar,
                payload->avatar_inventory,
                sizeof(equipment_load.avatar));
    std::memcpy(equipment_load.equipment,
                payload->equipment,
                sizeof(equipment_load.equipment));

    CInventory* const inventory = getCurCharacInvenW();
    if (!inventory->set_avatar_inventory_expansion_slot_count(
            static_cast<int>(
                payload->avatar_inventory_expansion_slot_count))) {
        return 0;
    }
    const Inven_Item* const incoming_equipment = equipment_load.avatar;
    for (int slot = oldsrv::config::kAvatarEquipmentTypeFirst;
         slot <= oldsrv::config::kAvatarEquipmentTypeLast;
         ++slot) {
        const Inven_Item* const current = inventory->GetInvenRef(0, slot);
        if (current && current->item_id_ != incoming_equipment[slot].item_id_) {
            character_view_.enableSaveCharacView();
            break;
        }
    }

    inventory->avatar_coin_.Set(payload->avatar_coin);
    inventory->set_money(payload->money);
    inventory->SetCoin(payload->coin);
    inventory->SetPayCoin(payload->pay_coin);
    inventory->SetEventCoin(payload->event_coin);

    inventory->SetInvenData(1, payload->inventory,
                            static_cast<int>(sizeof(payload->inventory)));
    inventory->SetInvenData(2, payload->avatar_equipment,
                            static_cast<int>(sizeof(payload->avatar_equipment)));
    inventory->SetInvenData(0, &equipment_load,
                            static_cast<int>(sizeof(equipment_load)));

    // Bind the canonical owner before resolving the four semantic equipment
    // types.  This makes ArtifactGreen(27) addressable without touching the
    // embedded 27-record prefix.
    inventory->SetInvenData(3, payload->creature_inventory,
                            static_cast<int>(sizeof(payload->creature_inventory)));

    for (int slot = oldsrv::config::kCreatureArtifactEquipmentTypeFirst;
         slot <= oldsrv::config::kCreatureArtifactEquipmentTypeLast;
         ++slot) {
        inventory->GetCreatureMgrW()->LoadArtifact(
            slot, inventory->GetEquipmentSlotW(slot));
    }

    CCargo* const cargo = getCurCharacCargoW();
    if (payload->cargo_capacity) {
        cargo->SetCapacity(payload->cargo_capacity);
        cargo->set_cargo(payload->cargo);
    } else {
        cargo->SetCapacity(8);
    }
    return 1;
}
