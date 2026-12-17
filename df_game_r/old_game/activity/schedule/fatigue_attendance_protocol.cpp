#include "old_game/activity/schedule/fatigue_attendance_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_game/activity/schedule/in_game_event_ids.h"

namespace activity {
namespace fatigue_attendance {
namespace {

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), entry_index_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) {
            packet_.set_index(entry_index_);
        }
    }

    void commit() { committed_ = true; }

private:
    PacketBuf& packet_;
    int entry_index_;
    bool committed_;

    PacketCursorRollback(const PacketCursorRollback&);
    PacketCursorRollback& operator=(const PacketCursorRollback&);
};

bool FinalizeAndCommit(PacketGuard& destination, PacketGuard& scratch) {
    if (!destination.get() || !scratch.get() ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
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

CheckRequest::CheckRequest() : event_type(0) {}

bool IsSupportedEventType(uint16_t event_type) {
    return event_type == EventClassify::EventId::Attendance ||
           event_type == EventClassify::EventId::ExchangeRandomItemReward;
}

// CLIENT_IDA_EVIDENCE: WriteCmdFatigueAttendanceCheckRequest@0x012EB4C0
// appends exactly event_type:u16le and then finalizes CMD429.
bool ReadCheckRequest(PacketBuf& packet, CheckRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor(packet);
    uint16_t event_type = 0;
    if (packet.get_short(event_type) != 1 ||
        !packet.is_business_read_complete()) {
        return false;
    }

    CheckRequest decoded;
    decoded.event_type = event_type;
    cursor.commit();
    *request = decoded;
    return true;
}

// CLIENT_IDA_EVIDENCE: HandleCmdFatigueAttendanceCheckResponse@0x00B0E2A0
// dispatches 0x0056 success to the 8-byte history/time reader and 0x008C
// success to sub_1499E90, which performs no packet read.
bool BuildCheckSuccessResponse(PacketGuard& destination,
                               uint16_t event_type,
                               uint32_t history_bits,
                               int32_t server_time) {
    if (!destination.get() || !IsSupportedEventType(event_type)) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_ATTENDANCE_CHECK) != 1 ||
        scratch.put_byte(1) != 1 ||
        scratch.put_short(static_cast<int>(event_type)) != 1) {
        return false;
    }

    if (event_type == EventClassify::EventId::Attendance &&
        (scratch.put_int(static_cast<int>(history_bits)) != 1 ||
         scratch.put_int(server_time) != 1)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: both 0x0056 and 0x008C failure vtable owners consume
// event_type:u16le and no subtype bytes after the common {0,error:u8} envelope.
bool BuildCheckFailureResponse(PacketGuard& destination,
                               uint16_t event_type,
                               int32_t error_code) {
    if (!destination.get() || !IsSupportedEventType(event_type) ||
        error_code < 1 || error_code > UCHAR_MAX) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_ATTENDANCE_CHECK) != 1 ||
        scratch.put_byte(0) != 1 ||
        scratch.put_byte(static_cast<int>(error_code)) != 1 ||
        scratch.put_short(static_cast<int>(event_type)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace fatigue_attendance
}  // namespace activity
