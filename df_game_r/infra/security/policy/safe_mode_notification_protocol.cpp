#include "infra/security/policy/safe_mode_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace safe_mode_notification_protocol {

static_assert(ENUM_NOTIPACKET_SAFE_MODE == 664,
              "SAFE_MODE notification id changed");

// CLIENT_IDA_EVIDENCE: HandleSafeModeNotification @ 0x00B4B390 reads mode
// as u8.  Only mode 10 consumes one additional i32 duration and then stops.
bool BuildSafeModeNotification(PacketGuard& destination,
                               uint8_t mode,
                               int32_t duration_seconds) {
    if (!destination.get() || (mode != 10u && duration_seconds != 0) ||
        (mode == 10u && duration_seconds < 0)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SAFE_MODE) != 1 ||
        scratch.put_byte(static_cast<int>(mode)) != 1 ||
        (mode == 10u && scratch.put_int(duration_seconds) != 1) ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace safe_mode_notification_protocol
