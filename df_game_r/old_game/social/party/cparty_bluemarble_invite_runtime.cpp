#include "old_game/social/party/party.h"
#include "old_game/player/core/cuser.h"
#include "old_game/social/party/peer_party_protocol.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_guard.h"

// IDA_EA: 0x859D4B8
// IDA_NAME: _ZN6CParty22send_invite_bluemarbleEi
// DEMANGLED: CParty::send_invite_bluemarble(int)
void CParty::send_invite_bluemarble(int unique_id) {
    PacketGuard packet;
    for (int seat = 0; seat <= 3; ++seat) {
        if (static_cast<unsigned char>(_checkValidUser(seat)) != 0u) {
            peer_party_protocol::PeerRequestNotification notification;
            peer_party_protocol::InitializePeerRequestNotification(
                &notification);
            notification.requester_unique_id =
                static_cast<uint16_t>(unique_id);
            notification.request_type = 9u;
            notification.input_value = static_cast<uint16_t>(
                members_[seat].user->get_unique_id());
            if (peer_party_protocol::BuildPeerRequestNotification(
                    packet, notification)) {
                members_[seat].user->Send(packet);
            }
        }
    }
}
