#include "old_game/player/core/action_point_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace action_point_notification_protocol {

static_assert(ENUM_NOTIPACKET_ACTION_POINT_ACTION_CLEAR == 669,
              "ACTION_POINT_ACTION_CLEAR notification id changed");
static_assert(ENUM_NOTIPACKET_ACTION_POINT_LIST_STATE == 670,
              "ACTION_POINT_LIST_STATE notification id changed");

// CLIENT_IDA_EVIDENCE: HandleActionPointActionClearNotification @ 0x00B30810
// reads one fixed 11-byte body with the declared little-endian layout.
bool BuildActionPointActionClearNotification(
    PacketGuard& destination,
    int32_t action_group_index,
    int32_t action_value_or_reserved,
    uint16_t action_index,
    bool clear_state) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_ACTION_POINT_ACTION_CLEAR) != 1 ||
        scratch.put_int(action_group_index) != 1 ||
        scratch.put_int(action_value_or_reserved) != 1 ||
        scratch.put_short(static_cast<int>(action_index)) != 1 ||
        scratch.put_byte(clear_state ? 1 : 0) != 1 ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

// CLIENT_IDA_EVIDENCE: HandleActionPointListStateNotification @ 0x00B47BF0
// reads the fixed 17-byte prefix, then record_count fixed 11-byte records.
bool BuildActionPointListStateNotification(
    PacketGuard& destination,
    uint32_t charac_no,
    uint32_t action_point_sum,
    uint8_t reward_medal,
    const uint8_t reward_item_state[kActionPointRewardStateCount],
    const ActionPointListRecord* records,
    size_t record_count) {
    if (!destination.get() || !reward_item_state ||
        record_count > kMaximumActionPointRecords ||
        (record_count != 0u && !records)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ACTION_POINT_LIST_STATE) != 1 ||
        scratch.put_int(static_cast<int>(charac_no)) != 1 ||
        scratch.put_int(static_cast<int>(action_point_sum)) != 1 ||
        scratch.put_byte(static_cast<int>(reward_medal)) != 1) {
        return false;
    }
    for (size_t index = 0u;
         index < static_cast<size_t>(kActionPointRewardStateCount);
         ++index) {
        if (scratch.put_byte(static_cast<int>(reward_item_state[index])) != 1) {
            return false;
        }
    }
    if (scratch.put_int(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        const ActionPointListRecord& record = records[index];
        if (scratch.put_short(static_cast<int>(record.action_index)) != 1 ||
            scratch.put_int(static_cast<int>(record.action_group_index)) != 1) {
            return false;
        }
        for (size_t state = 0u; state < 5u; ++state) {
            if (scratch.put_byte(
                    static_cast<int>(record.clear_state[state])) != 1) {
                return false;
            }
        }
    }
    if (scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace action_point_notification_protocol
