#ifndef OLDSRV_INCREASE_CHANCE_LOTTERY_POLICY_H_
#define OLDSRV_INCREASE_CHANCE_LOTTERY_POLICY_H_

#include <stdint.h>
#include <string.h>
#include <limits.h>

namespace increase_chance_lottery {

enum { kBoxItemId = 10007572, kPrizeCount = 10, kResetAfter = 9,
       kResetGold = 2000000, kActionType = 117 };

#pragma pack(push, 1)
struct Prize { uint32_t item_id, weight, count; };
struct Pool {
    uint32_t box_item_id, action_kind, reset_after, reset_gold;
    Prize prizes[kPrizeCount];
};
struct Progress {
    uint32_t round;
    uint8_t count;
    uint8_t order[kPrizeCount];
};
#pragma pack(pop)

static_assert(sizeof(Prize) == 12 && sizeof(Pool) == 136 && sizeof(Progress) == 15,
              "lottery pointer-free state/pool contract drift");

inline bool ValidPool(const Pool& pool) {
    if (pool.box_item_id != kBoxItemId || pool.action_kind != 1 ||
        pool.reset_after != kResetAfter || pool.reset_gold != kResetGold)
        return false;
    uint32_t total = 0;
    for (unsigned int i = 0; i < kPrizeCount; ++i) {
        const Prize& prize = pool.prizes[i];
        if (!prize.item_id || prize.item_id > INT_MAX || !prize.count ||
            prize.count > 1000000u || !prize.weight ||
            prize.weight > 1000000000u - total) return false;
        total += prize.weight;
        for (unsigned int j = 0; j < i; ++j)
            if (pool.prizes[j].item_id == prize.item_id) return false;
    }
    return total != 0;
}

inline bool ValidProgress(const Progress& state) {
    if (state.count >= kResetAfter) return false;
    unsigned int used = 0;
    for (unsigned int i = 0; i < kPrizeCount; ++i) {
        const unsigned int index = state.order[i];
        if (i >= state.count) { if (index != 0) return false; continue; }
        if (index < 1 || index > kPrizeCount || (used & (1u << index))) return false;
        used |= 1u << index;
    }
    return true;
}

inline bool SameProgress(const Progress& left, const Progress& right) {
    return memcmp(&left, &right, sizeof(left)) == 0;
}

inline uint32_t RemainingWeight(const Pool& pool, const Progress& state) {
    if (!ValidPool(pool) || !ValidProgress(state)) return 0;
    unsigned int used = 0;
    for (unsigned int i = 0; i < state.count; ++i) used |= 1u << state.order[i];
    uint32_t total = 0;
    for (unsigned int i = 0; i < kPrizeCount; ++i)
        if (!(used & (1u << (i + 1)))) total += pool.prizes[i].weight;
    return total;
}

inline bool AdvanceDraw(const Pool& pool, const Progress& before, uint32_t roll,
                         Progress& after, uint8_t& selected, bool& automatic_reset) {
    selected = 0; automatic_reset = false;
    const uint32_t total = RemainingWeight(pool, before);
    if (!total || roll >= total || (before.count == kResetAfter - 1 && before.round == UINT_MAX))
        return false;
    unsigned int used = 0;
    for (unsigned int i = 0; i < before.count; ++i) used |= 1u << before.order[i];
    for (unsigned int i = 0; i < kPrizeCount; ++i) {
        if (used & (1u << (i + 1))) continue;
        if (roll < pool.prizes[i].weight) { selected = static_cast<uint8_t>(i + 1); break; }
        roll -= pool.prizes[i].weight;
    }
    if (!selected) return false;
    after = before;
    if (before.count + 1 == kResetAfter) {
        ++after.round; after.count = 0; memset(after.order, 0, sizeof(after.order));
        automatic_reset = true;
    } else {
        after.order[after.count++] = selected;
    }
    return true;
}

inline bool AdvanceReset(const Pool& pool, const Progress& before, uint32_t money,
                          Progress& after, uint32_t& remaining_money) {
    if (!ValidPool(pool) || !ValidProgress(before) || before.count == 0 ||
        before.round == UINT_MAX || money < pool.reset_gold) return false;
    after = before; ++after.round; after.count = 0; memset(after.order, 0, sizeof(after.order));
    remaining_money = money - pool.reset_gold;
    return true;
}

}  // namespace increase_chance_lottery
#endif
