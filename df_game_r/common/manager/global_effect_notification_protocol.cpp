#include "common/manager/global_effect_notification_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

namespace global_effect_notification {

static_assert(ENUM_NOTIPACKET_GLOBAL_EFFECT_INFO == 181,
              "global-effect notification id changed");

// CLIENT_IDA_EVIDENCE: registered NOTI181 handler VA 0x00B4AF00
// consumes u8 mode, i32 count, then count records of
// i32 type, i32 value*10000, i32 name_length + bytes, i32 timeout.
bool BuildGlobalEffectInfoNotification(PacketBuf& destination,
                                       uint8_t replace_all,
                                       const GlobalEffectEntry* entries,
                                       uint32_t entry_count) {
    if (entry_count > static_cast<uint32_t>(INT_MAX) ||
        (entry_count != 0u && !entries)) {
        return false;
    }
    for (uint32_t index = 0; index < entry_count; ++index) {
        if (entries[index].character_name_length >
                kMaximumCharacterNameBytes ||
            (entries[index].character_name_length != 0u &&
             !entries[index].character_name)) {
            return false;
        }
    }

    PacketBuf scratch;
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_GLOBAL_EFFECT_INFO) != 1 ||
        scratch.put_byte(replace_all) != 1 ||
        scratch.put_int(static_cast<int>(entry_count)) != 1) {
        return false;
    }

    static const char kEmptyName[] = "";
    for (uint32_t index = 0; index < entry_count; ++index) {
        const GlobalEffectEntry& entry = entries[index];
        const char* const name = entry.character_name ? entry.character_name
                                                       : kEmptyName;
        if (scratch.put_int(entry.effect_type) != 1 ||
            scratch.put_int(entry.effect_value_scaled) != 1 ||
            scratch.put_int(
                static_cast<int>(entry.character_name_length)) != 1 ||
            scratch.put_str(name,
                            static_cast<int>(entry.character_name_length)) !=
                1 ||
            scratch.put_int(entry.timeout_seconds) != 1) {
            return false;
        }
    }

    if (scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.copy(scratch);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace global_effect_notification
