#include "old_game/activity/reward/tournament_reward_selection_state.h"

#include <stdint.h>

#include "infra/network/packet/interface_packet_buf.h"
#include "old_game/activity/reward/tournament_reward_protocol.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/party/party.h"

namespace tournament_reward {

bool AppendSelectionStateForParty(InterfacePacketBuf& packet, CParty& party) {
    int8_t seat_states[kSelectionStateValueCount];
    const bool tournament_victory = party.isTournamentVictory() != 0;
    for (int card_group = 0; card_group < kCardGroupCount; ++card_group) {
        const bool group_enabled = IsCardGroupEnabled(
            static_cast<uint8_t>(card_group), tournament_victory);
        for (int seat = 0; seat < kPartySeatCount; ++seat) {
            const int state_index = card_group * kPartySeatCount + seat;
            CUser* const member = party.get_user(seat);
            if (!group_enabled || !member) {
                seat_states[state_index] = kUnselectedMemberSlot;
                continue;
            }

            const unsigned short fatigue = static_cast<unsigned short>(
                member->getCurCharacTotalFatigue());
            const unsigned short maximum_fatigue = static_cast<unsigned short>(
                member->getCurCharacTotalMaxFatigue());
            seat_states[state_index] = fatigue == maximum_fatigue ? 0 : 1;
        }
    }

    return AppendSelectionStateBody(packet,
                                    seat_states,
                                    kSelectionStateValueCount);
}

}  // namespace tournament_reward
