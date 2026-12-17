#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_CHARM_ENERGY_POLICY_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_CHARM_ENERGY_POLICY_H_

#include <stdint.h>

namespace charm_energy {

// DNF12 [charm charging] is {maximum energy, energy added}.  The maximum
// comes from the consumable, so the essence may hold 500 on a 100-energy
// Charm.  The persisted endurance word owns current energy, not its ceiling.
inline bool PlanRecharge(uint16_t current, int prototype_maximum,
                         int maximum, int added, uint16_t* after) {
  if (!after || prototype_maximum <= 0 || prototype_maximum > 0xffff ||
      maximum <= 0 || maximum > 0xffff || added <= 0 ||
      static_cast<int>(current) >= maximum) {
    return false;
  }
  const int room = maximum - static_cast<int>(current);
  *after = static_cast<uint16_t>(current + (added < room ? added : room));
  return true;
}


inline bool PlanRoomConsumption(uint16_t current, int prototype_maximum,
                                uint16_t* after) {
  if (!after || prototype_maximum <= 0 || current == 0u) return false;
  *after = static_cast<uint16_t>(current - 1u);
  return true;
}

}  // namespace charm_energy

#endif
