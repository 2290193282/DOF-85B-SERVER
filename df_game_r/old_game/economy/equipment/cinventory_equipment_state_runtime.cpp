#include "old_game/economy/inventory/inventory.h"

#include "common/config.h"
#include "common/manager/data_manager.h"

namespace {

enum ArmorEquipmentSubtype {
    kArmorEquipmentCloth = 0,
    kArmorEquipmentLeather = 1,
    kArmorEquipmentLight = 2,
    kArmorEquipmentHeavy = 3,
    kArmorEquipmentPlate = 4
};

const int kCharacterGrowTypeSlotCount = 5;

// Rows 0..8 preserve the recovered 0828 table at IDA data 0x8AE5B60.
// Rows 9..12 come from DNF12 skill scripts and their
// [skill fitness growtype] contracts.  Undefined grow-type columns retain the
// base mastery so corrupt state stays bounded without inventing an index.
const int kCharacterArmorMastery
    [oldsrv::config::kCharacterJobCount][kCharacterGrowTypeSlotCount] = {
    {3, 2, 0, 3, 4},
    {2, 0, 2, 3, 2},
    {1, 1, 3, 0, 1},
    {0, 0, 0, 1, 1},
    {3, 4, 2, 0, 3},
    {1, 1, 3, 0, 1},
    {1, 1, 2, 1, 1},
    {2, 0, 2, 3, 2},
    {0, 0, 1, 0, 0},
    {2, 2, 2, 2, 2},
    {4, 4, 4, 4, 4},
    {2, 2, 4, 3, 1},
    {3, 4, 3, 3, 3},
};

bool IsCharacterArmorMasteryMatched(int character_job,
                                    int first_grow_type,
                                    int equipment_subtype) {
    // Dark Knight has four simultaneous base masteries in DNF12 PVF.  Leather
    // is explicitly listed under NotApplicable and therefore remains invalid.
    if (character_job == oldsrv::config::kCharacterJobDemonicSwordman &&
        first_grow_type == 0) {
        return equipment_subtype == kArmorEquipmentCloth ||
               equipment_subtype == kArmorEquipmentLight ||
               equipment_subtype == kArmorEquipmentHeavy ||
               equipment_subtype == kArmorEquipmentPlate;
    }

    // Exorcist retains the original cloth/heavy/plate multi-mastery rule.
    if (character_job == oldsrv::config::kCharacterJobPriest &&
        first_grow_type == 3) {
        return equipment_subtype == kArmorEquipmentCloth ||
               equipment_subtype == kArmorEquipmentHeavy ||
               equipment_subtype == kArmorEquipmentPlate;
    }

    return kCharacterArmorMastery[character_job][first_grow_type] ==
           equipment_subtype;
}

}  // namespace

// IDA_EA: 0x850CE40
// IDA_NAME: _ZN10CInventory19checkEquipmentStateEiiRiS0_S0_S0_S0_S0_
// DEMANGLED: CInventory::checkEquipmentState(int,int,int &,int &,int &,int &,int &,int &)
void CInventory::checkEquipmentState(int charac_job,
                                     int first_grow_type,
                                     int& empty_equipment_count,
                                     int& mastery_mismatch_count,
                                     int& mastery_mismatch_state,
                                     int& unselected_avatar_count,
                                     int& creature_artifact_count,
                                     int& mastery_equipment_count) {
    if (charac_job >= oldsrv::config::kCharacterJobSwordman &&
        charac_job < oldsrv::config::kCharacterJobCount &&
        first_grow_type >= 0 &&
        first_grow_type < kCharacterGrowTypeSlotCount) {
        const Inven_Item& weapon =
            equipment_items_[oldsrv::config::kEquipmentTypeWeapon];
        if (weapon.item_id_ != 0) {
            if (weapon.avatar_select_ == 0) {
                ++unselected_avatar_count;
            }
        } else {
            ++empty_equipment_count;
        }

        for (int slot = oldsrv::config::kEquipmentTypeCoat;
             slot <= oldsrv::config::kEquipmentTypeMagicStone;
             ++slot) {
            const Inven_Item& inventory_item = equipment_items_[slot];
            if (slot <= oldsrv::config::kEquipmentTypeRing) {
                if (inventory_item.item_id_ == 0) {
                    ++empty_equipment_count;
                }
                if (slot <= oldsrv::config::kEquipmentTypeWaist) {
                    CEquipItem* const item = static_cast<CEquipItem*>(
                        G_CDataManager()->find_item(inventory_item.item_id_));
                    if (item) {
                        if (inventory_item.avatar_select_ == 0) {
                            ++unselected_avatar_count;
                        }

                        const int subtype = item->get_sub_type();
                        if (IsCharacterArmorMasteryMatched(
                                charac_job, first_grow_type, subtype)) {
                            ++mastery_equipment_count;
                        } else if (IsCharacterArmorMasteryMatched(
                                       charac_job, 0, subtype)) {
                            ++mastery_mismatch_count;
                            mastery_mismatch_state =
                                mastery_mismatch_state == 2 ? 2 : 1;
                        } else {
                            mastery_mismatch_count += 2;
                            mastery_mismatch_state = 2;
                        }
                    }
                }
            } else if (inventory_item.item_id_ != 0) {
                ++creature_artifact_count;
            }
        }
    }
}
