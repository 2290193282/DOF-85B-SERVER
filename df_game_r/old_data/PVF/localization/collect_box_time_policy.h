#ifndef OLDSRV_OLD_DATA_PVF_LOCALIZATION_COLLECT_BOX_TIME_POLICY_H_
#define OLDSRV_OLD_DATA_PVF_LOCALIZATION_COLLECT_BOX_TIME_POLICY_H_

#include <stdint.h>

namespace collect_box_time {

struct Window {
    Window() : base(0u), maximum(0u) {}
    Window(uint32_t base_value, uint32_t maximum_value)
        : base(base_value), maximum(maximum_value) {}

    uint32_t base;
    uint32_t maximum;
};

// Current catalog bounds constrain newly created/extended expiries, not a
// historical entitlement already stored in the database.  Accept only
// positive signed-time32 timestamps, without rebasing or clamping old values.
bool IsStoredExpiry(const Window& configured, uint32_t stored_expiry);

// Both dates are absolute Unix seconds. Preserve the real stored expiry even
// if a newer PVF moves its base/maximum; an expired finite box remains expired.
// The caller projects an unlimited box separately as remaining=0, unlimited=1.
uint32_t RemainingSeconds(const Window& configured,
                          uint32_t stored_expiry,
                          uint32_t now);

}  // namespace collect_box_time

#endif  // OLDSRV_OLD_DATA_PVF_LOCALIZATION_COLLECT_BOX_TIME_POLICY_H_
