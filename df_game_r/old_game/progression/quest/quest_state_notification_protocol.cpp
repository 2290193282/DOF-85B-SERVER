#include "old_game/progression/quest/quest_state_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace quest_state_notification_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_CLEAR_QUEST_LIST == 356,
              "CLEAR_QUEST_LIST notification id changed");
static_assert(ENUM_NOTIPACKET_EVENT_SERVER_AUTO_QUEST_CLEAR_REWARD_DATA == 361,
              "EVENT_SERVER_AUTO_QUEST_CLEAR_REWARD_DATA id changed");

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

// CLIENT_IDA_EVIDENCE: HandleNotiClearQuestList @ 0x00B48190 reads one
// u32 byte length and then that many bytes into the 30000-byte quest image.
bool BuildClearQuestListNotification(PacketGuard& destination,
                                     const void* cleared_quest_blob,
                                     size_t blob_size) {
    if (!destination.get() || !cleared_quest_blob ||
        blob_size != kClearedQuestBlobBytes) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_CLEAR_QUEST_LIST) != 1 ||
        scratch.put_int(static_cast<int>(blob_size)) != 1 ||
        scratch.put_binary(
            static_cast<const char*>(cleared_quest_blob),
            static_cast<int>(blob_size)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiEventServerAutoQuestClearRewardData @
// 0x00B4E4B0 consumes exactly i32,i32,u16 and has no later packet read.
bool BuildEventServerAutoQuestClearRewardDataNotification(
    PacketGuard& destination,
    int32_t reward_value_0,
    int32_t reward_value_1,
    uint16_t reward_value_2) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_EVENT_SERVER_AUTO_QUEST_CLEAR_REWARD_DATA) != 1 ||
        scratch.put_int(static_cast<int>(reward_value_0)) != 1 ||
        scratch.put_int(static_cast<int>(reward_value_1)) != 1 ||
        scratch.put_short(static_cast<int>(reward_value_2)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace quest_state_notification_protocol
