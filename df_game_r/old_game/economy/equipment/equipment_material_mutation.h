#ifndef OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_EQUIPMENT_MATERIAL_MUTATION_H_
#define OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_EQUIPMENT_MATERIAL_MUTATION_H_

#include <stdint.h>

#include "old_game/economy/inventory/inventory.h"

class CInventory;

namespace equipment {

// Result of the shared inventory commit used by equipment transforms that
// replace one existing target item and consume one stackable material.  The
// target update is side-effect free.  Within the per-user serialized inventory
// dispatch boundary, a rejected material delete leaves the material unchanged
// and the exact target snapshot (including its GUID) is restored.
enum EquipmentMaterialMutationResult {
    EQUIPMENT_MATERIAL_MUTATION_COMMITTED = 0,
    EQUIPMENT_MATERIAL_MUTATION_INVALID_ARGUMENT = 1,
    EQUIPMENT_MATERIAL_MUTATION_STALE_ITEM = 2,
    EQUIPMENT_MATERIAL_MUTATION_TARGET_WRITE_FAILED = 3,
    EQUIPMENT_MATERIAL_MUTATION_MATERIAL_DELETE_FAILED = 4,
    EQUIPMENT_MATERIAL_MUTATION_TARGET_ROLLBACK_FAILED = 5,
    EQUIPMENT_MATERIAL_MUTATION_POSTIMAGE_MISMATCH = 6,
};

// Compute the success-response stack count before touching the live
// inventory.  This lets callers finish all fallible packet serialization
// before the transaction commit.
bool PredictMaterialRemainingStackCount(
    const Inven_Item& material_before,
    int material_count,
    uint32_t* remaining_stack_count);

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
    Inven_Item* material_after);

}  // namespace equipment

#endif  // OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_EQUIPMENT_MATERIAL_MUTATION_H_
