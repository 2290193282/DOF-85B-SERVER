#ifndef OLDSRV_LOST_LAND_ENTRY_POLICY_H_
#define OLDSRV_LOST_LAND_ENTRY_POLICY_H_

#include <stdint.h>

namespace lost_land_entry {
namespace policy {

enum {
    kFatigueThreshold = 100,
    kDisplayedMaximum = 1,
    kAsyncRetrySeconds = 10
};

struct DailyState {
    uint8_t free_used;
    uint8_t bonus_earned;
    uint8_t bonus_used;
};

inline bool IsValid(const DailyState& state) {
    return state.free_used <= 1u && state.bonus_earned <= 1u &&
           state.bonus_used <= 1u && state.bonus_used <= state.bonus_earned;
}

inline DailyState NewDay() {
    DailyState state = {0u, 0u, 0u};
    return state;
}

inline unsigned int TotalRemaining(const DailyState& state) {
    if (!IsValid(state)) return 0u;
    return (state.free_used ? 0u : 1u) +
           (state.bonus_earned && !state.bonus_used ? 1u : 0u);
}

// DungeonInCountInfo owns a displayed maximum of one.  The second daily
// entitlement remains hidden while the free entitlement is still available;
// it must not be lost merely because the UI currently reads 1/1.
inline unsigned int DisplayedRemaining(const DailyState& state) {
    return TotalRemaining(state) ? 1u : 0u;
}

inline bool EarnBonus(DailyState* state) {
    if (!state || !IsValid(*state) || state->bonus_earned) return false;
    state->bonus_earned = 1u;
    return true;
}

inline bool Consume(DailyState* state) {
    if (!state || !IsValid(*state)) return false;
    if (!state->free_used) {
        state->free_used = 1u;
        return true;
    }
    if (state->bonus_earned && !state->bonus_used) {
        state->bonus_used = 1u;
        return true;
    }
    return false;
}

inline bool CrossesBonusThreshold(uint32_t before, uint32_t after) {
    return before < kFatigueThreshold && after >= kFatigueThreshold;
}

inline bool ReconcileBonusFromLoadedFatigue(uint32_t previous_day,
                                            uint32_t target_day,
                                            uint32_t used_fatigue) {
    return target_day != 0u &&
           (previous_day == 0u || previous_day == target_day) &&
           used_fatigue >= kFatigueThreshold;
}

inline bool IsDifferentDailyEpoch(uint32_t state_day,
                                  uint32_t current_day) {
    return current_day != 0u && state_day != current_day;
}

inline bool IsEarnRequestExpired(bool earning,
                                 uint32_t state_day,
                                 uint32_t current_day,
                                 uint32_t now,
                                 uint32_t last_earn) {
    if (!earning) return false;
    return IsDifferentDailyEpoch(state_day, current_day) ||
           last_earn == 0u || now - last_earn >= kAsyncRetrySeconds;
}

template <typename AsyncState>
inline void RecoverEarnQueueFailure(AsyncState* state) {
    if (!state) return;
    state->earning = false;
    state->loaded = false;
}

template <typename AsyncState>
inline bool PrepareAsyncStateForLoad(AsyncState* state,
                                     uint32_t current_day,
                                     uint32_t now) {
    if (!state) return false;
    // Before the first ACK, day_epoch is deliberately still zero (no DB
    // state has been applied). Judge an in-flight Load by its request day,
    // otherwise a second login hook cancels it and supersedes its serial.
    const uint32_t async_day = state->loading
        ? state->load_day_epoch : state->day_epoch;
    if (IsDifferentDailyEpoch(async_day, current_day)) {
        state->loading = false;
        state->loaded = false;
        state->earning = false;
        state->deferred_used_fatigue = 0u;
        return true;
    }
    if (IsEarnRequestExpired(state->earning, state->day_epoch,
                             current_day, now, state->last_earn)) {
        state->earning = false;
        state->loaded = false;
        return true;
    }
    return false;
}

inline bool ShouldReloadAfterRejectedReply(bool is_load,
                                           bool is_earn,
                                           uint32_t reply_day,
                                           uint32_t current_day) {
    return is_earn ||
           (is_load && IsDifferentDailyEpoch(reply_day, current_day));
}

}  // namespace policy
}  // namespace lost_land_entry

#endif  // OLDSRV_LOST_LAND_ENTRY_POLICY_H_
