#ifndef OLDSRV_CARRIER_ENTRY_QUOTA_H_
#define OLDSRV_CARRIER_ENTRY_QUOTA_H_

#include <stdint.h>
class CUser;
class CParty;

namespace carrier_entry_quota {
// Independent per-character journal for CN carrier and GothLoli dungeons.
// Legacy count owners and their fixed load/save payloads are not extended.
bool IsManaged(int dungeon_index);
void Load(CUser* user);
void ResetUser(CUser* user);
bool GetRemaining(CUser* user, int dungeon_index, int* maximum, int* remaining);
bool CanEnter(CUser* user, int dungeon_index);
void BeginRun(CParty* party);
// 1 = committed/already committed or not managed, 0 = waiting, -1 = failed.
int GateFirstRoom(CParty* party, CUser* user);
void CancelPending(CParty* party);
}
#endif
