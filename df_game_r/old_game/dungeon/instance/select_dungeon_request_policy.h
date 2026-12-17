#ifndef DNF_DF_GAME_R_OLD_GAME_DUNGEON_INSTANCE_SELECT_DUNGEON_REQUEST_POLICY_H_
#define DNF_DF_GAME_R_OLD_GAME_DUNGEON_INSTANCE_SELECT_DUNGEON_REQUEST_POLICY_H_

namespace select_dungeon_request_policy {

enum SelectionMode {
    kHellPartySelectionMode = 3,
    kAdvanceAltarSelectionMode = 4
};

// The DNF12 client uses mode 3 for an explicit Hell Party selection.  The
// game runtime's downstream dungeon type value for that business mode is 1.
bool IsHellPartySelectionMode(int selection_mode);
// CN12 live request evidence: guardian-altar state 13 uses mode 3, which
// means Hell Party only in ordinary party state 5. Keep the previously
// accepted altar mode 4 scoped to the same state/family checks.
bool IsAdvanceAltarSelectionModeForState(int selection_mode, int user_state);
bool IsValidHellPartyDifficultyFlag(unsigned int difficulty_flag);
int ResolveDungeonType(int selection_mode);

// The last CMD16 byte is an independent Hell Party difficulty flag when the
// selection mode is 3.  In ordinary mode it is the supported instance/
// practice-dungeon mode stored by CBattle_Field; it is not a hack signal.
int ResolveInstanceDungeonMode(int selection_mode, int trailing_mode_value);

}  // namespace select_dungeon_request_policy

#endif  // DNF_DF_GAME_R_OLD_GAME_DUNGEON_INSTANCE_SELECT_DUNGEON_REQUEST_POLICY_H_
