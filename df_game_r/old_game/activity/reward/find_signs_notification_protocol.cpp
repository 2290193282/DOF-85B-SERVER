#include "old_game/activity/reward/find_signs_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace find_signs_notification_protocol {

static_assert(ENUM_NOTIPACKET_FIND_SIGNS_FINAL_REWARD_EVENT_DATA == 871,
              "FIND_SIGNS_FINAL_REWARD_EVENT_DATA notification id changed");

// CLIENT_IDA_EVIDENCE: HandleNotiFindSignsFinalRewardEventData @ 0x00949F10
// reads exactly two u8 values; it enables the final-reward UI only when the
// first is nonzero and the second is zero.
bool BuildFindSignsFinalRewardEventDataNotification(
    PacketGuard& destination,
    uint8_t primary_state,
    uint8_t secondary_state) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_FIND_SIGNS_FINAL_REWARD_EVENT_DATA) != 1 ||
        scratch.put_byte(static_cast<int>(primary_state)) != 1 ||
        scratch.put_byte(static_cast<int>(secondary_state)) != 1 ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace find_signs_notification_protocol
