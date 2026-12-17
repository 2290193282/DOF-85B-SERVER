#ifndef OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_ABYSS_LEVEL_REWARD_POLICY_H_
#define OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_ABYSS_LEVEL_REWARD_POLICY_H_

#include <stdint.h>

namespace abyss_level_reward_policy {

// These five bits are a per-character durable milestone set, not an account
// gift flag. A saved historical level seeds the set without creating mail.
inline unsigned int ThroughLevel(int level) {
    if (level < 1 || level > 200 || level < 81) return 0u;
    const unsigned int count = static_cast<unsigned int>(
        (level > 85 ? 85 : level) - 80);
    return (1u << count) - 1u;
}

inline unsigned int CrossingMask(int saved_old,
                                 int requested_new,
                                 int highest_seen) {
    if (saved_old < 1 || saved_old > 200 ||
        requested_new < 1 || requested_new > 200 ||
        highest_seen < 1 || highest_seen > 200 ||
        requested_new <= saved_old) return 0u;
    const int lower = saved_old > highest_seen ? saved_old : highest_seen;
    return ThroughLevel(requested_new) & ~ThroughLevel(lower);
}

inline void PutTokenWord(uint8_t* destination, uint32_t value) {
    for (unsigned int byte = 0u; byte < 4u; ++byte)
        destination[byte] = static_cast<uint8_t>(value >> (8u * byte));
}

// Stable idempotency token: four little-endian words, independent of host
// alignment/endian or C++ struct padding. No player-supplied token is accepted.
inline bool BuildTokenBytes(uint8_t destination[16],
                            int group,
                            uint32_t charac_no,
                            int level) {
    if (!destination) return false;
    for (unsigned int byte = 0u; byte < 16u; ++byte) destination[byte] = 0u;
    if (group < 0 || group > 255 || charac_no == 0u ||
        level < 81 || level > 85) return false;
    PutTokenWord(destination, 0x34324241u);
    PutTokenWord(destination + 4u, static_cast<uint32_t>(group));
    PutTokenWord(destination + 8u, charac_no);
    PutTokenWord(destination + 12u, static_cast<uint32_t>(level));
    return true;
}

inline bool ValidateTokenBytes(const uint8_t token[16],
                               int group,
                               uint32_t charac_no,
                               int level) {
    if (!token) return false;
    uint8_t expected[16];
    if (!BuildTokenBytes(expected, group, charac_no, level)) return false;
    for (unsigned int byte = 0u; byte < 16u; ++byte)
        if (token[byte] != expected[byte]) return false;
    return true;
}

}  // namespace abyss_level_reward_policy

#endif  // OLDSRV_OLD_GAME_ACTIVITY_SCHEDULE_ABYSS_LEVEL_REWARD_POLICY_H_
