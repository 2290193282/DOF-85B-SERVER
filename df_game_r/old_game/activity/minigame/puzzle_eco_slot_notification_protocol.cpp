#include "old_game/activity/minigame/puzzle_eco_slot_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace activity {
namespace minigame {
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

// CLIENT_IDA_EVIDENCE: HandleNotiPuzzleGameInfo @ 0x00980220 consumes
// exactly 14 bytes as u16,u32,u32,u16,u16.  Only the low byte of field 0
// and the progress comparison on field 3 are semantically visible.
bool BuildPuzzleGameInfoNotification(
    PacketGuard& destination,
    const PuzzleGameInfoNotification& notification) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_PUZZLE_GAME_INFO) != 1 ||
        scratch.put_short(static_cast<int>(notification.state_value_00)) != 1 ||
        scratch.put_int(static_cast<int>(notification.opaque_value_02)) != 1 ||
        scratch.put_int(static_cast<int>(notification.opaque_value_06)) != 1 ||
        scratch.put_short(static_cast<int>(notification.progress_value_0a)) != 1 ||
        scratch.put_short(static_cast<int>(notification.opaque_value_0c)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiEcoEventResponse @ 0x004ED260 reads an
// exact 80-byte body: eight scalar values followed by six i32/i32 reward
// pairs.  Its branch roles are documented in the header without assigning
// unproved business semantics.
bool BuildEcoEventResponseNotification(
    PacketGuard& destination,
    const EcoEventResponseNotification& notification) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ECO_EVENT_RESPONSE) != 1 ||
        scratch.put_int(notification.branch_value_00) != 1 ||
        scratch.put_int(notification.branch_value_04) != 1 ||
        scratch.put_int(notification.message_selector_08) != 1 ||
        scratch.put_int(notification.ui_value_0c) != 1 ||
        scratch.put_int(notification.opaque_value_10) != 1 ||
        scratch.put_short(static_cast<int>(
            static_cast<uint16_t>(notification.inventory_index))) != 1 ||
        scratch.put_short(static_cast<int>(notification.opaque_value_16)) != 1 ||
        scratch.put_int(notification.expected_item_template_id) != 1 ||
        scratch.put_int(static_cast<int>(notification.resulting_stack_count)) != 1) {
        return false;
    }
    for (int index = 0; index < kEcoEventRewardPairCount; ++index) {
        if (scratch.put_int(notification.rewards[index].item_template_id) != 1 ||
            scratch.put_int(notification.rewards[index].quantity) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiEventSlotMachineData @ 0x00B46830 reads
// exactly three consecutive i32 values; the client stores only their low
// u16 values, in field order 2,0,1.
bool BuildEventSlotMachineDataNotification(
    PacketGuard& destination,
    const EventSlotMachineDataNotification& notification) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_EVENT_SLOT_MACHINE_DATA) != 1 ||
        scratch.put_int(notification.value_00) != 1 ||
        scratch.put_int(notification.value_04) != 1 ||
        scratch.put_int(notification.value_08) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace minigame
}  // namespace activity
