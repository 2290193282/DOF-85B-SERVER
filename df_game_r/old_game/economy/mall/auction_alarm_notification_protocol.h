#ifndef OLDSRV_OLD_GAME_ECONOMY_MALL_AUCTION_ALARM_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_MALL_AUCTION_ALARM_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

#include "old_game/economy/equipment/item_option.h"

class PacketBuf;

namespace auction_alarm {

bool BuildAuctionAlarmNotification(PacketBuf& destination,
                                   uint8_t notification_type,
                                   uint8_t mail_item_type,
                                   int32_t mail_item_id,
                                   int16_t not_loaded_mail_count,
                                   const RandomOption& random_option);

}  // namespace auction_alarm

#endif  // OLDSRV_OLD_GAME_ECONOMY_MALL_AUCTION_ALARM_NOTIFICATION_PROTOCOL_H_
