#include "old_game/activity/schedule/dnftrend_notification_protocol.h"

#include <stddef.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace dnftrend_notification_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_EVENT_ONTIME == 641,
              "EVENT_ONTIME notification id changed");
static_assert(ENUM_NOTIPACKET_EVENT_DNFTREND_STATE == 642,
              "EVENT_DNFTREND_STATE notification id changed");
static_assert(ENUM_NOTIPACKET_EVENT_DNFTREND_REWARD_STATE == 643,
              "EVENT_DNFTREND_REWARD_STATE notification id changed");
static_assert(ENUM_NOTIPACKET_EVENT_DNFTREND_ALL_REWARD_STATE == 644,
              "EVENT_DNFTREND_ALL_REWARD_STATE notification id changed");

bool FinalizeAndCommit(PacketGuard& destination, PacketGuard& scratch) {
    if (!destination.get() || !scratch.get() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleEventOntimeNotification @ 0x00B47E80 reads
// u8, u16, u16 and performs no later packet read.
bool BuildEventOntimeNotification(PacketGuard& destination,
                                  uint8_t value_u8,
                                  uint16_t value_u16_0,
                                  uint16_t value_u16_1) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EVENT_ONTIME) != 1 ||
        scratch.put_byte(static_cast<int>(value_u8)) != 1 ||
        scratch.put_short(static_cast<int>(value_u16_0)) != 1 ||
        scratch.put_short(static_cast<int>(value_u16_1)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleDnfTrendStateNotification @ 0x00B47FB0 reads
// one fixed 14-byte body in i32,u8,i32,u8,i32 order.
bool BuildDnfTrendStateNotification(
    PacketGuard& destination,
    const DnfTrendStateNotification& notification) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EVENT_DNFTREND_STATE) != 1 ||
        scratch.put_int(notification.value_i32_0) != 1 ||
        scratch.put_byte(static_cast<int>(notification.value_u8_0)) != 1 ||
        scratch.put_int(notification.value_i32_1) != 1 ||
        scratch.put_byte(static_cast<int>(notification.value_u8_1)) != 1 ||
        scratch.put_int(notification.value_i32_2) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleDnfTrendRewardStateNotification @ 0x00B34550
// reads exactly one byte and stops.
bool BuildDnfTrendRewardStateNotification(PacketGuard& destination,
                                          uint8_t reward_state) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_EVENT_DNFTREND_REWARD_STATE) != 1 ||
        scratch.put_byte(static_cast<int>(reward_state)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleDnfTrendAllRewardStateNotification @ 0x00B309D0
// reads one fixed 24-byte block and projects it as six i32 values.
bool BuildDnfTrendAllRewardStateNotification(
    PacketGuard& destination,
    const int32_t values[kAllRewardStateValueCount]) {
    if (!destination.get() || !values) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_EVENT_DNFTREND_ALL_REWARD_STATE) != 1) {
        return false;
    }
    for (size_t index = 0u;
         index < static_cast<size_t>(kAllRewardStateValueCount);
         ++index) {
        if (scratch.put_int(values[index]) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace dnftrend_notification_protocol
