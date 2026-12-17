#include "old_game/activity/reward/lottery_goal_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace activity {
namespace reward {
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

// CLIENT_IDA_EVIDENCE: HandleNotiIncreaseChanceLotteryAll @ 0x004FDCD0
// reads a fixed 204-byte body: three i32 header fields followed by exactly
// eight 24-byte records.  Each record exposes only its first discriminator;
// its remaining 20 bytes stay opaque until the lottery owner is recovered.
bool BuildIncreaseChanceLotteryAllNotification(
    PacketGuard& destination,
    const IncreaseChanceLotteryAllNotification& notification) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_INCREASE_CHANCE_LOTTERY_ALL) != 1 ||
        scratch.put_int(notification.mode) != 1 ||
        scratch.put_int(notification.selected_key) != 1 ||
        scratch.put_int(notification.selected_value) != 1) {
        return false;
    }
    for (int index = 0; index < kIncreaseChanceLotteryRecordCount; ++index) {
        const IncreaseChanceLotteryRecord& record = notification.records[index];
        if (scratch.put_int(record.discriminator) != 1 ||
            scratch.put_binary(
                reinterpret_cast<const char*>(record.opaque_tail),
                kIncreaseChanceLotteryRecordOpaqueBytes) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiGoalAttainment @ 0x004FB120 consumes one
// fixed 13-byte body.  Only the leading i32 is used as current progress;
// the nine-byte event-owned tail is preserved without interpretation.
bool BuildGoalAttainmentNotification(
    PacketGuard& destination,
    const GoalAttainmentNotification& notification) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_GOAL_ATTAINMENT) != 1 ||
        scratch.put_int(notification.current_value) != 1 ||
        scratch.put_binary(
            reinterpret_cast<const char*>(notification.opaque_tail),
            kGoalAttainmentOpaqueBytes) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiAimForTheLegendary @ 0x004E18A0 reads
// exactly 16 bytes.  The client handles state values 0..4, stores panel_index
// as 101+value and forwards the final two i32 fields as an ordered pair.
bool BuildAimForTheLegendaryNotification(
    PacketGuard& destination,
    const AimForTheLegendaryNotification& notification) {
    if (!destination.get() || notification.state < 0 ||
        notification.state > 4) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_AIM_FOR_THE_LEGENDARY) != 1 ||
        scratch.put_int(notification.state) != 1 ||
        scratch.put_byte(static_cast<int>(notification.panel_index)) != 1 ||
        scratch.put_binary(
            reinterpret_cast<const char*>(notification.opaque_padding), 3) != 1 ||
        scratch.put_int(notification.value_08) != 1 ||
        scratch.put_int(notification.value_0c) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace reward
}  // namespace activity
