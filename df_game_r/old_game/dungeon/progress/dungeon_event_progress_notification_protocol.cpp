#include "old_game/dungeon/progress/dungeon_event_progress_notification_protocol.h"

#include <limits.h>
#include <string.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace dungeon_event_progress_notification_protocol {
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

bool IsRankRecordValid(const EventDungeonTopRankRecord& record) {
    return record.name_length <= kMaximumEventDungeonRankNameBytes &&
           (record.name_length == 0u ||
            (record.name_cp936 &&
             memchr(record.name_cp936, '\0', record.name_length) == 0));
}

}  // namespace

// CLIENT_IDA_EVIDENCE: HandleNotiDimensionSpaceInfo @ 0x00B461F0 reads
// one byte and stores its zero/nonzero state.
bool BuildDimensionSpaceInfoNotification(PacketGuard& destination,
                                         bool enabled) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_DIMENSION_SPACE_INFO) != 1 ||
        scratch.put_byte(enabled ? 1 : 0) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiEventDungeonTopRankInfo @ 0x00B42D60
// reads i32 count; each record is u16,u8,u8,u8,i32,u32-length CP936 text;
// one trailing u8 conditionally gates a final i32.
bool BuildEventDungeonTopRankInfoNotification(
    PacketGuard& destination,
    const EventDungeonTopRankRecord* records,
    size_t record_count,
    bool has_tail_value,
    int32_t tail_value) {
    if (!destination.get() ||
        record_count > kMaximumEventDungeonRankEntries ||
        (record_count != 0u && !records)) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (!IsRankRecordValid(records[index])) {
            return false;
        }
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EVENT_DUNGEON_TOP_RANK_INFO) != 1 ||
        scratch.put_int(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        const EventDungeonTopRankRecord& record = records[index];
        if (scratch.put_short(static_cast<int>(record.rank_index)) != 1 ||
            scratch.put_byte(static_cast<int>(record.value_02)) != 1 ||
            scratch.put_byte(static_cast<int>(record.state_03)) != 1 ||
            scratch.put_byte(static_cast<int>(record.value_04)) != 1 ||
            scratch.put_int(record.score) != 1 ||
            scratch.put_int(static_cast<int>(record.name_length)) != 1 ||
            (record.name_length != 0u &&
             scratch.put_binary(record.name_cp936,
                                static_cast<int>(record.name_length)) != 1)) {
            return false;
        }
    }
    if (scratch.put_byte(has_tail_value ? 1 : 0) != 1 ||
        (has_tail_value && scratch.put_int(tail_value) != 1)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiConditionPassGateInfo @ 0x00B714F0 reads
// i32 count followed by count u32-length binary records.
bool BuildConditionPassGateInfoNotification(
    PacketGuard& destination,
    const ConditionPassGateBlob* entries,
    size_t entry_count) {
    if (!destination.get() ||
        entry_count > kMaximumConditionPassGateEntries ||
        (entry_count != 0u && !entries)) {
        return false;
    }
    for (size_t index = 0u; index < entry_count; ++index) {
        if (entries[index].length > static_cast<size_t>(INT_MAX) ||
            (entries[index].length != 0u && !entries[index].bytes)) {
            return false;
        }
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_CONDITION_PASS_GATE_INFO) != 1 ||
        scratch.put_int(static_cast<int>(entry_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < entry_count; ++index) {
        if (scratch.put_int(static_cast<int>(entries[index].length)) != 1 ||
            (entries[index].length != 0u &&
             scratch.put_binary(
                 reinterpret_cast<const char*>(entries[index].bytes),
                 static_cast<int>(entries[index].length)) != 1)) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiDungeonEnterCountInfo @ 0x00B48290 reads
// exactly u16 dungeon index followed by u8 enter count.
bool BuildDungeonEnterCountInfoNotification(PacketGuard& destination,
                                            uint16_t dungeon_index,
                                            uint8_t enter_count) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_DUNGEON_ENTER_COUNT_INFO) != 1 ||
        scratch.put_short(static_cast<int>(dungeon_index)) != 1 ||
        scratch.put_byte(static_cast<int>(enter_count)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace dungeon_event_progress_notification_protocol
