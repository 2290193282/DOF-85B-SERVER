#include "old_game/progression/quest/quest_skill_value_types.h"
#include "old_game/player/core/cuser.h"

#include <cstring>

// IDA_EA: 0x865459A
// IDA_NAME: _ZN5CUser21get_skill_command_bufEv
// DEMANGLED: CUser::get_skill_command_buf(void)
// Active reconstructed-tree ABI: _ZN5CUser21get_skill_command_bufEv.
void* CUser::get_skill_command_buf() {
    if (!getSkillCommand()) {
        return 0;
    }
    // The autosave path and GetSkill snapshot must use the same persistent
    // codec. Clear the full table so reset/default commands cannot revive a
    // stale trailing record from an earlier save.
    std::memset(skill_commands_, 0, sizeof(skill_commands_));
    static_cast<const CUser*>(this)->get_skill_command_buf(skill_commands_);
    return skill_commands_;
}
