#include "old_game/activity/schedule/fatigue_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace fatigue_notification_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_MEMBER_BONUS_FATIGUE_LIMIT == 299,
              "member-bonus fatigue-limit notification id changed");
static_assert(ENUM_NOTIPACKET_RECOVERY_FATIGUE == 856,
              "recovery-fatigue notification id changed");
static_assert(ENUM_NOTIPACKET_RECOVERY_FATIGUE_USE == 857,
              "recovery-fatigue-use notification id changed");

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

bool BeginNotification(PacketGuard& candidate, int notification_id) {
    return candidate.get() &&
           candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                                notification_id) == 1;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: Client_HandleMemberBonusFatigueLimitNotification
// @0x00B6ADB0 has no Packet_Read call; the packet-specific body is empty.
bool BuildMemberBonusFatigueLimitNotification(PacketGuard& destination) {
    PacketBuf candidate_storage;
    PacketGuard candidate(&candidate_storage);
    if (!BeginNotification(
            candidate, ENUM_NOTIPACKET_MEMBER_BONUS_FATIGUE_LIMIT)) {
        return false;
    }
    return FinalizeAndCommit(destination, candidate, 0);
}

// CLIENT_IDA_EVIDENCE: Client_HandleRecoveryFatigueNotification
// @0x00B467B0 reads exactly recovery_fatigue_enabled:u8 at 0x00B467BE and
// stores the predicate (value > 0) in g_recovery_fatigue_enabled.
bool BuildRecoveryFatigueNotification(
    PacketGuard& destination,
    uint8_t recovery_fatigue_enabled) {
    PacketBuf candidate_storage;
    PacketGuard candidate(&candidate_storage);
    if (!BeginNotification(candidate, ENUM_NOTIPACKET_RECOVERY_FATIGUE) ||
        candidate.put_byte(
            static_cast<int>(recovery_fatigue_enabled)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, candidate, 1);
}

// CLIENT_IDA_EVIDENCE: Client_HandleRecoveryFatigueUseNotification
// @0x00B4C080 reads exactly recovered_fatigue_amount:u16le at 0x00B4C0A4.
bool BuildRecoveryFatigueUseNotification(
    PacketGuard& destination,
    uint16_t recovered_fatigue_amount) {
    PacketBuf candidate_storage;
    PacketGuard candidate(&candidate_storage);
    if (!BeginNotification(candidate, ENUM_NOTIPACKET_RECOVERY_FATIGUE_USE) ||
        candidate.put_short(
            static_cast<int>(recovered_fatigue_amount)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, candidate, 2);
}

}  // namespace fatigue_notification_protocol
