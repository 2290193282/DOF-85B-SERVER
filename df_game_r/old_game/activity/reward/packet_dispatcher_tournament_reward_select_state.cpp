#include "old_game/activity/reward/packet_dispatcher_tournament_reward_select_state.h"
#include "infra/network/packet/PacketEnum.h"

#include "old_game/activity/reward/tournament_reward_protocol.h"
#include "old_game/activity/reward/tournament_reward_selection_state.h"
#include "common/manager/game_manager.h"
#include "common/manager/global_lifecycle.h"
#include "common/manager/global_tools.h"
#include "old_game/social/party/party.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/packet_guard.h"
#include "infra/network/packet/packet_buf.h"

namespace {

const char kProcessSignature[] =
    "virtual int Dispatcher_TournamentRewardSelectState::process(CUser*, MSG_BASE&, ParamBase&)";

}  // namespace

// IDA_EA: 0x81DFC98
// IDA_NAME: _ZN38Dispatcher_TournamentRewardSelectState4readER9PacketBufR8MSG_BASE
// DEMANGLED: Dispatcher_TournamentRewardSelectState::read(PacketBuf &,MSG_BASE &)
int Dispatcher_TournamentRewardSelectState::read(PacketBuf& packet,
                                                  MSG_BASE&) {
    // The target event writer has no packet-specific request body.
    return tournament_reward::IsExactEmptySelectionStateRequest(packet) ? 0
                                                                         : 1;
}

// IDA_EA: 0x81DFCA2
// IDA_NAME: _ZN38Dispatcher_TournamentRewardSelectState7processEP5CUserR8MSG_BASER9ParamBase
// DEMANGLED: Dispatcher_TournamentRewardSelectState::process(CUser *,MSG_BASE &,ParamBase &)
int Dispatcher_TournamentRewardSelectState::process(CUser* user,
                                                     MSG_BASE& message,
                                                     ParamBase& param) {
    stTournamentRewardSelectState& result =
        static_cast<stTournamentRewardSelectState&>(param);
    result.error_code = check_error(user, message);
    if (result.error_code > 0) {
        return 0;
    }
    if (result.error_code < 0) {
        return LineFunc(21167, kProcessSignature, result.error_code, 0);
    }

    const int party_index = user->GetPartyIndex();
    if (G_CGameManager()->GetParty(party_index)) {
        return 0;
    }
    return LineFunc(21172, kProcessSignature, 0, user->get_acc_id());
}

// IDA_EA: 0x81DFD74
// IDA_NAME: _ZN38Dispatcher_TournamentRewardSelectState4sendEP5CUserR9ParamBase
// DEMANGLED: Dispatcher_TournamentRewardSelectState::send(CUser *,ParamBase &)
void Dispatcher_TournamentRewardSelectState::send(CUser* user,
                                                  ParamBase& param) {
    const stTournamentRewardSelectState& result =
        static_cast<const stTournamentRewardSelectState&>(param);
    PacketGuard packet;
    packet.clear();
    packet.put_header(1, ENUM_CMDPACKET_TOURNAMENT_REWARD_SELECT_STATE);
    if (result.error_code != 0) {
        return;
    }

    packet.put_byte(1);
    CParty* const party = G_CGameManager()->GetParty(user->GetPartyIndex());
    if (!party) {
        return;
    }

    if (!tournament_reward::AppendSelectionStateForParty(packet, *party)) {
        return;
    }
    packet.finalize(true);
    party->send_to_party(packet);
    party->SetTournamentDungeonClearState(2);
    party->InsertTournamentDungeonTimer(
        TIMER_MESSAGE_TOURNAMENT_DUNGEON_CLEAR_STATE_SELECT);
}

// IDA_EA: 0x81DFF32
// IDA_NAME: _ZN38Dispatcher_TournamentRewardSelectState11check_errorEP5CUserR8MSG_BASE
// DEMANGLED: Dispatcher_TournamentRewardSelectState::check_error(CUser *,MSG_BASE &)
int Dispatcher_TournamentRewardSelectState::check_error(CUser* user,
                                                         MSG_BASE&) {
    if (!user) {
        return -1;
    }
    if (user->get_state() != 5) {
        return 0x7fffffff;
    }
    CParty* const party = G_CGameManager()->GetParty(user->GetPartyIndex());
    if (!party) {
        return -1;
    }
    if (party->GetTournamentDungeonClearState() != 1) {
        return 0x7fffffff;
    }
    return party->CheckRecvFromAllMember(user) == 1 ? 0 : 0x7fffffff;
}

// IDA_EA: 0x82443A4
// IDA_NAME: _ZN38Dispatcher_TournamentRewardSelectStateD2Ev
// IDA_EA: 0x82443D4
// IDA_NAME: _ZN38Dispatcher_TournamentRewardSelectStateD0Ev
// DEMANGLED: Dispatcher_TournamentRewardSelectState::~Dispatcher_TournamentRewardSelectState()
Dispatcher_TournamentRewardSelectState::~Dispatcher_TournamentRewardSelectState() {}

// IDA_EA: 0x8597B0A
// IDA_NAME: _ZN38Dispatcher_TournamentRewardSelectStateC2Ev
// DEMANGLED: Dispatcher_TournamentRewardSelectState::Dispatcher_TournamentRewardSelectState(void)
Dispatcher_TournamentRewardSelectState::Dispatcher_TournamentRewardSelectState()
    : IPacketDispatcher<MSG_BASE,
                        stTournamentRewardSelectState,
                        static_cast<ch_state>(0)>() {}
