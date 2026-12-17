#ifndef OLDSRV_OLD_GAME_ECONOMY_MALL_CERA_SPECIAL_ITEM_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_MALL_CERA_SPECIAL_ITEM_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class InterfacePacketBuf;

namespace cera_special_item_notification {

// NOTI66 cases 1, 7, 11 and 14: u16 type + u16 value.
bool BuildValueNotification(InterfacePacketBuf& destination,
                            uint16_t special_item_type,
                            uint16_t value);

// NOTI66 cases 2 and 4: u16 type + u8 premium type + exact i64 interval.
bool BuildPremiumNotification(InterfacePacketBuf& destination,
                              uint16_t special_item_type,
                              uint8_t premium_type,
                              int64_t premium_interval);

// NOTI66 case 8: u16 type + u8 value.
bool BuildByteValueNotification(InterfacePacketBuf& destination,
                                uint16_t special_item_type,
                                uint8_t value);

// All remaining switch/default cases consume only the leading u16 type.
bool BuildTypeOnlyNotification(InterfacePacketBuf& destination,
                               uint16_t special_item_type);

}  // namespace cera_special_item_notification

#endif  // OLDSRV_OLD_GAME_ECONOMY_MALL_CERA_SPECIAL_ITEM_NOTIFICATION_PROTOCOL_H_

