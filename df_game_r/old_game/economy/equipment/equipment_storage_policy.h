#ifndef OLDSRV_EQUIPMENT_STORAGE_POLICY_H_
#define OLDSRV_EQUIPMENT_STORAGE_POLICY_H_

#include "common/config.h"
#include "old_game/economy/equipment/equipment_type_owner_policy.h"

namespace equipment_storage_policy {

// Bag storage owns an opaque equipment record, not the semantic equipment
// slot or its active effects. Charm (29) must never alias physical slot 29.
inline bool IsCharm(int equipment_type) {
    return equipment_type == oldsrv::config::kEquipmentTypeCharm;
}

inline bool CanStore(int equipment_type) {
    return equipment_type_owner_policy::CanMutateThroughGenericEquipmentPath(
               equipment_type) || IsCharm(equipment_type);
}

inline bool CanPlace(int equipment_type, int inventory_type, int slot) {
    if (!CanStore(equipment_type)) return false;
    if (!IsCharm(equipment_type)) return true;
    return inventory_type == 1 &&
           slot >= oldsrv::config::kMainInventoryQuickSlotFirst &&
           slot <= oldsrv::config::kMainInventoryEquipmentSlotLast;
}

inline bool IsQuickSlot(int slot) {
    return slot >= oldsrv::config::kMainInventoryQuickSlotFirst &&
           slot <= oldsrv::config::kMainInventoryQuickSlotLast;
}

}  // namespace equipment_storage_policy
#endif
