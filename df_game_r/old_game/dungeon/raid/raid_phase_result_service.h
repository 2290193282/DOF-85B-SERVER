#ifndef OLDSRV_RAID_PHASE_RESULT_SERVICE_H_
#define OLDSRV_RAID_PHASE_RESULT_SERVICE_H_

#include <stdint.h>
#include "old_game/dungeon/raid/raid_phase_reward_delivery.h"
class CParty;
class CUser;
namespace raid {
void OnPhaseRewardReserved(const raid_phase_reward_delivery::Message& plan);
struct RaidRuntimeSnapshot;
struct RaidPhaseRuntimeSnapshot;
void RecordRaidPhaseClear(CParty* party, const RaidRuntimeSnapshot& raid,
                          const RaidPhaseRuntimeSnapshot& before);
void RecordRaidPhaseDeath(CParty* party, CUser* user);
void ProcessRaidPhaseResult(const RaidRuntimeSnapshot& raid,
                            const RaidPhaseRuntimeSnapshot& phase, uint64_t now);
bool IsRaidPhaseResultComplete(int32_t raid_id, int32_t phase_index);
bool HandleRaidRewardSelection(CUser* user, uint8_t operation, uint8_t card);
bool HandleRaidResultMovie(CUser* user, uint8_t state);
void ReplayRaidPhaseResult(CUser* user);
// Keeps already-frozen grants retrying even if the Raid has since dissolved.
void TickRaidPhaseDeliveries(uint64_t now);
}  // namespace raid
#endif
