#ifndef DF_GAME_R_MULTIBOX_LOTTERY_ROWS_H
#define DF_GAME_R_MULTIBOX_LOTTERY_ROWS_H

#include <vector>

#include "old_game/economy/inventory/inventory.h"

// Shared between the CMD935 expand dispatcher and the multibox lottery
// transaction so the aggregate expand response can carry the same rows the
// per-box CMD208 frame would have listed.
struct RandomBoxResultRow {
    RandomBoxResultRow(const Inven_Item& reward_item,
                       int inventory_slot,
                       int add_info)
        : item(reward_item),
          inserted_slot(inventory_slot),
          reported_add_info(add_info) {}

    Inven_Item item;
    int inserted_slot;
    int reported_add_info;
};

void Cn935RowSinkBegin(std::vector<RandomBoxResultRow>* sink);
void Cn935RowSinkEnd();
void Cn935RowSinkAppend(const std::vector<RandomBoxResultRow>& rows);

#endif
