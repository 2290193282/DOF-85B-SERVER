#include "old_game/progression/quest/break_away_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace break_away {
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

// CLIENT_IDA_EVIDENCE: registered NOTI276 handler at VA 0x00B2EF40
// tail-jumps to 0x01C1CDD0, which calls Packet_ReadByte exactly once.
bool BuildBreakAwayRewardNotification(PacketGuard& destination,
                                      uint8_t reward_reason) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_BREAK_AWAY_REWARD) != 1 ||
        scratch.put_byte(static_cast<int>(reward_reason)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: registered NOTI313 handler at VA 0x00B67460 calls
// 0x01C1CE20, which reads Packet_ReadInt32 followed by Packet_ReadByte and
// performs no later packet read.
bool BuildBreakAwayQuestDataNotification(
    PacketGuard& destination,
    int32_t remaining_seconds,
    uint8_t cleared_dungeon_count) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_BREAK_AWAY_QUEST_DATA) != 1 ||
        scratch.put_int(static_cast<int>(remaining_seconds)) != 1 ||
        scratch.put_byte(static_cast<int>(cleared_dungeon_count)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace break_away
