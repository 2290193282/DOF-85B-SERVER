#include "old_game/dungeon/instance/select_dungeon_request_policy.h"

namespace select_dungeon_request_policy {

bool IsHellPartySelectionMode(int selection_mode) {
    return selection_mode == kHellPartySelectionMode;
}

bool IsAdvanceAltarSelectionModeForState(int selection_mode, int user_state) {
    return user_state == 13 &&
           (selection_mode == kHellPartySelectionMode ||
            selection_mode == kAdvanceAltarSelectionMode);
}

bool IsValidHellPartyDifficultyFlag(unsigned int difficulty_flag) {
    return difficulty_flag <= 1u;
}

int ResolveDungeonType(int selection_mode) {
    return IsHellPartySelectionMode(selection_mode) ? 1 : selection_mode;
}

int ResolveInstanceDungeonMode(int selection_mode, int trailing_mode_value) {
    return IsHellPartySelectionMode(selection_mode) ? 0 : trailing_mode_value;
}

}  // namespace select_dungeon_request_policy
