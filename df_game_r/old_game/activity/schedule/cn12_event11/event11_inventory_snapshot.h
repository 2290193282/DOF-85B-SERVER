#ifndef CN12_EVENT11_INVENTORY_SNAPSHOT_H
#define CN12_EVENT11_INVENTORY_SNAPSHOT_H
#include <stdint.h>

class CUser;
class CInventory;

namespace event11_inventory_snapshot {
typedef bool (*LockOwner)(CUser*);

// Register only during bootstrap, before workers start. An existing owner
// cannot be replaced. Callers must prove ownership of the current session lock.
bool RegisterOwner(int event_id, LockOwner owner);

// Issues one thread-local, identity-bound permit around one native serializer
// call. The user remains locked throughout; this does not expose an unlock gap.
int Save(CUser* user, int event_id);
bool ConsumeSavePermit(CUser* user);

// Same main-inventory projection as the ordinary save (KC/FP/rental filtering).
bool Hash(CUser& user, const CInventory& inventory, uint8_t output[32]);
}
#endif
