#include "old_game/activity/reward/booster_gage_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace booster_gage_notification_protocol {

static_assert(ENUM_NOTIPACKET_BOOSTER_GAGE == 413,
              "BOOSTER_GAGE notification id changed");

// CLIENT_IDA_EVIDENCE: HandleNotiBoosterGage @ 0x00D481F0 reads exactly
// two u8 values and forwards them to the booster presentation model.
bool BuildBoosterGageNotification(PacketGuard& destination,
                                  uint8_t booster_state,
                                  uint8_t booster_gage) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_BOOSTER_GAGE) != 1 ||
        scratch.put_byte(static_cast<int>(booster_state)) != 1 ||
        scratch.put_byte(static_cast<int>(booster_gage)) != 1 ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace booster_gage_notification_protocol
