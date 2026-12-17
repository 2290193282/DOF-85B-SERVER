#include "old_game/social/party/party.h"
#include "old_game/social/party/peer_party_protocol.h"

#include "old_game/player/core/cuser.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

// IDA_EA: 0x859CEA2
// IDA_NAME: _ZN6CParty17send_party_ipinfoEv
// DEMANGLED: CParty::send_party_ipinfo(void)
void CParty::send_party_ipinfo() {
    PacketGuard packet;
    packet.put_header(0, ENUM_NOTIPACKET_USER_UDP_IP_PORT);
    packet.put_byte(get_member_count());

    for (int seat = 0; seat <= 3; ++seat) {
        if (_checkValidUser(seat)) {
            CUser* const user = members_[seat].user;
            peer_party_protocol::AppendUserUdpEndpoint(packet, user);
        }
    }

    packet.finalize(true);
    send_to_party(packet);
}
