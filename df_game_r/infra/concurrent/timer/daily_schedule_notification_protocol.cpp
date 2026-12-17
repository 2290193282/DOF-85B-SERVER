#include "infra/concurrent/timer/daily_schedule_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace daily_schedule_notification_protocol {

static_assert(ENUM_NOTIPACKET_DAILYSCHEDULE_CONTENTS_STATE == 663,
              "DAILYSCHEDULE_CONTENTS_STATE notification id changed");

// CLIENT_IDA_EVIDENCE: HandleDailyScheduleContentsStateNotification
// @ 0x00B6C600 reads exactly four consecutive i32 values and stops reading.
bool BuildDailyScheduleContentsStateNotification(
    PacketGuard& destination,
    int32_t schedule_type,
    int32_t state,
    uint32_t schedule_id,
    uint32_t remaining_seconds) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_DAILYSCHEDULE_CONTENTS_STATE) != 1 ||
        scratch.put_int(schedule_type) != 1 ||
        scratch.put_int(state) != 1 ||
        scratch.put_int(static_cast<int>(schedule_id)) != 1 ||
        scratch.put_int(static_cast<int>(remaining_seconds)) != 1 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace daily_schedule_notification_protocol
