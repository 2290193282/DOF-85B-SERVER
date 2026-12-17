#ifndef OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ITEM_COMMAND_PROTOCOL_H_
#define OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ITEM_COMMAND_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>

class PacketBuf;
struct Inven_Item;

namespace item_command_protocol {

enum { kMaximumDeleteItemRequestCount = 100 };

// C2S request projections are kept independent from dispatcher message ABI so
// the exact target-client readers can be compiled and fault-tested directly.
// Callers copy a projection into their message object only after the whole
// request has passed truncation and exact-tail validation.
struct DeleteItemRequest {
    uint8_t item_space;
    uint8_t item_count;
    int16_t delete_type[kMaximumDeleteItemRequestCount];
    int16_t slots[kMaximumDeleteItemRequestCount];
    uint32_t item_ids[kMaximumDeleteItemRequestCount];
    int32_t counts[kMaximumDeleteItemRequestCount];
    int32_t inventory_checksum;
    uint8_t controller_state_present;
    uint8_t controller_state;
};

struct SortItemRequest {
    uint8_t space_category;
    uint8_t sort_opcode;
    uint8_t secondary_option;
};

struct BuyItemRequest {
    uint32_t item_id;
    uint32_t count_or_seed;
    uint32_t shop_list_id;
    uint32_t interaction_object_id;
};

struct SellItemRequest {
    uint8_t item_space;
    uint16_t slot;
    uint16_t count;
    uint32_t interaction_object_id;
    uint32_t inventory_checksum;
};

struct RepairEquipmentRequest {
    uint8_t inventory_type;
    uint16_t slot;
    uint16_t repair_ticket_slot;
    uint16_t mode;
};

bool ReadDeleteItemRequest(PacketBuf& packet, DeleteItemRequest& request);
bool ReadSortItemRequest(PacketBuf& packet, SortItemRequest& request);
bool ReadBuyItemRequest(PacketBuf& packet, BuyItemRequest& request);
bool ReadSellItemRequest(PacketBuf& packet, SellItemRequest& request);
bool ReadRepairEquipmentRequest(PacketBuf& packet,
                                RepairEquipmentRequest& request);

struct DeleteItemResult {
    uint16_t slot;
    uint32_t deleted_count;
    uint16_t delete_type;
};

struct BuyItemResult {
    uint32_t character_money;
    uint32_t remaining_win_point;
    uint32_t remaining_finish_point;
    uint32_t remaining_cera;
    uint16_t inserted_slot;
    uint32_t item_id;
    uint32_t add_info;
    uint16_t avatar_select;
    uint8_t amplify_type;
    uint8_t amplify_lock;
    uint16_t amplify_value;
    const Inven_Item* item_tail;
    int32_t material_item_id;
    uint32_t material_remaining_count;
};

struct CompoundDeletedItem {
    uint8_t item_space;
    uint16_t slot;
    uint32_t deleted_count;
};

struct CompoundAddedItem {
    uint8_t item_space;
    uint16_t slot;
    uint32_t item_id;
    uint32_t add_info;
    uint8_t upgrade;
    uint16_t avatar_select;
    uint8_t amplify_type;
    uint8_t amplify_lock;
    uint16_t amplify_value;
    uint8_t seal_state;
    const Inven_Item* item_tail;
};

struct ExpertJobCompoundAttemptedItem {
    uint32_t item_id;
    uint32_t base_count;
};

// Whole-response builders are failure atomic.  The destination remains
// unchanged unless every field, target-only item tail, and finalization step
// succeeds in a scratch PacketBuf.
bool BuildPlainItemCommandFailure(PacketBuf& destination,
                                  int command_id,
                                  uint8_t error);

bool BuildDeleteItemSuccess(PacketBuf& destination,
                            uint8_t item_space,
                            const DeleteItemResult* results,
                            size_t result_count);
bool BuildDeleteItemFailure(PacketBuf& destination,
                            uint8_t error,
                            uint8_t item_space);

bool BuildMoveItemSpaceSuccess(PacketBuf& destination,
                               uint8_t source_space,
                               uint16_t source_slot,
                               uint32_t source_add_info,
                               uint8_t destination_space,
                               uint16_t destination_slot);
bool BuildMoveItemSpaceFailure(PacketBuf& destination,
                               uint8_t error,
                               uint8_t source_space,
                               uint8_t destination_space);

bool BuildSortItemResult(PacketBuf& destination,
                         bool success,
                         uint8_t error,
                         uint8_t sort_type);

bool BuildBuyItemSuccess(PacketBuf& destination,
                         const BuyItemResult& result);

bool BuildSellItemSuccess(PacketBuf& destination,
                          uint32_t character_money,
                          uint8_t item_space,
                          uint16_t slot,
                          uint16_t sold_count);

bool BuildRepairEquipmentSuccess(PacketBuf& destination,
                                 uint32_t character_money,
                                 uint8_t item_space,
                                 uint16_t slot,
                                 uint16_t repair_cost);

bool BuildCompoundItemSuccess(PacketBuf& destination,
                              const CompoundDeletedItem* deleted_items,
                              size_t deleted_count,
                              const CompoundAddedItem* added_items,
                              size_t added_count);

// DNF12 CMD238 success extends the common compound inventory delta with the
// expert-job attempt/result prefix proven by the target client reader:
//   u8 attempted_count; repeated(u32 item_id,u32 base_count);
//   u32 success_count; u32 failure_count; u8 extra_success_count;
// followed by the same deleted/added rows as CMD25.
bool BuildExpertJobCompoundSuccess(
    PacketBuf& destination,
    const ExpertJobCompoundAttemptedItem* attempted_items,
    size_t attempted_count,
    uint32_t success_count,
    uint32_t failure_count,
    uint8_t extra_success_count,
    const CompoundDeletedItem* deleted_items,
    size_t deleted_count,
    const CompoundAddedItem* added_items,
    size_t added_count);

}  // namespace item_command_protocol

#endif  // OLDSRV_OLD_GAME_ECONOMY_INVENTORY_ITEM_COMMAND_PROTOCOL_H_
