#ifndef OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_FIXED_ITEM_INFO_CLIENT_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_FIXED_ITEM_INFO_CLIENT_PROTOCOL_H_

#include <stddef.h>

namespace fixed_item_info_client_protocol {

enum {
    kServiceItemInfoSize = 0x35,
    kClientItemInfoSize = 0x53,
    kClientGrowthProgressOffset = 0x34,
    kClientGrowthFatigueOffset = 0x3d,
};

// Projects the retained guild/auction service item object into the target
// client's fixed item object.  The service ABI remains immutable at 0x35;
// callers must perform this conversion only at the client packet boundary.
// On failure the destination is left unchanged.
bool ProjectClientFixedItemInfo(const void* service_item,
                                size_t service_item_size,
                                void* client_item,
                                size_t client_item_size);

// Overlays the two target-only growth fields on an already projected client
// item.  Invalid inputs leave the item unchanged.
bool SetClientFixedItemGrowth(void* client_item,
                              size_t client_item_size,
                              unsigned short growth_progress,
                              unsigned char growth_fatigue);

}  // namespace fixed_item_info_client_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_FIXED_ITEM_INFO_CLIENT_PROTOCOL_H_
