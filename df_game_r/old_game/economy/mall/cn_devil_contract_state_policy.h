#ifndef OLDSRV_OLD_GAME_ECONOMY_MALL_CN_DEVIL_CONTRACT_STATE_POLICY_H_
#define OLDSRV_OLD_GAME_ECONOMY_MALL_CN_DEVIL_CONTRACT_STATE_POLICY_H_

#include <stdint.h>

namespace cn_devil_contract_state {

struct State {
    State() : service_start(0u), service_end(0u), state(0u) {}
    State(uint32_t start, uint32_t end, uint8_t value)
        : service_start(start), service_end(end), state(value) {}

    uint32_t service_start;
    uint32_t service_end;
    uint8_t state;
};

inline bool IsValid(const State& value) {
    return value.state == 0u &&
           ((value.service_start == 0u && value.service_end == 0u) ||
            (value.service_start != 0u &&
             value.service_start < value.service_end &&
             value.service_end <= 0x7fffffffu));
}

inline bool IsActive(const State& value, uint32_t current_time) {
    return IsValid(value) && value.service_start != 0u &&
           value.service_start < value.service_end &&
           current_time < value.service_end;
}

inline State Normalize(const State& value, uint32_t current_time) {
    if (!IsValid(value) ||
        (value.service_end != 0u && current_time >= value.service_end)) {
        return State();
    }
    return value;
}

// Merge DB replies monotonically within one session.  A late load reply is
// allowed to initialize or extend state but cannot shorten a purchase result
// already observed by this channel.
inline bool Merge(uint32_t current_time,
                  const State& incoming,
                  State* current) {
    if (!current || !IsValid(*current) || !IsValid(incoming)) return false;
    const State normalized_incoming = Normalize(incoming, current_time);
    const State normalized_current = Normalize(*current, current_time);
    if (normalized_incoming.service_end >=
        normalized_current.service_end) {
        *current = normalized_incoming;
    } else {
        *current = normalized_current;
    }
    return true;
}

}  // namespace cn_devil_contract_state

#endif  // OLDSRV_OLD_GAME_ECONOMY_MALL_CN_DEVIL_CONTRACT_STATE_POLICY_H_
