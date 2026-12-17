#ifndef OLDSRV_OLD_GAME_ACTIVITY_REWARD_TOURNAMENT_REWARD_SELECTION_STATE_H_
#define OLDSRV_OLD_GAME_ACTIVITY_REWARD_TOURNAMENT_REWARD_SELECTION_STATE_H_

class CParty;
class InterfacePacketBuf;

namespace tournament_reward {

// Builds and appends the complete CMD458 success body for the party.  The
// base group is always present; the winner group is enabled only after a
// tournament victory.
bool AppendSelectionStateForParty(InterfacePacketBuf& packet, CParty& party);

}  // namespace tournament_reward

#endif  // OLDSRV_OLD_GAME_ACTIVITY_REWARD_TOURNAMENT_REWARD_SELECTION_STATE_H_
