#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_CHARM_ENERGY_RUNTIME_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_CHARM_ENERGY_RUNTIME_H_

#include "old_data/db/core/i_dispatcher.h"

class CUser;
class PacketBuf;

namespace charm_energy {

// Invoked once at the ordinary room-fatigue owner. Burning still calls this
// once even when its actual fatigue transaction charges two points.
void ConsumeForRoom(CUser* user);

}  // namespace charm_energy

class Dispatcher_ChargingCharmEnergy : public IDispatcher {
public:
  Dispatcher_ChargingCharmEnergy();
  virtual ~Dispatcher_ChargingCharmEnergy();
  virtual int dispatch_template(CUser* user, PacketBuf& packet);
};

#if defined(__i386__)
static_assert(sizeof(Dispatcher_ChargingCharmEnergy) == 0x04u,
              "CMD918 dispatcher must remain vptr-only");
#endif

#endif
