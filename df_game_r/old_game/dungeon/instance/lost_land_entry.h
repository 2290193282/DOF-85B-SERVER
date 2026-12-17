#ifndef OLDSRV_LOST_LAND_ENTRY_H_
#define OLDSRV_LOST_LAND_ENTRY_H_

#include <stdint.h>

class CParty;
class CUser;

namespace lost_land_entry {

bool IsManaged(int dungeon_index);
void Load(CUser* user);
void ResetUser(CUser* user);
bool GetRemaining(CUser* user, int dungeon_index,
                  int* maximum, int* remaining);
bool CanEnter(CUser* user, int dungeon_index);

// The persisted used-fatigue value is the authoritative threshold source.
// Replays are idempotent because the DB row stores only one earned bonus.
void OnFatigueChanged(CUser* user, uint32_t before, uint32_t after);

void BeginRun(CParty* party);
// 1 = committed/already committed or not managed, 0 = waiting, -1 = failed.
int GateFirstRoom(CParty* party, CUser* user);
void CancelPending(CParty* party);

}  // namespace lost_land_entry

#endif  // OLDSRV_LOST_LAND_ENTRY_H_
