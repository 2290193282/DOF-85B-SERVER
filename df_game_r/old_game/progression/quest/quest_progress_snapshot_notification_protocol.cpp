#include "old_game/progression/quest/quest_progress_snapshot_notification_protocol.h"

#include <limits.h>

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace quest_progress_snapshot_notification_protocol {
namespace {

enum { kPacketIntegrityReserveBytes = 4 };

size_t MaximumBodySize() {
    return static_cast<size_t>(
        PacketBuf::PACKET_BUFFER_LIMIT - PacketBuf::PACKET_HEADER_SIZE -
        kPacketIntegrityReserveBytes);
}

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

// CLIENT_IDA_EVIDENCE: HandleNotiAcceptedQuest @ 0x00B464C0 reads i32
// record_count followed by count repetitions of u16 quest id and i32 value.
bool BuildAcceptedQuestNotification(PacketGuard& destination,
                                    const AcceptedQuestRecord* records,
                                    size_t record_count) {
    const size_t maximum_records =
        MaximumBodySize() >= 4u ? (MaximumBodySize() - 4u) / 6u : 0u;
    if (!destination.get() || record_count > maximum_records ||
        record_count > static_cast<size_t>(INT_MAX) ||
        (record_count != 0u && !records)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ACCEPTED_QUEST) != 1 ||
        scratch.put_int(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (scratch.put_short(static_cast<int>(records[index].quest_id)) != 1 ||
            scratch.put_int(records[index].progress_value) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiQuestDungeonClearCount @ 0x00B468B0
// reads u8 count followed by count repetitions of two i32 values.
bool BuildQuestDungeonClearCountNotification(
    PacketGuard& destination,
    const QuestDungeonClearCountRecord* records,
    size_t record_count) {
    if (!destination.get() ||
        record_count > kMaximumQuestDungeonClearRecords ||
        (record_count != 0u && !records)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_QUEST_DUNGEON_CLEAR_COUNT) != 1 ||
        scratch.put_byte(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (scratch.put_int(records[index].value_00) != 1 ||
            scratch.put_int(records[index].value_04) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace quest_progress_snapshot_notification_protocol
