#include "old_game/player/core/disconnect_reason_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

#include <new>

namespace disconnect_reason_notification_protocol {
namespace {

enum {
    kDisconnectReasonBodyBytes = 4,
};

bool FinalizeCandidate(PacketBuf& candidate) {
    return candidate.get_index() ==
               PacketBuf::PACKET_HEADER_SIZE + kDisconnectReasonBodyBytes &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           candidate.finalize(true) != 0 && candidate.is_finallized() &&
           candidate.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool CommitCandidate(PacketGuard& destination, const PacketBuf& candidate) {
    PacketBuf* const destination_packet = destination.get();
    if (!destination_packet) {
        return false;
    }
    destination_packet->copy(candidate);
    return destination_packet->is_finallized() &&
           destination_packet->getLastError() ==
               PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

static_assert(ENUM_NOTIPACKET_DISCONNECT_REASON == 199,
              "disconnect-reason notification id changed");

// CLIENT_IDA_EVIDENCE: ClientNotify_HandleDisconnectReason @ VA 0x00B44EF0
// performs exactly one Packet_ReadInt32 at 0x00B44EF8 and has no later packet
// read.  The value selects localized UI text and reason-specific client state;
// no server-side reason remapping belongs in this transport codec.
bool BuildDisconnectReasonNotification(PacketGuard& destination,
                                       int32_t disconnect_reason) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }

    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_DISCONNECT_REASON) == 1 &&
        candidate->put_int(static_cast<int>(disconnect_reason)) == 1 &&
        FinalizeCandidate(*candidate);
    const bool committed = built && CommitCandidate(destination, *candidate);
    delete candidate;
    return committed;
}

}  // namespace disconnect_reason_notification_protocol
