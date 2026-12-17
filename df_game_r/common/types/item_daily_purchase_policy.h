#ifndef OLDSRV_COMMON_TYPES_ITEM_DAILY_PURCHASE_POLICY_H_
#define OLDSRV_COMMON_TYPES_ITEM_DAILY_PURCHASE_POLICY_H_

#include <stdint.h>

// Shared item-script vocabulary for the official daily-purchase policy.
// The client uses 2 when the PVF tag is absent, 1 for the literal `account`,
// and 0 for every other successfully decoded scope string.
enum ItemDailyPurchaseScope {
    ITEM_DAILY_PURCHASE_SCOPE_CHARACTER_OR_OTHER = 0,
    ITEM_DAILY_PURCHASE_SCOPE_ACCOUNT = 1,
    ITEM_DAILY_PURCHASE_SCOPE_UNCONFIGURED = 2,
};

static_assert(sizeof(ItemDailyPurchaseScope) == sizeof(int32_t),
              "daily-purchase scope must remain one int32 ABI word");

#endif  // OLDSRV_COMMON_TYPES_ITEM_DAILY_PURCHASE_POLICY_H_
