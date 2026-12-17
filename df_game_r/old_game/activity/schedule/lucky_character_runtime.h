#ifndef OLDSRV_LUCKY_CHARACTER_RUNTIME_H_
#define OLDSRV_LUCKY_CHARACTER_RUNTIME_H_

#include <stdint.h>

class CUser;
class CParty;
namespace lucky_character_db { struct Result; }

// The CN ACTIVATE_CHARACTER system. Benefits come from the current PVF;
// eligibility comes from an asynchronously loaded database schedule.
namespace lucky_character {
bool LoadConfig();
void Tick(uint64_t now);
void ApplySnapshot(const lucky_character_db::Result& result);
void BeginSession(CUser* user);
void ResetSession(CUser* user);
void SendCharacterSelection(CUser* user);
void SendWorldState(CUser* user);
// Called immediately before an already scheduled native NOTI19.
void SendStateBeforeSkills(CUser* user);
// After a successful advancement response, rebuild new skills even when the
// selected job mask itself has not changed.
void RefreshSkills(CUser* user);

bool IsEligible(CUser* user);
int MonsterExpBonusPercent(CUser* user);
int QuestExpBonusPercent(CUser* user);
// Personal 15 plus party 10 once, never once per eligible teammate.
int ClearExpBonusPercent(CUser* user, const CParty* party);
int UniqueDropBonusPercent(CUser* user);
// Total fatigue consumption percentage (200 = 2x), not an additive bonus.
int FatigueRatePercent(CUser* user);
// Independent free-burning choice for this selected-character session.
// 0 leaves the legacy service untouched, 100 overrides it off, 200 is on.
int FatigueOverridePercent(CUser* user);
bool HandleFatigueToggle(CUser* user, bool enabled);
}  // namespace lucky_character

#endif
