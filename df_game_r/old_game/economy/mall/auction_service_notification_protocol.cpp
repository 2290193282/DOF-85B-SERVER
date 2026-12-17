#include "old_game/economy/mall/auction_service_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

#include <new>

namespace auction_service_notification_protocol {
namespace {

enum { kBodySize = 2 };

static_assert(ENUM_NOTIPACKET_AUCTION_NOTIFY_AUCTION_SERVICE == 183,
              "auction-service notification id changed");

bool CommitCandidate(PacketBuf& destination, PacketBuf* candidate) {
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

// CLIENT_IDA_EVIDENCE: registered NOTI183 handler VA 0x00B66010 reads
// service_type at 0x00B6601C and running_state at 0x00B66027.  No later
// instruction consumes packet data.
bool BuildAuctionServiceStatusNotification(PacketBuf& destination,
                                           uint8_t service_type,
                                           uint8_t running_state) {
    PacketBuf* const candidate = new (std::nothrow) PacketBuf;
    if (!candidate) {
        return false;
    }
    const bool built =
        candidate->clear() != 0 &&
        candidate->put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_AUCTION_NOTIFY_AUCTION_SERVICE) == 1 &&
        candidate->put_byte(static_cast<int>(service_type)) == 1 &&
        candidate->put_byte(static_cast<int>(running_state)) == 1 &&
        CommitCandidate(destination, candidate);
    delete candidate;
    return built;
}

}  // namespace auction_service_notification_protocol
