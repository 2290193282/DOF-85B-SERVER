#ifndef OLDSRV_LINKED_DUNGEON_RUNTIME_H_
#define OLDSRV_LINKED_DUNGEON_RUNTIME_H_

class CParty;
class CUser;

namespace linked_dungeon {
// Session-only continuation of a completed PVF-linked run. No quest flags,
// stored character data, synthetic dungeon clears or client patches.
void ResetParty(CParty* party);
void PublishOnClear(CParty* party);
bool PrepareSelection(CUser* manager);
void AbortPreparedSelection(CUser* manager);
bool IsAuthorizedSelection(CUser* manager, int dungeon, int difficulty,
                           int selection_mode, int instance_mode);
void OnSelectionComplete(CParty* party);
bool KeepPartyForContinuation(CParty* party, CUser* manager, int command);
// Only offers are logged; unrelated result-menu traffic remains untouched.
void LogEplpRequest(CParty* party, CUser* manager, int request, int command);
bool MarkContinuation(CParty* party, CUser* manager, int command);
// Original ReturnToVillage calls ResetParty; it carries only an authorized
// pending offer across the town transition, including solo party destruction.
// The native client then sends CMD15/CMD16 after NOTI23.  Bind the short-lived
// town token only for that exact CMD16 target and original member cohort.
void AttachForNativeSelection(CUser* manager, int dungeon, int difficulty,
                              int selection_mode, int instance_mode);
}
#endif
