#ifndef OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_TOWN_RUNTIME_H_
#define OLDSRV_OLD_GAME_DUNGEON_RAID_RAID_TOWN_RUNTIME_H_

class Area;
class CUser;
class PacketGuard;

// Actor visibility for BattleShip_Raid's PVF waiting room (town 19, area 2).
// Raid directory/topology broadcasts are deliberately not scoped here.
namespace raid_town {
bool IsPrivateArea(int village, int area);
bool CanEnter(CUser* user, int village, int area);
bool CanSee(CUser* subject, CUser* recipient);
void Broadcast(Area* area, CUser* subject, PacketGuard& packet);
bool PrepareInsert(CUser* user);
// Called after topology commits, never while RaidManager's mutex is held.
void Reconcile(CUser* excluded_user = 0);
}  // namespace raid_town

#endif
