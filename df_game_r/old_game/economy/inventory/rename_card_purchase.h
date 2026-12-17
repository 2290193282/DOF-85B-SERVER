#ifndef DNF12_RENAME_CARD_PURCHASE_H_
#define DNF12_RENAME_CARD_PURCHASE_H_

#include <climits>

class CUser;

namespace rename_card {

// This legacy CN card explicitly promises automatic use after purchase.
// The separate action-54 card remains a normal manually usable item.
inline bool IsAutomaticPurchase(int item_id, int group, int gift,
                                int stack_count, int order_count) {
    return item_id == 2682290 && (group == 2 || group == 7 || group == 9) &&
           gift == 0 && stack_count == 1 && order_count == 1;
}

inline bool IsSingleInventoryDelivery(int before, int after) {
    return before >= 0 && before < INT_MAX && after == before + 1;
}

// Invoke only after billing/history/CMD64 have completed.  Failed activation
// leaves the paid-for card usable in inventory; it never cancels a purchase.
bool UseCompletedPurchase(CUser* user, int item_id, int before, int after);

}  // namespace rename_card
#endif
