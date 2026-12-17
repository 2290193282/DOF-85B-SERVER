#ifndef OLDSRV_CARRY_GOLD_EXPANSION_RUNTIME_H_
#define OLDSRV_CARRY_GOLD_EXPANSION_RUNTIME_H_

#include "old_data/db/core/i_dispatcher.h"
class CUser;
class PacketBuf;

namespace carry_gold {
bool HasPendingUser(int user_idx);
// An unknown bound stage must reject live wallet changes, never manufacture
// a larger cap. Detached inventory previews remain the caller's responsibility.
bool CanMutateWallet(CUser* user);
// The deferred load authorizes one full SaveInventory only. SaveInventoryOnly
// cannot consume this permit, nor can any other identity or generation.
bool ConsumeSavePermit(CUser* user, bool inventory_only = false);
void ClearLiveSidecar(CUser* user);
void LoadState(CUser* user);
void TickPendingFailures();
int LimitForUser(CUser* user, int legacy_limit);
} // namespace carry_gold

class Dispatcher_UpgradeCarryGold : public IDispatcher {
public:
  virtual int dispatch_template(CUser* user, PacketBuf& packet);
};

#endif
