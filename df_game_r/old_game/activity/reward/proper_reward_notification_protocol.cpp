#include "old_game/activity/reward/proper_reward_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace proper_reward_notification_protocol {

static_assert(ENUM_NOTIPACKET_PROPER_REWARD_INFO == 868,
              "PROPER_REWARD_INFO notification id changed");

// CLIENT_IDA_EVIDENCE: HandleNotiProperRewardInfo @ 0x00B70A50 performs no
// packet read.  The notification is a zero-body presentation trigger.
bool BuildProperRewardInfoNotification(PacketGuard& destination) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_PROPER_REWARD_INFO) != 1 ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

// CLIENT_IDA_EVIDENCE: HandleNotiProperDungeonClearRewardInfo @ 0x004E95E0
// consumes exactly four u8 values.  Only the first byte is booleanized by the
// client; the other three stay order-based until the event owner is restored.
bool BuildProperDungeonClearRewardInfoNotification(
    PacketGuard& destination,
    const ProperDungeonClearRewardInfoNotification& notification) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_PROPER_DUNGEON_CLEAR_REWARD_INFO) != 1 ||
        scratch.put_byte(static_cast<int>(notification.reward_state)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.value_01)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.value_02)) != 1 ||
        scratch.put_byte(static_cast<int>(notification.value_03)) != 1 ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace proper_reward_notification_protocol
