#ifndef OLDSRV_AUCTION_GOLD_ITEM_IDS_H_
#define OLDSRV_AUCTION_GOLD_ITEM_IDS_H_

#include <stdint.h>
#include <limits.h>

namespace auction_gold {

// Current CN PVF gold_1m..9m/10m/20m/30m and client dropdown use these
// twelve IDs. The unchanged point service's catalog/expiry logic owns the
// older IDs. Never replace service identities in pending transactions.
inline uint32_t ClientToService(uint32_t id) {
    return id >= 2681725u && id <= 2681736u
        ? 2675336u + (id - 2681725u) : 0u;
}

inline uint32_t ClientToServiceOrSame(uint32_t id) {
    const uint32_t converted = ClientToService(id);
    return converted ? converted : id;
}

inline bool IsServiceGold(uint32_t id) {
    return id >= 2675336u && id <= 2675353u;
}

inline int32_t ServiceGoldAmount(uint32_t id) {
    if (!IsServiceGold(id)) return 0;
    return id <= 2675344u
        ? static_cast<int32_t>((id - 2675335u) * 1000000u)
        : static_cast<int32_t>((id - 2675344u) * 10000000u);
}

// Returns zero for historical 40..90m service tickets: no single current-CN
// item represents them. Mail converts all eighteen denominations to money;
// auction list projections reject such rows rather than inventing an ID.
inline uint32_t ServiceToClientOrSame(uint32_t id) {
    if (!IsServiceGold(id)) return id;
    return id <= 2675347u ? 2681725u + (id - 2675336u) : 0u;
}

inline bool NormalizeServiceGoldMail(uint32_t id, int32_t count,
                                    int32_t existing_money,
                                    int32_t* combined_money) {
    const int32_t denomination = ServiceGoldAmount(id);
    if (!combined_money || denomination <= 0 || count != 1 ||
        existing_money < 0) return false;
    const int64_t total = static_cast<int64_t>(existing_money) + denomination;
    if (total > INT_MAX) return false;
    *combined_money = static_cast<int32_t>(total);
    return true;
}

}  // namespace auction_gold
#endif
