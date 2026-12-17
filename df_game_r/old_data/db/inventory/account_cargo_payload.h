#ifndef OLDSRV_OLD_DATA_DB_INVENTORY_ACCOUNT_CARGO_PAYLOAD_H_
#define OLDSRV_OLD_DATA_DB_INVENTORY_ACCOUNT_CARGO_PAYLOAD_H_

#include <stddef.h>
#include <stdint.h>

#include "old_game/economy/inventory/inventory.h"


// Canonical DBTask/InterDispatcher payloads for account cargo.  The 140828
// inventory record is0x3d bytes. Existing0xd58/56-slot blobs load with eight
// zero tail slots; the next save writes the complete0xf40/64-slot CN body.
#pragma pack(push, 1)

struct SIG_CREATE_ACCOUNT_CARGO_RESULT {
    uint8_t result;
    uint8_t reserved_01;
    uint16_t reserved_02;
    uint32_t capacity;
};

struct SIG_UPGRADE_ACCOUNT_CARGO_RESULT {
    uint8_t result;
    uint8_t mode;
    uint8_t silent;
    uint8_t phase;
    uint32_t account_id;
    uint32_t charac_no;
    int32_t expected_capacity;
    int32_t target_capacity;
    int32_t cost_item_id;
    int32_t cost_item_count;
    int32_t cost_item_before;
    int32_t cost_item_slot;
    int32_t cost_gold;
    int32_t money_before;
};

struct ACCOUNT_CARGO_UPGRADE_RECEIPT {
    uint8_t present;
    uint8_t phase;
    uint16_t reserved;
    uint32_t account_id;
    uint32_t charac_no;
    int32_t expected_capacity;
    int32_t target_capacity;
    int32_t cost_item_id;
    int32_t cost_item_count;
    int32_t cost_item_before;
    int32_t cost_item_slot;
    int32_t cost_gold;
    int32_t money_before;
};

struct SIG_ACCOUNT_CARGO_DATA {
    uint32_t capacity;
    uint32_t money;
    Inven_Item items[64];
    ACCOUNT_CARGO_UPGRADE_RECEIPT upgrade_receipt;
};

#pragma pack(pop)

static_assert(sizeof(SIG_CREATE_ACCOUNT_CARGO_RESULT) == 0x08u &&
                  offsetof(SIG_CREATE_ACCOUNT_CARGO_RESULT, capacity) == 0x04u,
              "create-account-cargo result ABI changed");
static_assert(sizeof(SIG_UPGRADE_ACCOUNT_CARGO_RESULT) == 0x2cu &&
                  offsetof(SIG_UPGRADE_ACCOUNT_CARGO_RESULT, account_id) == 0x04u,
              "upgrade-account-cargo result ABI changed");
static_assert(sizeof(ACCOUNT_CARGO_UPGRADE_RECEIPT) == 0x2cu,
              "account-cargo upgrade receipt ABI changed");
static_assert(sizeof(SIG_ACCOUNT_CARGO_DATA) == 0x0f74u &&
                  offsetof(SIG_ACCOUNT_CARGO_DATA, items) == 0x08u,
              "140828 account-cargo payload ABI changed");

#endif  // OLDSRV_OLD_DATA_DB_INVENTORY_ACCOUNT_CARGO_PAYLOAD_H_
