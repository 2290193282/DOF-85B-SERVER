#ifndef OLDSRV_OLD_GAME_DUNGEON_TOWER_TOWER_QUICKSLOT_RUNTIME_H_
#define OLDSRV_OLD_GAME_DUNGEON_TOWER_TOWER_QUICKSLOT_RUNTIME_H_

#include <stddef.h>
#include <stdint.h>

class CUser;
class CInventory;
struct Inven_Item;

namespace WongWork {
class CDeathTower;
}

namespace tower_quickslot {

// Start only after the real limit1 tower is state2 and owns this state10 user.
// Repeated Begin on the same binding never replaces the original six records.
bool Begin(CUser* user, WongWork::CDeathTower* expected_tower);
uint64_t Epoch(CUser* user);
bool End(CUser* user, uint64_t expected_epoch);
// Must run before current-character/UID/inventory identity changes or teardown.
bool RestoreBeforeCharacterChange(CUser* user);

// Call on the already copied primary inventory array; never pass live storage.
// False means the actor/snapshot identity is stale or the projection is unsafe.
bool ProjectSavedQuickSlots(CUser* user,
                            const CInventory* source_inventory,
                            int server_group,
                            uint32_t character,
                            Inven_Item* copied_main,
                            size_t item_count);

bool IsActive(const CUser* user);
bool NormalizeSpace(CUser* user, int wire_space, int slot, int* canonical_space);
// Only the frozen current-PVF tower instant-waste prototypes 6516..6525.
// Empty, material6515, generic-waste6600 and ordinary consumables are rejected.
bool IsAllowedItem(const CUser* user, const Inven_Item& item);

class ScopedUseReply {
public:
  ScopedUseReply(CUser* user, int slot, int wire_space);
  ~ScopedUseReply();

private:
  ScopedUseReply(const ScopedUseReply&);
  ScopedUseReply& operator=(const ScopedUseReply&);
  friend int ReplyItemSpace(CUser*, int);
  ScopedUseReply* previous_;
  CUser* user_;
  uint64_t epoch_;
  int slot_;
  bool enabled_;
};

// Preserve the original CMD44 reply space only within its validated request.
int ReplyItemSpace(CUser* user, int canonical_space);

class ScopedInsertContext {
public:
  explicit ScopedInsertContext(CUser* recipient);
  ~ScopedInsertContext();

private:
  ScopedInsertContext(const ScopedInsertContext&);
  ScopedInsertContext& operator=(const ScopedInsertContext&);
  friend bool AllowAutomaticQuickSlot(CUser*, const Inven_Item&);
  ScopedInsertContext* previous_;
  CUser* user_;
  const CInventory* inventory_;
  int uid_, group_;
  uint32_t unique_, account_, character_;
  uint64_t epoch_;
  bool valid_;
};

// The actual inventory parent takes precedence over any preview context.
// Detached parent0 previews must scope their real recipient at the call site.
bool AllowAutomaticQuickSlot(CUser* parent, const Inven_Item& item);

} // namespace tower_quickslot

#endif // OLDSRV_OLD_GAME_DUNGEON_TOWER_TOWER_QUICKSLOT_RUNTIME_H_
