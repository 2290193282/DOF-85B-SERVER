#include "old_game/economy/trade/roger_levine_auction_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace roger_levine_auction_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_ROGER_LEVINE_AUCTION_BIDDING == 785,
              "Roger Levine bidding notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleNotiRogerLevineAuctionBidding @ 0x00983B00
// consumes one exact 12-byte block.  It resolves field 0 through a bidder
// lookup, field 1 through an item-name lookup, and formats field 2 as the bid.
bool BuildBiddingNotification(
    PacketGuard& destination,
    const BiddingNotification& notification) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_ROGER_LEVINE_AUCTION_BIDDING) != 1 ||
        scratch.put_int(
            static_cast<int>(notification.bidder_character_id)) != 1 ||
        scratch.put_int(static_cast<int>(notification.item_id)) != 1 ||
        scratch.put_int(static_cast<int>(notification.bid_amount)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace roger_levine_auction_protocol
