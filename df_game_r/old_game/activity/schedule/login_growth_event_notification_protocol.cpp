#include "old_game/activity/schedule/login_growth_event_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace login_growth_event_notification_protocol {
namespace {

enum { kDuringLoginTimeEventKey = 154 };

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

// CLIENT_IDA_EVIDENCE: HandleNotiDuringLoginTimeEventInfo @ 0x00B44740
// reads i32 event key; only key 154 reads the u8 and two i32 tail fields.
bool BuildDuringLoginTimeEventInfoNotification(PacketGuard& destination,
                                               bool enabled,
                                               int32_t value_05,
                                               int32_t value_09) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_DURING_LOGIN_TIME_EVENT_INFO) != 1 ||
        scratch.put_int(kDuringLoginTimeEventKey) != 1 ||
        scratch.put_byte(enabled ? 1 : 0) != 1 ||
        scratch.put_int(value_05) != 1 ||
        scratch.put_int(value_09) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiGrowtypeExperienceEventInfo @ 0x009951B0
// reads exactly one byte and stores whether it equals one.
bool BuildGrowtypeExperienceEventInfoNotification(PacketGuard& destination,
                                                  bool enabled) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_GROWTYPE_EXPERIENCE_EVENT_INFO) != 1 ||
        scratch.put_byte(enabled ? 1 : 0) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace login_growth_event_notification_protocol
