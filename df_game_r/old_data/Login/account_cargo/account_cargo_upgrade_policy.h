#ifndef OLDSRV_ACCOUNT_CARGO_UPGRADE_POLICY_H_
#define OLDSRV_ACCOUNT_CARGO_UPGRADE_POLICY_H_

#include <stdint.h>

class CUser;

namespace account_cargo_upgrade {

const int kNoItem = -1;

struct Cost {
    int32_t item_id;
    int32_t item_count;
    int32_t gold;
    int32_t cash_goods_no;
};

inline bool ResolveCashToken(int target_capacity, int goods_no, int* item_id) {
    struct Row { int capacity; int goods; int item; };
    static const Row rows[] = {
        {16, 100534, 2681921}, {40, 102045, 2682968},
        {48, 102108, 2683046}, {56, 102316, 2683324},
        {64, 102659, 2683926},
    };
    for (unsigned int i=0; i<sizeof(rows)/sizeof(rows[0]); ++i) {
        if (rows[i].capacity==target_capacity && rows[i].goods==goods_no) {
            if (item_id) *item_id=rows[i].item;
            return true;
        }
    }
    return false;
}

inline bool ResolveCashPurchase(int goods_no, int item_id,
                                int* target_capacity) {
    static const int capacities[] = {16,40,48,56,64};
    for (unsigned int i=0;
         i<sizeof(capacities)/sizeof(capacities[0]); ++i) {
        int mapped_item=0;
        if (ResolveCashToken(capacities[i],goods_no,&mapped_item) &&
            mapped_item==item_id) {
            if (target_capacity) *target_capacity=capacities[i];
            return true;
        }
    }
    return false;
}

inline bool IsAdjacentCapacity(int from_capacity, int to_capacity) {
    static const int capacities[] = {1,8,16,24,32,40,48,56,64};
    for (unsigned int i=0; i+1<sizeof(capacities)/sizeof(capacities[0]); ++i)
        if (capacities[i]==from_capacity && capacities[i+1]==to_capacity)
            return true;
    return false;
}

inline bool NormalizeCost(int target_capacity, const Cost& source,
                          int* item_id, int* item_count, int* gold) {
    const bool material = source.item_count>0;
    const bool money = source.gold>0;
    const bool cash = source.cash_goods_no!=kNoItem;
    if ((material?1:0)+(money?1:0)+(cash?1:0)!=1) return false;
    int effective_item=kNoItem;
    int effective_count=0;
    int effective_gold=0;
    if (material) {
        if (source.item_id<=0 || source.gold!=0 || cash) return false;
        effective_item=source.item_id;
        effective_count=source.item_count;
    } else if (money) {
        if (source.item_id!=kNoItem || source.item_count!=0 || cash) return false;
        effective_gold=source.gold;
    } else {
        if (source.item_id!=kNoItem || source.item_count!=0 || source.gold!=0 ||
            !ResolveCashToken(target_capacity,source.cash_goods_no,&effective_item))
            return false;
        effective_count=1;
    }
    if (item_id) *item_id=effective_item;
    if (item_count) *item_count=effective_count;
    if (gold) *gold=effective_gold;
    return true;
}

inline bool IsCompletedCashTokenDelivery(int current_capacity,
                                         int goods_no,
                                         int item_id,
                                         int delivered_count,
                                         int total_before,
                                         int total_after,
                                         int* target_capacity) {
    int target=0;
    if (delivered_count!=1 || total_before<0 ||
        total_after!=total_before+delivered_count ||
        !ResolveCashPurchase(goods_no,item_id,&target) ||
        !IsAdjacentCapacity(current_capacity,target)) {
        return false;
    }
    if (target_capacity) *target_capacity=target;
    return true;
}

// Called only after CMD64 has both succeeded and inserted the exact cash-tier
// token.  This queues a silent durable upgrade; failure deliberately leaves
// the purchased token in inventory for recovery.
bool BeginCompletedCashPurchaseUpgrade(CUser* user,
                                       int goods_no,
                                       int item_id,
                                       int delivered_count,
                                       int total_before,
                                       int total_after);

// Possession of the exact token for the current cash tier is itself the
// recoverable purchase proof.  The account-cargo list path uses this to
// consume one token left by an older CMD64 completion that could not start
// the durable upgrade.
bool BeginOwnedCashTokenRecovery(CUser* user);

}  // namespace account_cargo_upgrade
#endif
