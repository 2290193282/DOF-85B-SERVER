#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PARTY_FORMATION_RUNTIME_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_PARTY_FORMATION_RUNTIME_H_

class CParty;
class CUser;

namespace raid {
struct RaidRuntimeSnapshot;

// Main game-dispatch thread only. Raid rows, not account/UID ordering, own
// the physical four-player party order and its first-slot leader.
bool EnsureRaidPartyFormation(const RaidRuntimeSnapshot& snapshot);
bool ValidateRaidPartyFormation(const RaidRuntimeSnapshot& snapshot);
bool EnsureRaidPartyForEntry(CUser* user);

// Also used by in-dungeon events: permits native empty seats after a member
// disconnects, but never mixes groups or omits another online group member.
bool IsRaidPartyFormationConsistent(CParty* party,
                                    const RaidRuntimeSnapshot& snapshot);
}  // namespace raid

#endif
