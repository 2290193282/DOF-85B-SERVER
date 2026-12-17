#include "old_data/PVF/localization/collect_box_time_policy.h"

namespace collect_box_time {

bool IsStoredExpiry(const Window& configured, uint32_t stored_expiry) {
    return configured.base != 0u &&
           configured.maximum >= configured.base &&
           configured.maximum <= 0x7fffffffu &&
           stored_expiry != 0u && stored_expiry <= 0x7fffffffu;
}

uint32_t RemainingSeconds(const Window& configured,
                          uint32_t stored_expiry,
                          uint32_t now) {
    if (!IsStoredExpiry(configured, stored_expiry) || stored_expiry <= now) {
        return 0u;
    }
    return stored_expiry - now;
}

}  // namespace collect_box_time
