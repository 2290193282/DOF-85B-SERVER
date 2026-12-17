#include "old_game/economy/inventory/avatar_inventory_expansion_state.h"

#include "common/config.h"
#include "old_game/economy/inventory/avatar_inventory_expansion.h"
#include "old_game/economy/inventory/inventory.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <type_traits>


namespace avatar_inventory_expansion_state {

// This object has no vtable or base class.  items_ at offset zero makes the
// CAvatarInventoryState* allocation address pointer-compatible with the
// native Inven_Item* stored in CInventory::avatar_items_.
class CAvatarInventoryState {
public:
    CAvatarInventoryState() : items_(), expansion_slot_count_(0) {
        ResetItems();
    }

    void ResetItems() {
        for (int slot = 0;
             slot < oldsrv::config::kAvatarInventoryItemCount;
             ++slot) {
            items_[slot].reset();
        }
    }

    Inven_Item items_[oldsrv::config::kAvatarInventoryItemCount];
    int32_t expansion_slot_count_;
};

static_assert(std::is_standard_layout<CAvatarInventoryState>::value,
              "avatar inventory owner must remain standard-layout");
static_assert(offsetof(CAvatarInventoryState, items_) == 0u,
              "avatar inventory records must begin at owner offset zero");

#if !defined(OLDSRV_AVATAR_INVENTORY_EXPANSION_TESTING)
static_assert(sizeof(Inven_Item) == 0x3du,
              "avatar inventory owner requires the native item ABI");
static_assert(offsetof(CAvatarInventoryState, expansion_slot_count_) ==
                  0x320cu,
              "avatar expansion scalar must follow the 210-record table");
static_assert(sizeof(CAvatarInventoryState) == 0x3210u,
              "avatar inventory heap owner layout drift");
#endif

namespace {

CAvatarInventoryState* StateFromItems(Inven_Item* items) {
    return reinterpret_cast<CAvatarInventoryState*>(items);
}

const CAvatarInventoryState* StateFromItems(const Inven_Item* items) {
    return reinterpret_cast<const CAvatarInventoryState*>(items);
}

#if defined(OLDSRV_AVATAR_INVENTORY_EXPANSION_TESTING)
bool& AllocationFailureEnabled() {
    static bool enabled = false;
    return enabled;
}

size_t& ActiveBindingCount() {
    static size_t count = 0u;
    return count;
}
#endif

CAvatarInventoryState* AllocateState() {
#if defined(OLDSRV_AVATAR_INVENTORY_EXPANSION_TESTING)
    if (AllocationFailureEnabled()) {
        return 0;
    }
#endif
    CAvatarInventoryState* const state =
        new (std::nothrow) CAvatarInventoryState();
#if defined(OLDSRV_AVATAR_INVENTORY_EXPANSION_TESTING)
    if (state) {
        ++ActiveBindingCount();
    }
#endif
    return state;
}

void DestroyState(CAvatarInventoryState* state) {
    if (!state) {
        return;
    }
    delete state;
#if defined(OLDSRV_AVATAR_INVENTORY_EXPANSION_TESTING)
    --ActiveBindingCount();
#endif
}

bool HasValidLegacySeed(const Inven_Item* legacy_seed,
                        size_t legacy_seed_count) {
    return legacy_seed &&
           legacy_seed_count == static_cast<size_t>(
               oldsrv::config::kLegacyAvatarInventoryBackingItemCount);
}

void SeedLegacyRecords(CAvatarInventoryState& state,
                       const Inven_Item* legacy_seed,
                       size_t legacy_seed_count) {
    state.ResetItems();
    std::memcpy(state.items_,
                legacy_seed,
                legacy_seed_count * sizeof(state.items_[0]));
    state.expansion_slot_count_ = 0;
}

}  // namespace


bool BindOnce(const Inven_Item* legacy_seed,
              size_t legacy_seed_count,
              Inven_Item*& bound_items) {
    if (bound_items || !HasValidLegacySeed(legacy_seed, legacy_seed_count)) {
        return false;
    }

    CAvatarInventoryState* const state = AllocateState();
    if (!state) {
        return false;
    }
    SeedLegacyRecords(*state, legacy_seed, legacy_seed_count);
    bound_items = state->items_;
    return true;
}

bool ResetAndSeed(Inven_Item* bound_items,
                  const Inven_Item* legacy_seed,
                  size_t legacy_seed_count) {
    if (!bound_items ||
        !HasValidLegacySeed(legacy_seed, legacy_seed_count)) {
        return false;
    }
    SeedLegacyRecords(*StateFromItems(bound_items),
                      legacy_seed,
                      legacy_seed_count);
    return true;
}

bool BindCopy(const Inven_Item* source_items, Inven_Item*& bound_items) {
    if (!source_items) {
        return false;
    }
    if (source_items == bound_items) {
        return true;
    }

    const CAvatarInventoryState* const source =
        StateFromItems(source_items);
    CAvatarInventoryState* const replacement = AllocateState();
    if (!replacement) {
        return false;
    }
    std::memcpy(replacement->items_,
                source->items_,
                sizeof(replacement->items_));
    replacement->expansion_slot_count_ = source->expansion_slot_count_;

    CAvatarInventoryState* const previous = StateFromItems(bound_items);
    bound_items = replacement->items_;
    DestroyState(previous);
    return true;
}

void Unbind(Inven_Item*& bound_items) {
    CAvatarInventoryState* const state = StateFromItems(bound_items);
    bound_items = 0;
    DestroyState(state);
}

bool Reset(Inven_Item* bound_items) {
    if (!bound_items) {
        return false;
    }
    CAvatarInventoryState* const state = StateFromItems(bound_items);
    state->ResetItems();
    state->expansion_slot_count_ = 0;
    return true;
}

bool GetExpansionSlotCount(const Inven_Item* bound_items,
                           int& expansion_slot_count) {
    if (!bound_items) {
        return false;
    }
    expansion_slot_count =
        StateFromItems(bound_items)->expansion_slot_count_;
    return true;
}

bool SetExpansionSlotCount(Inven_Item* bound_items,
                           int expansion_slot_count) {
    if (!bound_items ||
        !avatar_inventory_expansion::IsValidExpansionSlotCount(
            expansion_slot_count)) {
        return false;
    }
    StateFromItems(bound_items)->expansion_slot_count_ =
        expansion_slot_count;
    return true;
}

bool IsBound(const Inven_Item* bound_items) {
    return bound_items != 0;
}

#if defined(OLDSRV_AVATAR_INVENTORY_EXPANSION_TESTING)
void SetAllocationFailureForTesting(bool enabled) {
    AllocationFailureEnabled() = enabled;
}

size_t GetActiveBindingCountForTesting() {
    return ActiveBindingCount();
}
#endif

}  // namespace avatar_inventory_expansion_state
