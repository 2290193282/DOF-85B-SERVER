#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PROGRESS_SERVICE_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PROGRESS_SERVICE_H_

class CParty;
class CUser;

namespace raid {

// Party settlement hook: reports a cleared Raid dungeon into the owning
// Raid's phase runtime (completed-clear increment and PVF threshold). True
// means a real Raid clear was accepted: finish party bookkeeping immediately
// without scheduling the ordinary cards the native Raid client skips.
bool OnPartyDungeonResult(CParty* party, int dungeon_index, bool cleared);

// Called only for a PVF raid dungeon; every current party member must belong
// to the same started Raid and the requested map must still be open.
bool CanPartyEnterDungeon(CParty* party, int dungeon_index);
bool HandleRaidEnergySymbol(CUser* user, int symbol, int amount, unsigned char operation);

// Periodic driver for every started Raid phase runtime: advances PVF timers
// and reserved dungeon states to now and publishes only the status-board
// delta (changed dungeon states via NOTI585, changed symbols via NOTI582,
// timer projection via NOTI595/596) to every member.  A stable revision
// publishes nothing, so the tick never retriggers the client's movie widget.
void OnRaidPhaseTick();

}  // namespace raid

#endif  // OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PROGRESS_SERVICE_H_
