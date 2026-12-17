#ifndef OLDSRV_CN_UPGRADE_PROTECTION_POLICY_H_
#define OLDSRV_CN_UPGRADE_PROTECTION_POLICY_H_

#include <stddef.h>
#include <stdint.h>

namespace cn_upgrade_protection {

struct Policy {
    Policy() : priority(0), retained_level(0) {}
    int priority;
    unsigned int retained_level;
};

inline bool IsProtectionAction(int action) {
    return action == 73 || action == 74 || action == 122 || action == 123;
}

// CMD80 has two different coupon slots. The first is the actual debit; the
// final slot is only a super-coupon UI hint. CN12 0xB26F1A/0xB26F44 initializes
// that dialog's text for actions 123/122 only. A standard/legacy coupon in
// this field reaches the dialog with an uninitialized text buffer.
inline uint16_t TypeHintSlot(int action, uint16_t consumed_slot) {
    return action == 122 || action == 123 ? consumed_slot : 0xffffu;
}

// Current CN PVF action tags, not the unrelated serverparameter downgrade
// ticket ID table. Standard coupons protect destruction only; super coupons
// take precedence and preserve their explicit action-value level.
inline bool ResolvePolicy(int action, bool amplification,
                          unsigned int old_level, unsigned int rarity,
                          int native_penalty, const int* values,
                          size_t value_count, Policy* result) {
    if (!result || old_level > 30u || rarity > 6u ||
        native_penalty < 1 || native_penalty > 3) {
        return false;
    }
    const int standard_action = amplification ? 74 : 73;
    const int super_action = amplification ? 123 : 122;
    Policy candidate;
    if (action == standard_action) {
        if (value_count != 0u || native_penalty != 3 || old_level == 0u ||
            (!amplification && rarity < 2u)) {
            return false;
        }
        candidate.priority = 1;
    } else if (action == super_action) {
        if (!values || value_count != 1u || values[0] < 0 ||
            values[0] > 30 || old_level <= static_cast<unsigned int>(values[0]) ||
            native_penalty == 1) {
            return false;
        }
        candidate.priority = 2;
        candidate.retained_level = static_cast<unsigned int>(values[0]);
    } else {
        return false;
    }
    *result = candidate;
    return true;
}

}  // namespace cn_upgrade_protection

#endif
