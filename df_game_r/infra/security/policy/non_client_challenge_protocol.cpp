#include "infra/security/policy/non_client_challenge_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace {

bool FinalizeAndCommit(PacketGuard& destination, PacketGuard& scratch) {
    if (!destination.get() || !scratch.get() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered NOTI275 handler at VA 0x00B455C0
// tail-jumps to 0x00DC2110, which calls Packet_ReadInt32 exactly once before
// computing and emitting the CMD293 response.
bool BuildNonClientChallengeNotification(PacketGuard& destination,
                                         int32_t challenge_nonce) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_NCC) != 1 ||
        scratch.put_int(static_cast<int>(challenge_nonce)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}
