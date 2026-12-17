#ifndef OLDSRV_GLOBAL_GLOBAL_EFFECT_NOTIFICATION_PROTOCOL_H_
#define OLDSRV_GLOBAL_GLOBAL_EFFECT_NOTIFICATION_PROTOCOL_H_

#include <stdint.h>

class PacketBuf;

namespace global_effect_notification {

enum { kMaximumCharacterNameBytes = 30 };

struct GlobalEffectEntry {
    int32_t effect_type;
    int32_t effect_value_scaled;
    const char* character_name;
    uint32_t character_name_length;
    int32_t timeout_seconds;
};

bool BuildGlobalEffectInfoNotification(PacketBuf& destination,
                                       uint8_t replace_all,
                                       const GlobalEffectEntry* entries,
                                       uint32_t entry_count);

}  // namespace global_effect_notification

#endif  // OLDSRV_GLOBAL_GLOBAL_EFFECT_NOTIFICATION_PROTOCOL_H_
