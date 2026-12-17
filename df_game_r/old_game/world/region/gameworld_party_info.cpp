#include "old_game/world/region/game_world.h"

#include "common/manager/data_manager.h"
#include "common/manager/global_lifecycle.h"
#include "old_game/social/party/party.h"
#include "old_game/social/party/peer_party_protocol.h"
#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

#include <stdint.h>


// IDA_EA: 0x86C878A
// IDA_NAME: _ZN9GameWorld22send_party_info_to_allEP6CPartyi
// DEMANGLED: GameWorld::send_party_info_to_all(CParty *,int)
void GameWorld::send_party_info_to_all(CParty* party, int info_type) {
    if (!party) return;
    const int member_count = party->get_member_count();
    if (member_count <= 0) {
        return;
    }

    PacketGuard packet;
    if (packet.put_header(0, ENUM_NOTIPACKET_PARTY_INFO) != 1 ||
        packet.put_short(1) != 1 ||
        !peer_party_protocol::AppendPartyInfoRecord(
            packet, party, static_cast<uint8_t>(info_type))) {
        return;
    }

    if (packet.finalize(true) == 0 || !packet.is_finallized() ||
        packet.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return;
    }
    send_all(packet);
}
