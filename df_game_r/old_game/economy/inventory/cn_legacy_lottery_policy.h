#ifndef OLDSRV_CN_LEGACY_LOTTERY_POLICY_H_
#define OLDSRV_CN_LEGACY_LOTTERY_POLICY_H_

#include <cstddef>
#include <vector>
#include <utility>
#include "old_game/activity/schedule/lottery_info.h"

namespace cn_legacy_lottery {

const int kVerifiedCapsuleItemId = 7036;
const int kVerifiedMagicCapsuleItemId = 10089090;

inline bool IsVerifiedPairCapsule(int item_id) {
    return item_id == kVerifiedCapsuleItemId ||
           item_id == kVerifiedMagicCapsuleItemId;
}

// Verified CN capsules 7036 and 10089090 contain (item id, probability), not
// the odd-length older fallback-id + pairs grammar used by other owners.
// The verified capsule uses the authored 100000-point probability scale.
// Do not invent a fallback reward or normalize an incomplete probability sum.
// The caller must gate this adapter by the exact verified item IDs; an even
// vector alone does not prove this grammar for unrelated legacy items.
inline bool BuildPairTable(LotteryInfo* output, const std::vector<int>& values) {
    if (!output || values.empty() || values.size() > 8192u ||
        (values.size() & 1u) != 0u) return false;
    unsigned int total = 0;
    for (std::size_t i = 0; i < values.size(); i += 2u) {
        if (values[i] <= 0 || values[i + 1u] < 0 ||
            static_cast<unsigned int>(values[i + 1u]) > 100000u - total)
            return false;
        total += static_cast<unsigned int>(values[i + 1u]);
    }
    if (total != 100000u) return false;
    LotteryInfo parsed;
    parsed.clear();
    // second_dword == 0 denotes an exhaustive table with no fallback.
    // The draw owner then uses randInt(total - 1), avoiding an extra
    // unreachable 100000th percentile that would otherwise return no item.
    for (std::size_t i = 0; i < values.size(); i += 2u) {
        parsed.pair_values.push_back(std::make_pair(values[i], values[i + 1u]));
        parsed.int_values.push_back(1);
    }
    *output = parsed;
    return true;
}

}  // namespace cn_legacy_lottery

#endif
