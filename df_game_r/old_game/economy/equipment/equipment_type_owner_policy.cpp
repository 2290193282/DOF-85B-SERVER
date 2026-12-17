#include "old_game/economy/equipment/equipment_type_owner_policy.h"

#include "common/config.h"

namespace equipment_type_owner_policy {

OwnerKind GetOwnerKind(int equipment_type) {
    if (equipment_type >= oldsrv::config::kEmbeddedEquipmentSlotFirst &&
        equipment_type <= oldsrv::config::kEquipmentTypeSupportWeapon) {
        return kOwnerEmbeddedInventory;
    }
    if (oldsrv::config::IsCreatureArtifactEquipmentType(equipment_type)) {
        return kOwnerCreatureInventoryProjection;
    }
    if (equipment_type == oldsrv::config::kEquipmentTypeNameTag) {
        return kOwnerNameTagState;
    }
    if (equipment_type == oldsrv::config::kEquipmentTypeCharm) {
        return kOwnerCharmQuickSlotPolicy;
    }
    return kOwnerInvalid;
}

bool HasAddressableEquipmentSlot(int equipment_type) {
    const OwnerKind owner = GetOwnerKind(equipment_type);
    return owner == kOwnerEmbeddedInventory ||
           owner == kOwnerCreatureInventoryProjection;
}

bool CanMutateThroughGenericEquipmentPath(int equipment_type) {
    return equipment_type >=
               oldsrv::config::kGenericMutableEquipmentSlotFirst &&
           equipment_type <=
               oldsrv::config::kGenericMutableEquipmentSlotLast;
}

bool RequiresSpecializedOwner(int equipment_type) {
    const OwnerKind owner = GetOwnerKind(equipment_type);
    return equipment_type == oldsrv::config::kEquipmentTypeSupportWeapon ||
           owner == kOwnerCreatureInventoryProjection ||
           owner == kOwnerNameTagState ||
           owner == kOwnerCharmQuickSlotPolicy;
}

}  // namespace equipment_type_owner_policy
