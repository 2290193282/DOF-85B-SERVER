#include "old_game/progression/career/character_level_up_sync_protocol.h"

#include "common/config.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

#include <memory>
#include <new>

namespace character_level_up_sync_protocol {
namespace {

enum {
    kEmptyNotificationBodySize = 0,
    kCollectSkillCountInfoBodySize = 8,
};

static_assert(ENUM_CMDPACKET_TUTORIAL_LEVEL_UP == 484,
              "tutorial-level-up command id changed");
static_assert(ENUM_NOTIPACKET_MAX_LEVEL_LETHE_REWARD == 259,
              "max-level Lethe reward notification id changed");
static_assert(ENUM_NOTIPACKET_MANAGE_LEVEL_UP == 416,
              "manage-level-up notification id changed");
static_assert(ENUM_NOTIPACKET_COLLECT_SKILL_COUNT_INFO == 559,
              "collect-skill-count notification id changed");
static_assert(oldsrv::config::kCharacterJobKnight == 12,
              "Knight must remain direct job id 12");
static_assert(oldsrv::config::kCharacterJobCount == 13,
              "playable job domain must remain direct count 13");

bool FinalizeAndCommit(PacketGuard& destination,
                       PacketGuard& candidate,
                       int expected_body_size) {
    if (!destination.get() || !candidate.get() || expected_body_size < 0 ||
        destination.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.get_index() !=
            PacketBuf::PACKET_HEADER_SIZE + expected_body_size ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        candidate.finalize(true) == 0 || !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    destination.get()->copy(*candidate.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool BuildEmptyNotification(PacketGuard& destination, int notification_id) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                             notification_id) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination, candidate, kEmptyNotificationBodySize);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: Client_SendTutorialLevelUpCommand @0x019F1420
// begins CMD484 at 0x019F150D and finalizes at 0x019F151E without a writer.
bool ReadTutorialLevelUpRequest(PacketBuf& source) {
    return source.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE &&
           source.is_business_read_complete();
}

// CLIENT_IDA_EVIDENCE: Client_HandleMaxLevelLetheRewardNotification
// @0x0072EE80 performs no Packet_Read* call.  Released 0828 used semantic
// packet 258; its packet 259 was ITEM_EFFECT and is intentionally not reused.
bool BuildMaxLevelLetheRewardNotification(PacketGuard& destination) {
    return BuildEmptyNotification(
        destination, ENUM_NOTIPACKET_MAX_LEVEL_LETHE_REWARD);
}

// CLIENT_IDA_EVIDENCE: Client_HandleManageLevelUpNotification @0x00A8EE70
// and its business helper @0x00A8EBF0 perform no Packet_Read* call.
bool BuildManageLevelUpNotification(PacketGuard& destination) {
    return BuildEmptyNotification(
        destination, ENUM_NOTIPACKET_MANAGE_LEVEL_UP);
}

// CLIENT_IDA_EVIDENCE: Client_HandleCollectSkillCountInfoNotification
// @0x005E64B0 reads u32 current at 0x005E64BA and u32 required at 0x005E64C3.
bool BuildCollectSkillCountInfoNotification(
    PacketGuard& destination,
    uint32_t current_skill_count,
    uint32_t required_skill_count) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_COLLECT_SKILL_COUNT_INFO) != 1 ||
        candidate.put_int(static_cast<int>(current_skill_count)) != 1 ||
        candidate.put_int(static_cast<int>(required_skill_count)) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination, candidate, kCollectSkillCountInfoBodySize);
}

}  // namespace character_level_up_sync_protocol
