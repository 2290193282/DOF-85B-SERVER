#include "old_game/activity/reward/olympic_medal_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace olympic_medal_notification_protocol {

static_assert(ENUM_NOTIPACKET_OLYMPIC_MEDAL_INFO == 852,
              "OLYMPIC_MEDAL_INFO notification id changed");

// CLIENT_IDA_EVIDENCE: HandleNotiOlympicMedalInfo @ 0x009A9620 reads three
// consecutive i32 values.  No surviving owner proves medal-color ordering,
// so the API preserves wire order instead of inventing names.
bool BuildOlympicMedalInfoNotification(PacketGuard& destination,
                                       const OlympicMedalInfo& info) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_OLYMPIC_MEDAL_INFO) != 1 ||
        scratch.put_int(static_cast<int>(info.medal_count_0)) != 1 ||
        scratch.put_int(static_cast<int>(info.medal_count_1)) != 1 ||
        scratch.put_int(static_cast<int>(info.medal_count_2)) != 1 ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace olympic_medal_notification_protocol
