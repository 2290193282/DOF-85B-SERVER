#ifndef OLDSRV_NATIVE_MEGAPHONE_RUNTIME_H_
#define OLDSRV_NATIVE_MEGAPHONE_RUNTIME_H_

#include <stdint.h>
class CUser;

namespace native_megaphone {

enum Result { kRejectedBeforeConsume = 0, kAccepted = 1,
              kConsumedDeliveryUncertain = 2 };

// Runtime CN client 0x0132A070 writes these types without translating them.
inline int ItemId(uint8_t type) {
    return type == 12u ? 36 : (type == 14u ? 37 : 0);
}
inline bool IsUnimplementedConsumableType(uint8_t type) {
    return type == 11u || type == 13u || type == 15u || type == 16u ||
           type == 35u || type == 36u || type == 52u || type == 56u;
}
inline bool IsExactOneItemConsumption(int before_id, int before_count,
                                      int after_id, int after_count) {
    return before_id > 0 && before_count > 0 &&
           (before_count == 1 ? after_id == 0
                              : after_id == before_id &&
                                    after_count == before_count - 1);
}

// Preserves CUser::use_stackable's native permissions/cooldown/expiry
// business checks. Result 2 must NEVER be retried automatically: the item
// was consumed and at least one recipient may already have seen the text.
Result Send(CUser* user, uint8_t type, uint16_t item_space,
            uint32_t slot, const char* encoded_message, int message_length);

}  // namespace native_megaphone
#endif
