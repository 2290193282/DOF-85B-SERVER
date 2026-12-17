#include "old_game/player/core/achievement_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace achievement_notification_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_ACHIEVEMENT_LIST == 359,
              "ACHIEVEMENT_LIST notification id changed");
static_assert(ENUM_NOTIPACKET_ACHIEVEMENT_COMPLETE == 360,
              "ACHIEVEMENT_COMPLETE notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleNotiAchievementList @ 0x00B51E00 reads u32
// count and count records of i32 id plus four u16 progress words.
bool BuildAchievementListNotification(PacketGuard& destination,
                                      const AchievementListEntry* entries,
                                      size_t entry_count) {
    if (!destination.get() || entry_count > kMaximumAchievementEntries ||
        (entry_count != 0u && !entries)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    bool built = scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                                    ENUM_NOTIPACKET_ACHIEVEMENT_LIST) == 1 &&
                 scratch.put_int(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0u; built && index < entry_count; ++index) {
        built = scratch.put_int(
                    static_cast<int>(entries[index].achievement_id)) == 1;
        for (size_t progress = 0u; built && progress < 4u; ++progress) {
            built = scratch.put_short(
                        static_cast<int>(entries[index].progress[progress])) == 1;
        }
    }
    return built && FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiAchievementComplete @ 0x00B5F4B0 reads
// four i32 values followed by one u16 and no tail.
bool BuildAchievementCompleteNotification(
    PacketGuard& destination,
    const AchievementCompleteInfo& info) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ACHIEVEMENT_COMPLETE) != 1 ||
        scratch.put_int(static_cast<int>(info.achievement_id)) != 1 ||
        scratch.put_int(static_cast<int>(info.title_category)) != 1 ||
        scratch.put_int(static_cast<int>(info.title_slot)) != 1 ||
        scratch.put_int(static_cast<int>(info.title_reward_id)) != 1 ||
        scratch.put_short(static_cast<int>(info.title_avatar_word)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace achievement_notification_protocol
