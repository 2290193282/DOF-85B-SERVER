#include "old_game/activity/schedule/attendance_event_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace activity {
namespace attendance {
namespace {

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

// CLIENT_IDA_EVIDENCE: HandleNotiEventQuickSlotInfo @ 0x004FE470 reads
// exactly two i32 values.  The client computes 10-first and first-second;
// those arithmetic roles do not establish a server-side business owner.
bool BuildEventQuickSlotInfoNotification(
    PacketGuard& destination,
    const EventQuickSlotInfoNotification& notification) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EVENT_QUICK_SLOT_INFO) != 1 ||
        scratch.put_int(notification.first_value) != 1 ||
        scratch.put_int(notification.second_value) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiMageAttendanceEvent @ 0x004F73A0 reads
// one exact eight-byte block.  It stores the i32, dispatches UI event 628
// when byte 4 is nonzero, and sets completion state when byte 5 is nonzero.
bool BuildMageAttendanceEventNotification(
    PacketGuard& destination,
    const MageAttendanceEventNotification& notification) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_MAGE_ATTENDANCE_EVENT) != 1 ||
        scratch.put_int(notification.attendance_value) != 1 ||
        scratch.put_byte(static_cast<int>(notification.dispatch_event_flag)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.completion_flag)) != 1 ||
        scratch.put_short(static_cast<int>(notification.opaque_tail)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiEventTotalAttendance @ 0x004F2A50 reads
// one fixed 444-byte event snapshot.  Known reads are state:u8 at +0,
// unaligned i32 at +1/+5 and i32 at +436; the remaining private model is
// intentionally preserved as encoded bytes instead of being guessed.
bool BuildEventTotalAttendanceNotification(
    PacketGuard& destination,
    const uint8_t* encoded_state,
    size_t encoded_state_length) {
    if (!destination.get() || !encoded_state ||
        encoded_state_length != kEventTotalAttendanceEncodedBytes) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EVENT_TOTAL_ATTENDANCE) != 1 ||
        scratch.put_binary(reinterpret_cast<const char*>(encoded_state),
                           static_cast<int>(encoded_state_length)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiPlayDnfAtLaborDayState @ 0x004EA800
// consumes exactly three i32 values and forwards them to the event panel.
bool BuildPlayDnfAtLaborDayStateNotification(
    PacketGuard& destination,
    const PlayDnfAtLaborDayStateNotification& notification) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_PLAY_DNF_AT_LABORDAY_STATE) != 1 ||
        scratch.put_int(notification.progress_value) != 1 ||
        scratch.put_int(notification.selected_value) != 1 ||
        scratch.put_int(notification.opaque_value_08) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace attendance
}  // namespace activity
