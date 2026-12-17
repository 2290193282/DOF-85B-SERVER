#ifndef OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_EQUIPMENT_TYPE_OWNER_POLICY_H_
#define OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_EQUIPMENT_TYPE_OWNER_POLICY_H_

namespace equipment_type_owner_policy {

// Semantic vocabulary ownership is intentionally independent from physical
// CInventory record counts.  NameTag/Charm routes are named here so generic
// inventory code can reject them until their proven dedicated state machines
// exist, without aliasing either type to a legacy equipment slot.
enum OwnerKind {
    kOwnerEmbeddedInventory = 0,
    kOwnerCreatureInventoryProjection = 1,
    kOwnerNameTagState = 2,
    kOwnerCharmQuickSlotPolicy = 3,
    kOwnerInvalid = 4
};

OwnerKind GetOwnerKind(int equipment_type);
bool HasAddressableEquipmentSlot(int equipment_type);
// Generic inventory insert/move/delete/consume paths own only the recovered
// avatar+ordinary range 0..22. SupportWeapon and every later type can mutate
// only through its authoritative feature state machine.
bool CanMutateThroughGenericEquipmentPath(int equipment_type);
bool RequiresSpecializedOwner(int equipment_type);

}  // namespace equipment_type_owner_policy

#endif  // OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_EQUIPMENT_TYPE_OWNER_POLICY_H_
