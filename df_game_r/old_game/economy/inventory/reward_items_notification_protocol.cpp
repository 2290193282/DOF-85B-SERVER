#include "old_game/economy/inventory/reward_items_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace reward_items_notification_protocol {

static_assert(ENUM_NOTIPACKET_REWARD_ITEMS == 467,
              "REWARD_ITEMS notification id changed");

// CLIENT_IDA_EVIDENCE: HandleRewardItemsNotification @ 0x00B42290 reads u8
// count followed by count pairs of i32 item id and i32 add-info.
bool BuildRewardItemsNotification(PacketGuard& destination,
                                  const RewardItemRecord* records,
                                  size_t record_count) {
    if (!destination.get() || record_count > 0xffu ||
        (record_count != 0u && !records)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_REWARD_ITEMS) != 1 ||
        scratch.put_byte(static_cast<int>(record_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < record_count; ++index) {
        if (scratch.put_int(records[index].item_id) != 1 ||
            scratch.put_int(records[index].add_info) != 1) {
            return false;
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

}  // namespace reward_items_notification_protocol
