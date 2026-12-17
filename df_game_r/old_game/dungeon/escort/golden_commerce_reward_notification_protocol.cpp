#include "old_game/dungeon/escort/golden_commerce_reward_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace golden_commerce {
namespace {

static_assert(ENUM_NOTIPACKET_GOLDEN_COMMERCE_REWARD == 483,
              "GOLDEN_COMMERCE_REWARD notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleGoldenCommerceRewardNotification @ VA
// 0x00BBC8E0 consumes exactly Packet_ReadInt32 @0x00BBC8F6,
// Packet_ReadByte @0x00BBC901 and Packet_ReadInt32 @0x00BBC90A, then commits
// the three values to the client reward state at offsets 0, 4 and 8.
bool BuildGoldenCommerceRewardNotification(
    PacketGuard& destination,
    uint32_t reward_gold,
    uint8_t authoritative_percent,
    uint32_t server_result_token) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_GOLDEN_COMMERCE_REWARD) != 1 ||
        scratch.put_int(reward_gold) != 1 ||
        scratch.put_byte(authoritative_percent) != 1 ||
        scratch.put_int(server_result_token) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace golden_commerce
