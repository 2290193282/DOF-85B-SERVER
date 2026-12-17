#include "old_game/activity/reward/activity_point_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace activity_point_notification_protocol {

static_assert(ENUM_NOTIPACKET_ACTIVITY_POINT == 861,
              "ACTIVITY_POINT notification id changed");

// CLIENT_IDA_EVIDENCE: HandleNotiActivityPoint @ 0x00949B20 always reads
// {u8 result_code, i32 total}; only result_code==0 reads two more i32 values.
bool BuildActivityPointNotification(PacketGuard& destination,
                                    const ActivityPointInfo& info) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    bool built =
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ACTIVITY_POINT) == 1 &&
        scratch.put_byte(static_cast<int>(info.result_code)) == 1 &&
        scratch.put_int(static_cast<int>(info.total_activity_points)) == 1;
    if (built && info.result_code == 0u) {
        built = scratch.put_int(static_cast<int>(info.reward_slot)) == 1 &&
                scratch.put_int(static_cast<int>(info.reward_value)) == 1;
    }
    if (!built || scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace activity_point_notification_protocol
