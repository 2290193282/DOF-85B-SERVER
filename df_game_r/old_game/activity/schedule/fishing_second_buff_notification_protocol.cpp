#include "old_game/activity/schedule/fishing_second_buff_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace fishing_second_buff_notification_protocol {

static_assert(ENUM_NOTIPACKET_FISHING_2ND_BUFF_INFO == 853,
              "FISHING_2ND_BUFF_INFO notification id changed");

// CLIENT_IDA_EVIDENCE: HandleNotiFishingSecondBuffInfo @ 0x0094A490 reads
// exactly eight raw bytes.  It tests only the low byte of enabled_word and
// consumes the following i32 as the buff value.
bool BuildFishingSecondBuffInfoNotification(PacketGuard& destination,
                                            uint32_t enabled_word,
                                            int32_t buff_value) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_FISHING_2ND_BUFF_INFO) != 1 ||
        scratch.put_int(static_cast<int>(enabled_word)) != 1 ||
        scratch.put_int(static_cast<int>(buff_value)) != 1 ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace fishing_second_buff_notification_protocol
