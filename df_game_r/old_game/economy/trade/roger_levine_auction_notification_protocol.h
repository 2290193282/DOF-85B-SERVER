#ifndef OLDSRV_OLD_GAME_ECONOMY_TRADE_ROGER_LEVINE_AUCTION_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_TRADE_ROGER_LEVINE_AUCTION_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace roger_levine_auction_protocol {

struct BiddingNotification {
    // The client resolves this value through its character/bidder lookup.
    uint32_t bidder_character_id;
    // The second value is passed to the client item-name lookup.
    uint32_t item_id;
    // The third value is formatted as the bid amount.
    uint32_t bid_amount;
};

bool BuildBiddingNotification(
    PacketGuard& destination,
    const BiddingNotification& notification);

}  // namespace roger_levine_auction_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_TRADE_ROGER_LEVINE_AUCTION_NOTIFICATION_PROTOCOL_H_
