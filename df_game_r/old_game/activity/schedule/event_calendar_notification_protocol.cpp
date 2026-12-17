#include "old_game/activity/schedule/event_calendar_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace event_calendar_notification_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_EVENT_INIT_INFO == 375,
              "EVENT_INIT_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_EVENT_HISTORY_INFO == 376,
              "EVENT_HISTORY_INFO notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleNotiEventInitInfo @ 0x00B66D40 reads i32 time,
// u8 count, then u16 event id before mode-0 virtual feature-tail dispatch.
bool BeginEventInitInfoNotification(PacketGuard& scratch,
                                    int32_t today_time,
                                    int* count_index) {
    if (!scratch.get() || !count_index ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EVENT_INIT_INFO) != 1 ||
        scratch.put_int(static_cast<int>(today_time)) != 1) {
        return false;
    }
    *count_index = scratch.get_index();
    return scratch.put_byte(0) == 1;
}

bool CommitEventInitInfoNotification(PacketGuard& destination,
                                     PacketGuard& scratch,
                                     int count_index,
                                     uint8_t event_count) {
    if (!destination.get() || !scratch.get() || count_index < 0 ||
        scratch.put_byte(count_index, static_cast<int>(event_count)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiEventHistoryInfo @ 0x00B66DB0 reads u8
// count and u16 event id; mode-1 dispatch invokes the event-specific virtual
// history reader.  The retained official event owner supplies its i32 value.
bool BuildEventHistoryInfoNotification(
    PacketGuard& destination,
    const EventHistoryInfoEntry* entries,
    size_t entry_count) {
    if (!destination.get() || entry_count > kMaximumEventCalendarRecords ||
        (entry_count != 0u && !entries)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    bool built = scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                                    ENUM_NOTIPACKET_EVENT_HISTORY_INFO) == 1 &&
                 scratch.put_byte(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0u; built && index < entry_count; ++index) {
        built = scratch.put_short(
                    static_cast<int>(entries[index].event_id)) == 1 &&
                scratch.put_int(
                    static_cast<int>(entries[index].history_value)) == 1;
    }
    return built && FinalizeAndCommit(destination, scratch);
}

}  // namespace event_calendar_notification_protocol
