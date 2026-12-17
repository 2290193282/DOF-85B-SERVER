#include "old_game/economy/equipment/equipment_material_mutation.h"

#include "infra/log/format/trace.h"

#include <cstring>

namespace equipment {
namespace {

const INVEN_TYPE kMainInventory = static_cast<INVEN_TYPE>(1);

bool HasExactItemImage(const Inven_Item& left, const Inven_Item& right) {
    // Inven_Item is the packed 0x3d-byte persisted/wire record.  Comparing the
    // complete image is intentional: setCopy omits the ten-byte GUID and is
    // therefore not a valid optimistic-commit or rollback snapshot.
    return std::memcmp(&left, &right, sizeof(Inven_Item)) == 0;
}

bool HasSameTargetIdentity(const Inven_Item& before,
                           const Inven_Item& after) {
    return before.item_id_ != 0 && before.item_id_ == after.item_id_ &&
           std::memcmp(&before.globally_unique_id_,
                       &after.globally_unique_id_,
                       sizeof(before.globally_unique_id_)) == 0;
}

}  // namespace

bool PredictMaterialRemainingStackCount(
    const Inven_Item& material_before,
    int material_count,
    uint32_t* remaining_stack_count) {
    if (!remaining_stack_count || material_before.item_id_ == 0 ||
        material_before.item_category_ == 1 || material_count <= 0 ||
        material_before.add_info_ < material_count) {
        return false;
    }
    *remaining_stack_count =
        material_before.add_info_ == material_count
            ? 0u
            : static_cast<uint32_t>(material_before.add_info_ -
                                    material_count);
    return true;
}

EquipmentMaterialMutationResult CommitEquipmentTransformWithMaterial(
    CInventory* inventory,
    uint16_t target_item_index,
    const Inven_Item& target_before,
    const Inven_Item& target_after,
    uint16_t material_item_index,
    const Inven_Item& material_before,
    int material_count,
    eItemDelReason material_delete_reason,
    bool log_material_history,
    Inven_Item* material_after) {
    uint32_t predicted_remaining = 0u;
    if (!inventory || target_item_index == 0u || material_item_index == 0u ||
        target_item_index == material_item_index ||
        !HasSameTargetIdentity(target_before, target_after) ||
        !PredictMaterialRemainingStackCount(
            material_before, material_count, &predicted_remaining) ||
        inventory->CheckValidSlot(1, target_item_index) != 1 ||
        inventory->CheckValidSlot(1, material_item_index) != 1) {
        return EQUIPMENT_MATERIAL_MUTATION_INVALID_ARGUMENT;
    }

    const Inven_Item* const live_target =
        inventory->GetInvenRef(1, target_item_index);
    const Inven_Item* const live_material =
        inventory->GetInvenRef(1, material_item_index);
    if (!live_target || !live_material ||
        !HasExactItemImage(*live_target, target_before) ||
        !HasExactItemImage(*live_material, material_before)) {
        return EQUIPMENT_MATERIAL_MUTATION_STALE_ITEM;
    }

    // update_item returns 1 for both a valid type-1 write and an invalid type-1
    // slot.  Its return value is therefore not a write-success proof; verify
    // the exact packed postimage after every assignment instead.
    (void)inventory->update_item(
        kMainInventory, target_item_index, target_after);
    const Inven_Item* written_target =
        inventory->GetInvenRef(1, target_item_index);
    if (!written_target || !HasExactItemImage(*written_target, target_after)) {
        return EQUIPMENT_MATERIAL_MUTATION_TARGET_WRITE_FAILED;
    }

    // delete_item retains the official material audit/event semantics.  For a
    // main-inventory stackable item, every zero return occurs before mutation.
    if (inventory->delete_item(kMainInventory,
                               material_item_index,
                               material_count,
                               material_delete_reason,
                               log_material_history) != 1) {
        const Inven_Item* rejected_material =
            inventory->GetInvenRef(1, material_item_index);
        const bool material_unchanged =
            rejected_material &&
            HasExactItemImage(*rejected_material, material_before);
        (void)inventory->update_item(
            kMainInventory, target_item_index, target_before);
        const Inven_Item* restored_target =
            inventory->GetInvenRef(1, target_item_index);
        if (!restored_target ||
            !HasExactItemImage(*restored_target, target_before)) {
            cMyTrace trace(
                "CommitEquipmentTransformWithMaterial rollback",
                __LINE__,
                5);
            trace("target rollback failed target_slot(%u) material_slot(%u)",
                  static_cast<unsigned int>(target_item_index),
                  static_cast<unsigned int>(material_item_index));
            return EQUIPMENT_MATERIAL_MUTATION_TARGET_ROLLBACK_FAILED;
        }
        if (!material_unchanged) {
            return EQUIPMENT_MATERIAL_MUTATION_POSTIMAGE_MISMATCH;
        }
        return EQUIPMENT_MATERIAL_MUTATION_MATERIAL_DELETE_FAILED;
    }

    Inven_Item expected_material = material_before;
    if (material_before.add_info_ == material_count) {
        // Inven_Item::reset intentionally retains the ten-byte GUID.  Starting
        // from the exact before image reproduces the real empty-slot postimage.
        expected_material.reset();
    } else {
        expected_material.add_info_ -= material_count;
    }
    const Inven_Item committed_material =
        inventory->GetInvenSlot(1, material_item_index);
    const Inven_Item* const committed_target =
        inventory->GetInvenRef(1, target_item_index);
    if (!committed_target ||
        !HasExactItemImage(*committed_target, target_after) ||
        !HasExactItemImage(committed_material, expected_material) ||
        static_cast<uint32_t>(committed_material.add_info_) !=
            predicted_remaining) {
        cMyTrace trace("CommitEquipmentTransformWithMaterial post-image",
                       __LINE__,
                       5);
        trace("inventory post-image mismatch target_slot(%u) material_slot(%u) expected_count(%u) actual_count(%d)",
              static_cast<unsigned int>(target_item_index),
              static_cast<unsigned int>(material_item_index),
              predicted_remaining,
              committed_material.add_info_);
        return EQUIPMENT_MATERIAL_MUTATION_POSTIMAGE_MISMATCH;
    }
    if (material_after) {
        *material_after = committed_material;
    }
    return EQUIPMENT_MATERIAL_MUTATION_COMMITTED;
}

}  // namespace equipment
