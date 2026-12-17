#include "old_game/player/session/returnee_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace returnee_notification_protocol {
namespace {

enum { kBodySize = 1 };

static_assert(ENUM_NOTIPACKET_RETURNEE_COUNT == 196,
              "returnee-count notification id changed");

bool FinalizeAndCommit(PacketBuf& destination, PacketBuf* candidate) {
    if (!candidate ||
        candidate->get_index() != PacketBuf::PACKET_HEADER_SIZE + kBodySize ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate->finalize(true) == 0 || !candidate->is_finallized() ||
        candidate->getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.clear();
    destination.copy(*candidate);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered NOTI196 handler VA 0x00B4B2F0 performs its
// sole Packet_ReadByte at 0x00B4B30C and consumes no later packet data.
bool BuildReturneeCountNotification(PacketBuf& destination,
                                    uint8_t returnee_count) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_RETURNEE_COUNT) == 1 &&
        candidate->put_byte(static_cast<int>(returnee_count)) == 1 &&
        FinalizeAndCommit(destination, candidate);
    delete candidate;
    return built;
}

}  // namespace returnee_notification_protocol
