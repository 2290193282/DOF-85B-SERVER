#ifndef OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_UPGRADE_ITEM_REQUEST_H_
#define OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_UPGRADE_ITEM_REQUEST_H_

#include <stdint.h>

#include <string>

class PacketBuf;

namespace equipment {

// Transport-only representation of an upgrade request.  The target client
// dataflow proves the item roles below.  Item-space 0 is the main inventory /
// quick-slot domain and item-space 3 is the currently equipped-item domain;
// upgrade methods remain raw until every runtime mapping is closed.
struct UpgradeItemRequest {
    uint8_t upgrade_method;
    uint8_t target_item_space;
    uint16_t target_item_index;
    uint32_t target_item_template_id;
    uint16_t material_item_index;
    uint16_t optional_protection_ticket_item_index_or_sentinel;
    std::string target_item_display_name_cp936;
};

// Reads exactly one UPGRADE_ITEM request body.  It performs no user, PVF,
// inventory, upgrade, billing or database operation.  On failure the packet
// cursor is restored and the output object is left unchanged.
bool ReadUpgradeItemRequest(PacketBuf& packet, UpgradeItemRequest* request);

}  // namespace equipment

#endif  // OLDSRV_OLD_GAME_ECONOMY_EQUIPMENT_UPGRADE_ITEM_REQUEST_H_
