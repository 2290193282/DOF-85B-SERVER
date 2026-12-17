#ifndef OLDSRV_OLD_GAME_APPEARANCE_PET_CREATURE_FILLPOINT_RUNTIME_H_
#define OLDSRV_OLD_GAME_APPEARANCE_PET_CREATURE_FILLPOINT_RUNTIME_H_

#include <stdint.h>

class CUser;
struct CreatureScript;

namespace CreatureFillPoint {

// Server-owned projection of a general creature skill.  The client sends
// only fill_point, so the formal owner keeps the skill id for evidence and
// rejects ambiguous/missing script records instead of trusting that value.
struct SkillConfig {
    SkillConfig();

    int skill_id;
    int fill_point;
    int recovery_time_ms;
    int learn_skill_level;
};

// Called by CCreatureScriptMgr while the authoritative PVF container is
// loaded.  This sidecar deliberately does not consume restored ABI storage.
void ResetScriptCache();
bool RegisterCreatureScript(int item_id, const CreatureScript& script);
bool ResolveGeneralSkill(int item_id,
                         uint32_t requested_fill_point,
                         int creature_level,
                         SkillConfig& config);

// CMD549 has no skill id or active-creature uid on the wire.  A pending
// reservation prevents duplicate dispatch on the same user while keeping the
// committed timestamp separate until the stomach mutation is accepted.
bool BeginCooldown(CUser* user,
                   int charac_no,
                   int creature_uid,
                   int recovery_time_ms,
                   uint32_t now_tick);
void CommitCooldown(CUser* user,
                    int charac_no,
                    int creature_uid,
                    uint32_t now_tick);
void CancelCooldown(CUser* user,
                    int charac_no,
                    int creature_uid,
                    uint32_t now_tick);
void ClearCooldown(CUser* user);

}  // namespace CreatureFillPoint

#endif  // OLDSRV_OLD_GAME_APPEARANCE_PET_CREATURE_FILLPOINT_RUNTIME_H_
