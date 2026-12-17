#ifndef OLDSRV_OLD_GAME_ECONOMY_TRADE_PRIVATE_STORE_NOTIFICATIONS_H_
#define OLDSRV_OLD_GAME_ECONOMY_TRADE_PRIVATE_STORE_NOTIFICATIONS_H_

#include <stddef.h>
#include <stdint.h>

#include "old_game/economy/trade/item_trade_notification_protocol.h"

class InterfacePacketBuf;

namespace private_store {

enum {
    kPrivateStoreNotificationMaximumItems = 14,
    kPrivateStoreNotificationMaximumRandomOptions = 2,
};

// Pure wire projection used by NOTI85.  Keeping the target fields here lets
// the formal encoder remain independent of the legacy persisted object ABI.
// Version both the row and the aggregate: the aggregate crosses translation
// units, and a nested member's version alone does not change its C++ symbol.
struct PrivateStoreItemNotificationRecordCnV2 {
    uint16_t store_item_slot;
    int32_t item_price;
    int32_t item_id;
    int32_t item_add_info;
    uint8_t item_attr;
    uint16_t avatar_select;
    int32_t extend_info;
    uint8_t amplify_type;
    uint8_t amplify_lock;
    uint16_t amplify_value;
    int32_t chronicle_random_value;
    uint8_t random_option_count;
    int32_t random_option_values[kPrivateStoreNotificationMaximumRandomOptions];
    uint16_t equipment_effect_id;
    item_trade_notification::RawRandomOptionWire raw_random_option;
    uint8_t upgrade_separate;
    uint8_t trade_restriction;
    uint8_t reserved0;
    uint16_t growth_progress;
    uint8_t growth_fatigue;
    uint8_t reserved4;
};
typedef PrivateStoreItemNotificationRecordCnV2 PrivateStoreItemNotificationRecord;

struct PrivateStoreInfoNotificationCnV2 {
    uint8_t store_open_flag;
    uint8_t listed_item_count;
    PrivateStoreItemNotificationRecord
        listed_items[kPrivateStoreNotificationMaximumItems];
};
typedef PrivateStoreInfoNotificationCnV2 PrivateStoreInfoNotification;

static_assert(sizeof(PrivateStoreItemNotificationRecordCnV2) == 72 &&
                  offsetof(PrivateStoreItemNotificationRecordCnV2,
                           raw_random_option) == 46 &&
                  offsetof(PrivateStoreItemNotificationRecordCnV2,
                           reserved4) == 69,
              "CN V2 private-store row ABI changed; bump its ABI version");
static_assert(sizeof(PrivateStoreInfoNotificationCnV2) == 1012 &&
                  offsetof(PrivateStoreInfoNotificationCnV2, listed_items) == 4,
              "CN V2 private-store aggregate ABI changed; bump its ABI version");

// NOTI78.  The final doll flag is structurally present on the wire even
// though the client consumes it only after the remote owner object resolves.
bool BuildCreatePrivateStoreNotification(InterfacePacketBuf& packet,
                                         uint16_t store_owner_id,
                                         uint8_t village,
                                         uint8_t area,
                                         uint16_t display_position_x,
                                         uint16_t display_position_y,
                                         bool doll_created);

// NOTI79.
bool BuildRemovePrivateStoreNotification(InterfacePacketBuf& packet,
                                         uint16_t store_owner_id);

// Builds the complete NOTI80 force-remove frame.  The target packet is
// replaced only after a temporary frame has been finalized successfully.
bool BuildForceRemovePrivateStoreNotification(InterfacePacketBuf& packet);

// NOTI81.  The target client owns a 41-wide-character destination including
// its terminator, so at most 40 encoded source bytes are accepted.
bool BuildCompletePrivateStoreDisplayNotification(
    InterfacePacketBuf& packet,
    uint16_t store_owner_id,
    const char* store_title,
    size_t store_title_length);

// NOTI82 success body.  buyer_name is decoded into a 20-wide-character
// destination including its terminator, therefore the encoded limit is 19.
bool BuildBuyPrivateStoreItemSuccessNotification(
    InterfacePacketBuf& packet,
    int32_t seller_remaining_gold,
    int32_t purchased_item_id,
    uint16_t store_item_slot,
    int32_t purchased_item_count,
    const char* buyer_name,
    size_t buyer_name_length,
    int32_t total_price,
    int32_t commission);

// NOTI82 failure body: u8 success=0 followed by exactly one u8 error code.
bool BuildBuyPrivateStoreItemErrorNotification(InterfacePacketBuf& packet,
                                               uint8_t error_code);

// NOTI83 carries the sold delta, not the stock remaining after the sale.
bool BuildPrivateStoreItemDeltaNotification(InterfacePacketBuf& packet,
                                            uint16_t store_item_slot,
                                            int32_t sold_item_count);

// NOTI85.  The destination frame remains unchanged on every
// validation/write/finalize failure.
bool BuildPrivateStoreInfoNotification(InterfacePacketBuf& packet,
                                       const PrivateStoreInfoNotification& store);

}  // namespace private_store

#endif  // OLDSRV_OLD_GAME_ECONOMY_TRADE_PRIVATE_STORE_NOTIFICATIONS_H_
