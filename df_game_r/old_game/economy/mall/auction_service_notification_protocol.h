#ifndef OLDSRV_OLD_GAME_ECONOMY_MALL_AUCTION_SERVICE_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_MALL_AUCTION_SERVICE_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace auction_service_notification_protocol {

// Builds ENUM_NOTIPACKET_AUCTION_NOTIFY_AUCTION_SERVICE as consumed by the
// registered client handler: u8 service_type; u8 running_state.
// Failure leaves destination unchanged.
bool BuildAuctionServiceStatusNotification(PacketBuf& destination,
                                           uint8_t service_type,
                                           uint8_t running_state);

}  // namespace auction_service_notification_protocol

#endif
