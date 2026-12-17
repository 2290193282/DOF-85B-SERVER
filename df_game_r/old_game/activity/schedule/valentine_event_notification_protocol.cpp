#include "old_game/activity/schedule/valentine_event_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace valentine_event_notification_protocol {

static_assert(ENUM_NOTIPACKET_CON_VALENTINE_EVENT == 659,
              "CON_VALENTINE_EVENT notification id changed");

// CLIENT_IDA_EVIDENCE: handler 0x00B47E20 reads one i32 and stops.
bool BuildValentineEventNotification(PacketGuard& destination,
                                     int32_t event_value) {
    if (!destination.get()) return false;
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_CON_VALENTINE_EVENT) != 1 ||
        scratch.put_int(event_value) != 1 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace valentine_event_notification_protocol
