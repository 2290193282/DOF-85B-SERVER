#include "old_game/gm/player/game_master_character.h"

#include "old_game/player/core/cuser.h"
#include "old_game/player/session/client_basic_notification_protocol.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/PacketHeader.h"
#include "infra/network/packet/packet_guard.h"

#include <cstring>


// IDA_EA: 0x84B42B6
// IDA_NAME: _ZN20CGameMasterCharacter15sendServerStateEP5CUserPKc
// DEMANGLED: CGameMasterCharacter::sendServerState(CUser *,char const*)
void CGameMasterCharacter::sendServerState(CUser* user, const char* state) {
    (void)user;
    (void)state;
}

// IDA_EA: 0x84B4426
// IDA_NAME: _ZN20CGameMasterCharacterC2Ev
// DEMANGLED: CGameMasterCharacter::CGameMasterCharacter(void)
CGameMasterCharacter::CGameMasterCharacter() {}

// IDA_EA: 0x84B4330
// IDA_NAME: _ZN32CGameMasterCharacterItemDropRate15sendServerStateEP5CUserPKc
// DEMANGLED: CGameMasterCharacterItemDropRate::sendServerState(CUser *,char const*)
void CGameMasterCharacterItemDropRate::sendServerState(CUser* user,
                                                       const char* state) {
    PacketGuard packet;
    const int state_len = static_cast<int>(std::strlen(state));
    if (client_basic_notification_protocol::BuildMessageNotification(
            *packet.get(),
            0u,
            0u,
            0u,
            state,
            static_cast<size_t>(state_len))) {
        user->Send(packet);
    }
}

// IDA_EA: 0x84B4434
// IDA_NAME: _ZN32CGameMasterCharacterItemDropRateC2Ev
// DEMANGLED: CGameMasterCharacterItemDropRate::CGameMasterCharacterItemDropRate(void)
CGameMasterCharacterItemDropRate::CGameMasterCharacterItemDropRate()
    : CGameMasterCharacter() {}
