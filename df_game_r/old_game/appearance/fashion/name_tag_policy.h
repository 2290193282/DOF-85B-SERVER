#ifndef OLDSRV_NAME_TAG_POLICY_H_
#define OLDSRV_NAME_TAG_POLICY_H_
#include <stdint.h>
#include <limits.h>
namespace name_tag_policy {
struct State {
    State() : item_id(0), expires_at(0) {}
    uint32_t item_id;
    uint32_t expires_at;
};
inline bool Project(const State& old, uint32_t item_id, uint32_t days,
                    uint32_t now, State& result) {
    if (!item_id || !days || days > 3650u || !now || now > INT_MAX)
        return false;
    const uint64_t base = old.item_id == item_id && old.expires_at > now
                              ? old.expires_at : now;
    const uint64_t expiry = base + static_cast<uint64_t>(days) * 86400u;
    if (expiry > INT_MAX) return false;
    result.item_id = item_id;
    result.expires_at = static_cast<uint32_t>(expiry);
    return true;
}
inline State Active(const State& state, uint32_t now) {
    return state.expires_at > now ? state : State();
}
}  // namespace name_tag_policy
#endif
