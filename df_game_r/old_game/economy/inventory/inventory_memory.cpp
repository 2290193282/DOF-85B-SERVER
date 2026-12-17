#include "common/config.h"
#include "old_game/economy/inventory/avatar_inventory_expansion_state.h"
#include "old_game/economy/inventory/inventory.h"
#include "old_game/economy/inventory/carry_gold_expansion_runtime.h"
#include "old_game/player/core/cuser.h"

#include <string.h>

typedef char InventoryMemory_Size_Must_Be_0xCAC7[
    (sizeof(InventoryMemory) == 0xCAC7) ? 1 : -1];

// IDA_EA: 0x822D6C6
// IDA_NAME: _ZN10CInventory10set_parentEP5CUser
// DEMANGLED: CInventory::set_parent(CUser *)
user_creature::CCreatureMgr* CInventory::set_parent(CUser* user) {
    parent_ = user;
    return creature_manager_.SetUser(user);
}

// IDA_EA: 0x86949FE
// IDA_NAME: _ZN6CCargo10set_parentEP5CUser
// DEMANGLED: CCargo::set_parent(CUser *)
void* CCargo::set_parent(CUser* user) {
    owner_ = user;
    return this;
}

// IDA_EA: 0x822D4F6
// IDA_NAME: _ZN10CInventory18SetInventoryMemoryEP15InventoryMemory
// DEMANGLED: CInventory::SetInventoryMemory(InventoryMemory *)
// The original ABI returns this even though early declarations used void *.
CInventory* CInventory::SetInventoryMemory(InventoryMemory* memory) {
    if (!memory) {
        return 0;
    }
    if (!avatar_inventory_expansion_state::BindOnce(
            memory->avatar_items,
            oldsrv::config::kLegacyAvatarInventoryBackingItemCount,
            avatar_items_)) {
        // Duplicate binding and allocation failure are both non-mutating.
        // A duplicate supplies the existing pointer for diagnostics but must
        // not reseed or reset an active character.
        return 0;
    }
    stackable_items_ = memory->inventory_items;
    creature_items_ = memory->creature_items;
    return this;
}

// IDA_EA: 0x822D52C
// IDA_NAME: _ZN10CInventoryC2Ev
// DEMANGLED: CInventory::CInventory(void)
CInventory::CInventory()
    : stackable_items_(0),
      avatar_items_(0),
      avatar_coin_(),
      creature_items_(0),
      creature_manager_(),
      avatar_item_manager_() {
    reset();
}

// IDA_EA: 0x8699476
// IDA_NAME: _ZN10CInventoryC2ERKS_
// DEMANGLED: CInventory::CInventory(CInventory const&)
CInventory::CInventory(const CInventory& other)
    : avatar_items_(0),
      creature_manager_(other.creature_manager_),
      avatar_item_manager_(other.avatar_item_manager_) {
    // Restore the complete physical prefix by member identity.  This is the
    // same prefix copied by the optimized old C2 before the two manager copy
    // constructors, without encoding its end as an object byte offset.
    parent_ = other.parent_;
    money_ = other.money_;
    coin_ = other.coin_;
    pay_coin_ = other.pay_coin_;
    event_coin_ = other.event_coin_;
    reset_state_014_ = other.reset_state_014_;
    inventory_capacity_ = other.inventory_capacity_;
    for (unsigned int index = 0;
         index < oldsrv::config::kEmbeddedEquipmentSlotCount;
         ++index) {
        equipment_items_[index] = other.equipment_items_[index];
    }
    stackable_items_ = other.stackable_items_;
    if (!avatar_inventory_expansion_state::BindCopy(
            other.avatar_items_, avatar_items_)) {
        avatar_items_ = 0;
    }
    avatar_coin_.coin_count = other.avatar_coin_.coin_count;
    for (unsigned int index = 0;
         index < oldsrv::config::kPersistedClearAvatarCount;
         ++index) {
        clear_avatar_[index] = other.clear_avatar_[index];
    }
    for (unsigned int index = 0;
         index < oldsrv::config::kCharacterViewEquipmentTypeCount;
         ++index) {
        avatar_visible_data_[index] = other.avatar_visible_data_[index];
    }
    creature_items_ = other.creature_items_;
}

// IDA_EA: 0x822D600
// IDA_NAME: _ZN10CInventoryD2Ev
// DEMANGLED: CInventory::~CInventory(void)
CInventory::~CInventory() {
    avatar_inventory_expansion_state::Unbind(avatar_items_);
}

// IDA_EA: 0x869D73C
// IDA_NAME: _ZN10CInventoryaSERKS_
// DEMANGLED: CInventory::operator=(CInventory const&)


CInventory& CInventory::operator=(const CInventory& other) {
  if (parent_ && parent_->getCurCharacInvenR() == this && other.money_ != money_ &&
      !carry_gold::CanMutateWallet(parent_)) {
    return *this;
  }
  if (this != &other) {
    Inven_Item* copied_avatar_items = 0;
    if (!avatar_inventory_expansion_state::BindCopy(other.avatar_items_, copied_avatar_items)) {
      // Assignment has no failure return.  Preserve the complete prior
      // object when the source is unbound or first-bind allocation
      // fails, rather than publishing a half-copied inventory.
      return *this;
    }
    // Preserve the old assignment split, but name every prefix member.
    // setCopy() remains intentionally unsuitable because it performs a
    // different gameplay copy of the backing inventory contents.
    parent_ = other.parent_;
    money_ = other.money_;
    coin_ = other.coin_;
    pay_coin_ = other.pay_coin_;
    event_coin_ = other.event_coin_;
    reset_state_014_ = other.reset_state_014_;
    inventory_capacity_ = other.inventory_capacity_;
    for (unsigned int index = 0; index < oldsrv::config::kEmbeddedEquipmentSlotCount; ++index) {
      equipment_items_[index] = other.equipment_items_[index];
    }
    stackable_items_ = other.stackable_items_;
    avatar_inventory_expansion_state::Unbind(avatar_items_);
    avatar_items_ = copied_avatar_items;
    avatar_coin_.coin_count = other.avatar_coin_.coin_count;
    for (unsigned int index = 0; index < oldsrv::config::kPersistedClearAvatarCount; ++index) {
      clear_avatar_[index] = other.clear_avatar_[index];
    }
    for (unsigned int index = 0; index < oldsrv::config::kCharacterViewEquipmentTypeCount;
         ++index) {
      avatar_visible_data_[index] = other.avatar_visible_data_[index];
    }
    creature_items_ = other.creature_items_;
    creature_manager_ = other.creature_manager_;
    avatar_item_manager_ = other.avatar_item_manager_;
  }
  return *this;
}


// IDA_EA: 0x8509A06
// IDA_NAME: _ZN10CInventory5resetEv
// DEMANGLED: CInventory::reset(void)
bool CInventory::reset() {
    parent_ = 0;
    money_ = 0;
    coin_ = 1;
    pay_coin_ = 0;
    event_coin_ = 0;
    reset_state_014_ = 0;
    memset(equipment_items_, 0, sizeof(equipment_items_));

    if (stackable_items_) {
        memset(stackable_items_,
               0,
               oldsrv::config::kMainInventoryItemCount *
                   sizeof(*stackable_items_));
    }
    if (avatar_items_ &&
        !avatar_inventory_expansion_state::Reset(avatar_items_)) {
        return false;
    }
    if (creature_items_) {
        memset(creature_items_,
               0,
               oldsrv::config::kCreatureInventoryItemCount *
                   sizeof(*creature_items_));
    }

    creature_manager_.Reset();
    creature_manager_.SetUser(parent_);
    avatar_item_manager_.Reset();

    memset(clear_avatar_, 0, sizeof(clear_avatar_));
    inventory_capacity_ = 0;
    avatar_coin_.Set(0);
    for (unsigned int index = 0;
         index < oldsrv::config::kCharacterViewEquipmentTypeCount;
         ++index) {
        avatar_visible_data_[index].init();
    }
    // The historical bool body returns false after a completed reset.
    return false;
}

// IDA_EA: 0x84FA314
// IDA_NAME: _ZN10CInventory7setCopyERKS_
// DEMANGLED: CInventory::setCopy(CInventory const&)


CInventory* CInventory::setCopy(const CInventory& source) {
  if (parent_ && parent_->getCurCharacInvenR() == this && source.money_ != money_ &&
      !carry_gold::CanMutateWallet(parent_)) {
    return 0;
  }
  parent_ = source.parent_;
  money_ = source.money_;
  coin_ = source.coin_;
  pay_coin_ = source.pay_coin_;
  event_coin_ = source.event_coin_;
  reset_state_014_ = source.reset_state_014_;
  for (unsigned int index = 0; index < oldsrv::config::kEmbeddedEquipmentSlotCount; ++index) {
    equipment_items_[index].setCopy(source.equipment_items_[index]);
  }

  Inven_Item* const target_inventory = stackable_items_;
  const Inven_Item* const source_inventory = source.stackable_items_;
  for (unsigned int index = 0; index < oldsrv::config::kMainInventoryItemCount; ++index) {
    target_inventory[index].setCopy(source_inventory[index]);
  }

  for (unsigned int index = 0; index < oldsrv::config::kAvatarInventoryItemCount; ++index) {
    avatar_items_[index].setCopy(source.avatar_items_[index]);
  }

  creature_manager_.SetUser(parent_);

  for (unsigned int index = 0; index < oldsrv::config::kCreatureInventoryItemCount; ++index) {
    creature_items_[index].setCopy(source.creature_items_[index]);
  }

  inventory_capacity_ = source.get_inventory_capacity();
  const int avatar_expansion_slot_count = source.get_avatar_inventory_expansion_slot_count();
  if (!set_avatar_inventory_expansion_slot_count(avatar_expansion_slot_count)) {
    return 0;
  }
  return this;
}


CInventory* CInventory::copy_transaction_state(const CInventory& source) {
  if (parent_ && parent_->getCurCharacInvenR() == this && source.money_ != money_ &&
      !carry_gold::CanMutateWallet(parent_)) {
    return 0;
  }
  if (!stackable_items_ || !avatar_items_ || !creature_items_ || !source.stackable_items_ ||
      !source.avatar_items_ || !source.creature_items_) {
    return 0;
  }

  const int source_avatar_expansion_slot_count = source.get_avatar_inventory_expansion_slot_count();
  WongWork::CAvatarItemMgr prepared_avatar_manager;
  if (source_avatar_expansion_slot_count < 0 ||
      !prepared_avatar_manager.copy_transaction_state_from(source.avatar_item_manager_) ||
      !set_avatar_inventory_expansion_slot_count(source_avatar_expansion_slot_count)) {
    return 0;
  }

  // The manager clone and avatar-expansion scalar are the only fallible
  // preparation steps.  Publish the independently owned records by swap,
  // then copy the fixed inventory image with no remaining failure point.
  avatar_item_manager_.swap_transaction_state(prepared_avatar_manager);
  parent_ = source.parent_;
  money_ = source.money_;
  coin_ = source.coin_;
  pay_coin_ = source.pay_coin_;
  event_coin_ = source.event_coin_;
  reset_state_014_ = source.reset_state_014_;
  inventory_capacity_ = source.inventory_capacity_;

  // Inven_Item::setCopy deliberately omits globally_unique_id_.  A detached
  // transaction preview must preserve the complete 0x3d-byte identity so a
  // newly generated reward GUID reaches the live inventory at commit.
  memcpy(equipment_items_, source.equipment_items_, sizeof(equipment_items_));
  memcpy(stackable_items_,
         source.stackable_items_,
         oldsrv::config::kMainInventoryItemCount * sizeof(*stackable_items_));
  memcpy(avatar_items_,
         source.avatar_items_,
         oldsrv::config::kAvatarInventoryItemCount * sizeof(*avatar_items_));
  memcpy(creature_items_,
         source.creature_items_,
         oldsrv::config::kCreatureInventoryItemCount * sizeof(*creature_items_));

  creature_manager_.SetUser(parent_);
  return this;
}


void CInventory::detach_transaction_observers() {
    parent_ = 0;
    creature_manager_.SetUser(0);
}

bool CInventory::commit_transaction_state(const CInventory& expected,
                                          const CInventory& desired) {
    WongWork::CAvatarItemMgr replaced_avatar_manager;
    return commit_transaction_state_reversible(
        expected, desired, replaced_avatar_manager);
}


bool CInventory::commit_transaction_state_reversible(
    const CInventory& expected,
    const CInventory& desired,
    WongWork::CAvatarItemMgr& replaced_avatar_manager) {
  if (parent_ && parent_->getCurCharacInvenR() == this && desired.money_ != money_ &&
      !carry_gold::CanMutateWallet(parent_)) {
    return false;
  }
  if (!stackable_items_ || !avatar_items_ || !creature_items_ || !expected.stackable_items_ ||
      !expected.avatar_items_ || !expected.creature_items_ || !desired.stackable_items_ ||
      !desired.avatar_items_ || !desired.creature_items_) {
    return false;
  }

  const int live_avatar_expansion_slot_count = get_avatar_inventory_expansion_slot_count();
  const int expected_avatar_expansion_slot_count =
      expected.get_avatar_inventory_expansion_slot_count();
  const int desired_avatar_expansion_slot_count =
      desired.get_avatar_inventory_expansion_slot_count();

  // Allocate and deep-copy the desired Avatar_Item graph before observing
  // or changing the live object.  Once this succeeds, publication is a
  // no-allocation swap and every old live record remains owned by the local
  // prepared manager until the commit has finished.
  WongWork::CAvatarItemMgr prepared_avatar_manager;
  if (desired_avatar_expansion_slot_count < 0 ||
      !prepared_avatar_manager.copy_transaction_state_from(desired.avatar_item_manager_)) {
    return false;
  }

  const bool scalar_state_matches =
      money_ == expected.money_ && coin_ == expected.coin_ && pay_coin_ == expected.pay_coin_ &&
      event_coin_ == expected.event_coin_ && reset_state_014_ == expected.reset_state_014_ &&
      inventory_capacity_ == expected.inventory_capacity_ &&
      live_avatar_expansion_slot_count >= 0 &&
      live_avatar_expansion_slot_count == expected_avatar_expansion_slot_count &&
      desired_avatar_expansion_slot_count >= 0;
  const bool item_state_matches =
      memcmp(equipment_items_, expected.equipment_items_, sizeof(equipment_items_)) == 0 &&
      memcmp(stackable_items_,
             expected.stackable_items_,
             oldsrv::config::kMainInventoryItemCount * sizeof(*stackable_items_)) == 0 &&
      memcmp(avatar_items_,
             expected.avatar_items_,
             oldsrv::config::kAvatarInventoryItemCount * sizeof(*avatar_items_)) == 0 &&
      memcmp(creature_items_,
             expected.creature_items_,
             oldsrv::config::kCreatureInventoryItemCount * sizeof(*creature_items_)) == 0;
  const bool avatar_manager_state_matches =
      avatar_item_manager_.transaction_state_equals(expected.avatar_item_manager_);
  if (!scalar_state_matches || !item_state_matches || !avatar_manager_state_matches) {
    return false;
  }

  // Keep the only fallible publish operation ahead of every live scalar and
  // item write.  A rejected avatar-expansion value must leave the complete
  // expected inventory image untouched.
  if (!set_avatar_inventory_expansion_slot_count(desired_avatar_expansion_slot_count)) {
    return false;
  }

  // All remaining publication operations are no-allocation swaps,
  // non-failing assignments, or fixed-size copies.  This is the single
  // publish point for item bytes and the independently owned avatar graph.
  avatar_item_manager_.swap_transaction_state(prepared_avatar_manager);
  replaced_avatar_manager.swap_transaction_state(prepared_avatar_manager);
  money_ = desired.money_;
  coin_ = desired.coin_;
  pay_coin_ = desired.pay_coin_;
  event_coin_ = desired.event_coin_;
  reset_state_014_ = desired.reset_state_014_;
  inventory_capacity_ = desired.inventory_capacity_;
  memcpy(equipment_items_, desired.equipment_items_, sizeof(equipment_items_));
  memcpy(stackable_items_,
         desired.stackable_items_,
         oldsrv::config::kMainInventoryItemCount * sizeof(*stackable_items_));
  memcpy(avatar_items_,
         desired.avatar_items_,
         oldsrv::config::kAvatarInventoryItemCount * sizeof(*avatar_items_));
  memcpy(creature_items_,
         desired.creature_items_,
         oldsrv::config::kCreatureInventoryItemCount * sizeof(*creature_items_));
  creature_manager_.SetUser(parent_);
  return true;
}


bool CInventory::rollback_transaction_state(
    const CInventory& committed,
    const CInventory& rollback_state,
    WongWork::CAvatarItemMgr& replaced_avatar_manager) {
    if (!stackable_items_ || !avatar_items_ || !creature_items_ ||
        !committed.stackable_items_ || !committed.avatar_items_ ||
        !committed.creature_items_ || !rollback_state.stackable_items_ ||
        !rollback_state.avatar_items_ || !rollback_state.creature_items_) {
        return false;
    }

    const int live_avatar_expansion_slot_count =
        get_avatar_inventory_expansion_slot_count();
    const int committed_avatar_expansion_slot_count =
        committed.get_avatar_inventory_expansion_slot_count();
    const int rollback_avatar_expansion_slot_count =
        rollback_state.get_avatar_inventory_expansion_slot_count();
    const bool scalar_state_matches =
        money_ == committed.money_ && coin_ == committed.coin_ &&
        pay_coin_ == committed.pay_coin_ &&
        event_coin_ == committed.event_coin_ &&
        reset_state_014_ == committed.reset_state_014_ &&
        inventory_capacity_ == committed.inventory_capacity_ &&
        live_avatar_expansion_slot_count >= 0 &&
        live_avatar_expansion_slot_count ==
            committed_avatar_expansion_slot_count &&
        rollback_avatar_expansion_slot_count >= 0;
    const bool item_state_matches =
        memcmp(equipment_items_,
               committed.equipment_items_,
               sizeof(equipment_items_)) == 0 &&
        memcmp(stackable_items_,
               committed.stackable_items_,
               oldsrv::config::kMainInventoryItemCount *
                   sizeof(*stackable_items_)) == 0 &&
        memcmp(avatar_items_,
               committed.avatar_items_,
               oldsrv::config::kAvatarInventoryItemCount *
                   sizeof(*avatar_items_)) == 0 &&
        memcmp(creature_items_,
               committed.creature_items_,
               oldsrv::config::kCreatureInventoryItemCount *
                   sizeof(*creature_items_)) == 0;
    const bool avatar_manager_state_matches =
        avatar_item_manager_.transaction_state_equals(
            committed.avatar_item_manager_) &&
        replaced_avatar_manager.transaction_state_equals(
            rollback_state.avatar_item_manager_);
    if (!scalar_state_matches || !item_state_matches ||
        !avatar_manager_state_matches ||
        !set_avatar_inventory_expansion_slot_count(
            rollback_avatar_expansion_slot_count)) {
        return false;
    }

    // No allocation occurs after the committed-state CAS.  This restores the
    // exact original Avatar_Item pool pointers retained by the reversible
    // commit token, not merely equivalent clones.
    avatar_item_manager_.swap_transaction_state(replaced_avatar_manager);
    money_ = rollback_state.money_;
    coin_ = rollback_state.coin_;
    pay_coin_ = rollback_state.pay_coin_;
    event_coin_ = rollback_state.event_coin_;
    reset_state_014_ = rollback_state.reset_state_014_;
    inventory_capacity_ = rollback_state.inventory_capacity_;
    memcpy(equipment_items_,
           rollback_state.equipment_items_,
           sizeof(equipment_items_));
    memcpy(stackable_items_,
           rollback_state.stackable_items_,
           oldsrv::config::kMainInventoryItemCount *
               sizeof(*stackable_items_));
    memcpy(avatar_items_,
           rollback_state.avatar_items_,
           oldsrv::config::kAvatarInventoryItemCount *
               sizeof(*avatar_items_));
    memcpy(creature_items_,
           rollback_state.creature_items_,
           oldsrv::config::kCreatureInventoryItemCount *
               sizeof(*creature_items_));
    creature_manager_.SetUser(parent_);
    return true;
}

bool CInventory::prepare_avatar_transaction_token(
    WongWork::CAvatarItemMgr& committed_avatar_token) const {
    // This is the final fallible ownership preparation for a detached
    // transaction.  Both participant tokens are built before either live
    // inventory publishes, so the commit/rollback boundary stays allocation
    // free while retaining an exact semantic CAS image of the staged graph.
    return committed_avatar_token.copy_transaction_state_from(
        avatar_item_manager_);
}


bool CInventory::commit_prepared_transaction_state(
    const CInventory& expected,
    CInventory& desired,
    const WongWork::CAvatarItemMgr& committed_avatar_token,
    WongWork::CAvatarItemMgr& replaced_avatar_manager) {
  if (parent_ && parent_->getCurCharacInvenR() == this && desired.money_ != money_ &&
      !carry_gold::CanMutateWallet(parent_)) {
    return false;
  }
  if (!stackable_items_ || !avatar_items_ || !creature_items_ || !expected.stackable_items_ ||
      !expected.avatar_items_ || !expected.creature_items_ || !desired.stackable_items_ ||
      !desired.avatar_items_ || !desired.creature_items_) {
    return false;
  }

  const int live_avatar_expansion_slot_count = get_avatar_inventory_expansion_slot_count();
  const int expected_avatar_expansion_slot_count =
      expected.get_avatar_inventory_expansion_slot_count();
  const int desired_avatar_expansion_slot_count =
      desired.get_avatar_inventory_expansion_slot_count();
  const bool scalar_state_matches =
      money_ == expected.money_ && coin_ == expected.coin_ && pay_coin_ == expected.pay_coin_ &&
      event_coin_ == expected.event_coin_ && reset_state_014_ == expected.reset_state_014_ &&
      inventory_capacity_ == expected.inventory_capacity_ &&
      live_avatar_expansion_slot_count >= 0 &&
      live_avatar_expansion_slot_count == expected_avatar_expansion_slot_count &&
      live_avatar_expansion_slot_count == desired_avatar_expansion_slot_count;
  const bool item_state_matches =
      memcmp(equipment_items_, expected.equipment_items_, sizeof(equipment_items_)) == 0 &&
      memcmp(stackable_items_,
             expected.stackable_items_,
             oldsrv::config::kMainInventoryItemCount * sizeof(*stackable_items_)) == 0 &&
      memcmp(avatar_items_,
             expected.avatar_items_,
             oldsrv::config::kAvatarInventoryItemCount * sizeof(*avatar_items_)) == 0 &&
      memcmp(creature_items_,
             expected.creature_items_,
             oldsrv::config::kCreatureInventoryItemCount * sizeof(*creature_items_)) == 0;
  const bool avatar_manager_state_matches =
      avatar_item_manager_.transaction_state_equals(expected.avatar_item_manager_) &&
      committed_avatar_token.transaction_state_equals(desired.avatar_item_manager_);
  if (!scalar_state_matches || !item_state_matches || !avatar_manager_state_matches) {
    return false;
  }

  // Move, do not clone: all allocations were completed while building the
  // detached desired state, before either participant packet was encoded.
  avatar_item_manager_.swap_transaction_state(replaced_avatar_manager);
  avatar_item_manager_.swap_transaction_state(desired.avatar_item_manager_);
  money_ = desired.money_;
  coin_ = desired.coin_;
  pay_coin_ = desired.pay_coin_;
  event_coin_ = desired.event_coin_;
  reset_state_014_ = desired.reset_state_014_;
  inventory_capacity_ = desired.inventory_capacity_;
  memcpy(equipment_items_, desired.equipment_items_, sizeof(equipment_items_));
  memcpy(stackable_items_,
         desired.stackable_items_,
         oldsrv::config::kMainInventoryItemCount * sizeof(*stackable_items_));
  memcpy(avatar_items_,
         desired.avatar_items_,
         oldsrv::config::kAvatarInventoryItemCount * sizeof(*avatar_items_));
  memcpy(creature_items_,
         desired.creature_items_,
         oldsrv::config::kCreatureInventoryItemCount * sizeof(*creature_items_));
  creature_manager_.SetUser(parent_);
  return true;
}


bool CInventory::rollback_prepared_transaction_state(
    CInventory& committed,
    const CInventory& rollback_state,
    const WongWork::CAvatarItemMgr& committed_avatar_token,
    WongWork::CAvatarItemMgr& replaced_avatar_manager) {
    if (!stackable_items_ || !avatar_items_ || !creature_items_ ||
        !committed.stackable_items_ || !committed.avatar_items_ ||
        !committed.creature_items_ || !rollback_state.stackable_items_ ||
        !rollback_state.avatar_items_ || !rollback_state.creature_items_) {
        return false;
    }

    const int live_avatar_expansion_slot_count =
        get_avatar_inventory_expansion_slot_count();
    const bool scalar_state_matches =
        money_ == committed.money_ && coin_ == committed.coin_ &&
        pay_coin_ == committed.pay_coin_ &&
        event_coin_ == committed.event_coin_ &&
        reset_state_014_ == committed.reset_state_014_ &&
        inventory_capacity_ == committed.inventory_capacity_ &&
        live_avatar_expansion_slot_count >= 0 &&
        live_avatar_expansion_slot_count ==
            committed.get_avatar_inventory_expansion_slot_count() &&
        live_avatar_expansion_slot_count ==
            rollback_state.get_avatar_inventory_expansion_slot_count();
    const bool item_state_matches =
        memcmp(equipment_items_,
               committed.equipment_items_,
               sizeof(equipment_items_)) == 0 &&
        memcmp(stackable_items_,
               committed.stackable_items_,
               oldsrv::config::kMainInventoryItemCount *
                   sizeof(*stackable_items_)) == 0 &&
        memcmp(avatar_items_,
               committed.avatar_items_,
               oldsrv::config::kAvatarInventoryItemCount *
                   sizeof(*avatar_items_)) == 0 &&
        memcmp(creature_items_,
               committed.creature_items_,
               oldsrv::config::kCreatureInventoryItemCount *
                   sizeof(*creature_items_)) == 0;
    const bool avatar_manager_state_matches =
        avatar_item_manager_.transaction_state_equals(
            committed_avatar_token) &&
        replaced_avatar_manager.transaction_state_equals(
            rollback_state.avatar_item_manager_);
    if (!scalar_state_matches || !item_state_matches ||
        !avatar_manager_state_matches) {
        return false;
    }

    // `committed` deliberately owns an empty manager after the prepared
    // commit.  The independent token above proves that the live staged graph
    // has not drifted; committed then receives that graph while the retained
    // original is restored, keeping the pair rollback allocation-free.
    avatar_item_manager_.swap_transaction_state(
        committed.avatar_item_manager_);
    avatar_item_manager_.swap_transaction_state(replaced_avatar_manager);
    money_ = rollback_state.money_;
    coin_ = rollback_state.coin_;
    pay_coin_ = rollback_state.pay_coin_;
    event_coin_ = rollback_state.event_coin_;
    reset_state_014_ = rollback_state.reset_state_014_;
    inventory_capacity_ = rollback_state.inventory_capacity_;
    memcpy(equipment_items_,
           rollback_state.equipment_items_,
           sizeof(equipment_items_));
    memcpy(stackable_items_,
           rollback_state.stackable_items_,
           oldsrv::config::kMainInventoryItemCount *
               sizeof(*stackable_items_));
    memcpy(avatar_items_,
           rollback_state.avatar_items_,
           oldsrv::config::kAvatarInventoryItemCount * sizeof(*avatar_items_));
    memcpy(creature_items_,
           rollback_state.creature_items_,
           oldsrv::config::kCreatureInventoryItemCount *
               sizeof(*creature_items_));
    creature_manager_.SetUser(parent_);
    return true;
}

bool CInventory::transaction_state_equals(const CInventory& state) const {
    if (!stackable_items_ || !avatar_items_ || !creature_items_ ||
        !state.stackable_items_ || !state.avatar_items_ ||
        !state.creature_items_) {
        return false;
    }

    const int live_avatar_expansion_slot_count =
        get_avatar_inventory_expansion_slot_count();
    const int state_avatar_expansion_slot_count =
        state.get_avatar_inventory_expansion_slot_count();
    return money_ == state.money_ && coin_ == state.coin_ &&
           pay_coin_ == state.pay_coin_ &&
           event_coin_ == state.event_coin_ &&
           reset_state_014_ == state.reset_state_014_ &&
           inventory_capacity_ == state.inventory_capacity_ &&
           live_avatar_expansion_slot_count >= 0 &&
           live_avatar_expansion_slot_count ==
               state_avatar_expansion_slot_count &&
           memcmp(equipment_items_,
                  state.equipment_items_,
                  sizeof(equipment_items_)) == 0 &&
           memcmp(stackable_items_,
                  state.stackable_items_,
                  oldsrv::config::kMainInventoryItemCount *
                      sizeof(*stackable_items_)) == 0 &&
           memcmp(avatar_items_,
                  state.avatar_items_,
                  oldsrv::config::kAvatarInventoryItemCount *
                      sizeof(*avatar_items_)) == 0 &&
           memcmp(creature_items_,
                  state.creature_items_,
                  oldsrv::config::kCreatureInventoryItemCount *
                      sizeof(*creature_items_)) == 0 &&
           avatar_item_manager_.transaction_state_equals(
               state.avatar_item_manager_);
}

// IDA_EA: 0x86949C6
// IDA_NAME: _ZN6CCargo18SetInventoryMemoryEP15InventoryMemory
// DEMANGLED: CCargo::SetInventoryMemory(InventoryMemory *)
void* CCargo::SetInventoryMemory(InventoryMemory* memory) {
    cargo_ = memory->cargo_items;
    return this;
}

// IDA_EA: 0x822D3B8
// IDA_NAME: _ZN15InventoryMemoryC2Ev
// DEMANGLED: InventoryMemory::InventoryMemory(void)
InventoryMemory::InventoryMemory() {
    // The member-array construction that precedes this body emits the target
    // order: 352 inventory, 105 avatar, 242 creature, then 152 cargo records.
    // The original constructor next invokes reset().
    reset();
}

// IDA_EA: 0x822D472
// IDA_NAME: _ZN15InventoryMemory5resetEv
// DEMANGLED: InventoryMemory::reset(void)
void* InventoryMemory::reset() {
    memset(inventory_items, 0, sizeof(inventory_items));
    memset(avatar_items, 0, sizeof(avatar_items));
    memset(creature_items, 0, sizeof(creature_items));
    return memset(cargo_items, 0, sizeof(cargo_items));
}
