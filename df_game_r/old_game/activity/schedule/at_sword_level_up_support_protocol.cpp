#include "old_game/activity/schedule/at_sword_level_up_support_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

#include <memory>
#include <new>

namespace at_sword_level_up_support_protocol {
namespace {

static_assert(
    ENUM_NOTIPACKET_SUPPORT_ATSWORD_LEVEL_UP_ATTANDANCE_STATUS == 795,
    "at-sword level-up attendance notification id changed");
static_assert(
    ENUM_NOTIPACKET_SUPPORT_ATSWORD_LEVEL_UP_FULL_LEVEL_REWARD == 796,
    "at-sword full-level reward notification id changed");
static_assert(sizeof(AttendanceStatusNotification) ==
                  kAttendanceStatusBodySize,
              "NOTI795 body must retain the clean-client wire size");
static_assert(sizeof(FullLevelRewardNotification) ==
                  kFullLevelRewardBodySize,
              "NOTI796 body must retain the clean-client wire size");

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

}  // namespace

// CLIENT_IDA_EVIDENCE:
// Client_HandleNotiSupportAtSwordLevelUpAttendanceStatus
// @0x00916490 reads exactly 0x2C bytes at 0x009164B0 and copies the complete
// object to the client event controller at 0x009164E6.
bool BuildAttendanceStatusNotification(
    PacketGuard& destination,
    const AttendanceStatusNotification& notification) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_SUPPORT_ATSWORD_LEVEL_UP_ATTANDANCE_STATUS) != 1 ||
        candidate.put_binary(
            reinterpret_cast<const char*>(notification.opaque_body),
            kAttendanceStatusBodySize) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination, candidate, kAttendanceStatusBodySize);
}

// CLIENT_IDA_EVIDENCE:
// Client_HandleNotiSupportAtSwordLevelUpFullLevelReward
// @0x00916540 reads exactly 0x10 bytes at 0x00916571.  Branches use the four
// dwords without any additional packet reader.
bool BuildFullLevelRewardNotification(
    PacketGuard& destination,
    const FullLevelRewardNotification& notification) {
    std::unique_ptr<PacketBuf> candidate_storage(new (std::nothrow) PacketBuf);
    if (!candidate_storage.get()) {
        return false;
    }

    PacketGuard candidate(candidate_storage.get());
    if (candidate.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_SUPPORT_ATSWORD_LEVEL_UP_FULL_LEVEL_REWARD) != 1 ||
        candidate.put_int(static_cast<int>(notification.field0)) != 1 ||
        candidate.put_int(static_cast<int>(notification.field1)) != 1 ||
        candidate.put_int(static_cast<int>(notification.field2)) != 1 ||
        candidate.put_int(static_cast<int>(notification.field3)) != 1) {
        return false;
    }
    return FinalizeAndCommit(
        destination, candidate, kFullLevelRewardBodySize);
}

}  // namespace at_sword_level_up_support_protocol
