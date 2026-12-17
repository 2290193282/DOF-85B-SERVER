#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ITEM_LIMIT_EDITION_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ITEM_LIMIT_EDITION_NOTIFICATION_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

struct CItemLimitEdition;
struct CItemLimitEditionMgr;
class PacketBuf;

namespace item_limit_edition_notification {

struct ItemLimitEditionInfoEntry {
    int32_t ipg_no;
    int32_t related_item_id;
    int32_t related_item_count;
    uint8_t avatar_type_select;
    int32_t price_cera;
    int32_t price_gold;
    int32_t current_sell_count;
    int32_t total_sell_count;
    int32_t featured_index;
    int32_t remaining_seconds;
    int32_t condition_value;
    uint8_t character_job;
    uint16_t character_level_begin;
    uint16_t character_level_end;
    int32_t account_create_time_begin;
    int32_t account_create_time_end;
    int32_t character_create_time_begin;
    int32_t character_create_time_end;
};

// Exact mode-0 transport over already-authoritative values.
bool BuildItemLimitEditionInfoNotification(
    PacketBuf& destination,
    const ItemLimitEditionInfoEntry* entries,
    size_t entry_count);

// Builds mode 0 with every entry currently owned by the manager.
bool BuildItemLimitEditionInfoNotification(
    PacketBuf& destination,
    const CItemLimitEditionMgr& manager);

// Builds mode 1 with every identifier currently owned by the manager.
bool BuildItemLimitEditionRemoveInfoNotification(
    PacketBuf& destination,
    const CItemLimitEditionMgr& manager);

// Builds mode 0 for a caller-selected set of live edition records.
bool BuildItemLimitEditionInfoNotification(
    PacketBuf& destination,
    const CItemLimitEdition* const* entries,
    size_t entry_count);

// Builds mode 1 for a caller-selected set of IPG identifiers.
bool BuildItemLimitEditionRemoveInfoNotification(
    PacketBuf& destination,
    const uint32_t* ipg_numbers,
    size_t entry_count);

}  // namespace item_limit_edition_notification

#endif  // OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ITEM_LIMIT_EDITION_NOTIFICATION_PROTOCOL_H_
