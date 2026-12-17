#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_AVATAR_INVENTORY_EXPANSION_STATE_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_AVATAR_INVENTORY_EXPANSION_STATE_H_

#include <stddef.h>


class Inven_Item;

namespace avatar_inventory_expansion_state {

// CInventory::avatar_items_ remains the native i386 pointer at +0x690.  The
// pointer owns one CAvatarInventoryState allocation whose first member is the
// contiguous 210-record table, so old code may continue to consume the stored
// address as Inven_Item* without moving CInventory or CUser.
class CAvatarInventoryState;

// BindOnce publishes a newly allocated owner only when bound_items is null.
// Duplicate binds and allocation failure are non-mutating.
bool BindOnce(const Inven_Item* legacy_seed,
              size_t legacy_seed_count,
              Inven_Item*& bound_items);

// ResetAndSeed is an explicit offline reload operation.  Production
// SetInventoryMemory never uses this destructive path.
bool ResetAndSeed(Inven_Item* bound_items,
                  const Inven_Item* legacy_seed,
                  size_t legacy_seed_count);

// BindCopy provides the strong replacement guarantee: it allocates and copies
// the complete source state before releasing any state already owned by
// bound_items.
bool BindCopy(const Inven_Item* source_items, Inven_Item*& bound_items);

// Unbind is the sole release boundary for the heap block and always clears the
// published owner pointer.
void Unbind(Inven_Item*& bound_items);

bool Reset(Inven_Item* bound_items);
bool GetExpansionSlotCount(const Inven_Item* bound_items,
                           int& expansion_slot_count);
bool SetExpansionSlotCount(Inven_Item* bound_items,
                           int expansion_slot_count);
bool IsBound(const Inven_Item* bound_items);

// The owner is confined to the CInventory/game-dispatch lifecycle.  DB work
// must return through the existing dispatch continuation before mutating it;
// there is intentionally no process-global map or mutex.

#if defined(OLDSRV_AVATAR_INVENTORY_EXPANSION_TESTING)
void SetAllocationFailureForTesting(bool enabled);
size_t GetActiveBindingCountForTesting();
#endif

}  // namespace avatar_inventory_expansion_state

#endif  // OLDSRV_OLD_GAME_ECONOMY_INVENTORY_AVATAR_INVENTORY_EXPANSION_STATE_H_
