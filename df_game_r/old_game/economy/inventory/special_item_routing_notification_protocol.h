#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_SPECIAL_ITEM_ROUTING_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_SPECIAL_ITEM_ROUTING_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketGuard;

namespace special_item_routing_protocol {

bool BuildSelectionNotification(PacketGuard& destination,
                                int32_t routing_item_id);

bool BuildFailureResultNotification(PacketGuard& destination,
                                    uint8_t reason,
                                    int32_t routing_unique_id);

bool BuildSuccessResultNotification(PacketGuard& destination,
                                    uint8_t selected_seat,
                                    int32_t routing_unique_id,
                                    uint8_t item_space,
                                    uint16_t inventory_slot);

}  // namespace special_item_routing_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_INVENTORY_SPECIAL_ITEM_ROUTING_NOTIFICATION_PROTOCOL_H_
