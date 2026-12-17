#include "old_game/activity/return_user/return_user_reward_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/db/event/return_user_reward_db_contract.h"

namespace return_user_reward {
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

// CLIENT_IDA_EVIDENCE: UI sender 0x00A14030 selects CMD640 and writes no
// packet-specific body before finalizing the request.
bool ReadRewardRequest(PacketBuf& packet) {
    return packet.is_business_read_complete();
}

// CLIENT_IDA_EVIDENCE: registered CMD640 response handler 0x00B00380 reads
// no command-specific tail.  The common parser supplies u8 success and, only
// on failure, u8 error_code.
bool BuildRewardResponse(PacketGuard& destination,
                         bool is_success,
                         uint8_t error_code) {
    if (!destination.get()) return false;
    PacketBuf storage;
    PacketGuard scratch(&storage);
    if (scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
                           ENUM_CMDPACKET_RETURN_USER_REWARD_REQUEST) != 1 ||
        scratch.put_byte(is_success ? 1 : 0) != 1 ||
        (!is_success && scratch.put_byte(error_code) != 1)) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: registered NOTI565 handler 0x00B462F0 consumes one
// u8 and has exactly three accepted states: 0=not target, 1=eligible,
// 2=already received.
bool BuildRewardStateNotification(PacketGuard& destination,
                                  uint8_t reward_state) {
    if (!destination.get() ||
        reward_state > return_user_reward_db::kRewardStateReceived) {
        return false;
    }
    PacketBuf storage;
    PacketGuard scratch(&storage);
    if (scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_RETURN_USER_REWARD_STATE) != 1 ||
        scratch.put_byte(reward_state) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: DNF12 moved the legacy remaining-time notification
// from NOTI301 to registered NOTI304; its target handler consumes one u32.
bool BuildReturnUserRemainingTimeNotification(
    PacketGuard& destination, uint32_t remaining_seconds) {
    if (!destination.get()) return false;
    PacketBuf storage;
    PacketGuard scratch(&storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_RETURN_USER) != 1 ||
        scratch.put_int(static_cast<int>(remaining_seconds)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: DNF12 registers NOTI445 as the return-user login
// signal. The handler has no packet-specific field.
bool BuildReturnUserLoginNotification(PacketGuard& destination) {
    if (!destination.get()) return false;
    PacketBuf storage;
    PacketGuard scratch(&storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_RETURN_USER_LOGIN) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace return_user_reward
