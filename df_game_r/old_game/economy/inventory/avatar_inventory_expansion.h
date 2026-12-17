#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_AVATAR_INVENTORY_EXPANSION_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_AVATAR_INVENTORY_EXPANSION_H_

#include <stdint.h>

namespace avatar_inventory_expansion {

enum {
    kFirstTicketItemId = 2683901,
    kLastTicketItemId = 2683915,
    kSpecialItemType = 14,
};

// The persisted/wire value is the number of slots beyond the 105-slot base.
// It is never the 105..210 total capacity.
bool IsValidExpansionSlotCount(int expansion_slot_count);
bool ResolveTicketTargetExpansionSlotCount(
    int ticket_item_id,
    int& target_expansion_slot_count);
bool CanApplyTicket(int current_expansion_slot_count,
                    int ticket_item_id,
                    int& target_expansion_slot_count);
int GetAccessibleSlotCount(int expansion_slot_count);
bool IsDatabaseSlotInPhysicalRange(int database_slot);

}  // namespace avatar_inventory_expansion

#endif  // OLDSRV_OLD_GAME_ECONOMY_INVENTORY_AVATAR_INVENTORY_EXPANSION_H_
