#include "old_game/economy/inventory/avatar_inventory_expansion.h"

#include "common/config.h"

namespace avatar_inventory_expansion {

bool IsValidExpansionSlotCount(int expansion_slot_count) {
    return expansion_slot_count >= 0 &&
           expansion_slot_count <=
               oldsrv::config::kAvatarInventoryMaximumExpansionSlotCount &&
           expansion_slot_count %
                   oldsrv::config::kAvatarInventoryExpansionSlotStep ==
               0;
}

bool ResolveTicketTargetExpansionSlotCount(
    int ticket_item_id,
    int& target_expansion_slot_count) {
    if (ticket_item_id < kFirstTicketItemId ||
        ticket_item_id > kLastTicketItemId) {
        return false;
    }
    const int stage = ticket_item_id - kFirstTicketItemId + 1;
    target_expansion_slot_count =
        stage * oldsrv::config::kAvatarInventoryExpansionSlotStep;
    return IsValidExpansionSlotCount(target_expansion_slot_count);
}

bool CanApplyTicket(int current_expansion_slot_count,
                    int ticket_item_id,
                    int& target_expansion_slot_count) {
    if (!IsValidExpansionSlotCount(current_expansion_slot_count) ||
        !ResolveTicketTargetExpansionSlotCount(
            ticket_item_id, target_expansion_slot_count)) {
        return false;
    }
    return current_expansion_slot_count <
               oldsrv::config::kAvatarInventoryMaximumExpansionSlotCount &&
           target_expansion_slot_count ==
               current_expansion_slot_count +
                   oldsrv::config::kAvatarInventoryExpansionSlotStep;
}

int GetAccessibleSlotCount(int expansion_slot_count) {
    return IsValidExpansionSlotCount(expansion_slot_count)
               ? oldsrv::config::kAvatarInventoryBaseSlotCount +
                     expansion_slot_count
               : 0;
}

bool IsDatabaseSlotInPhysicalRange(int database_slot) {
    return database_slot >= 0 &&
           database_slot <
               oldsrv::config::kAvatarInventorySlotBase +
                   oldsrv::config::kAvatarInventoryItemCount;
}

}  // namespace avatar_inventory_expansion
