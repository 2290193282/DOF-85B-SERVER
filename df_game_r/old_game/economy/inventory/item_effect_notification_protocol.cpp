#include "old_game/economy/inventory/item_effect_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

namespace item_effect_notification {
namespace {

enum { kMaximumEntryCount = 0xff };

static_assert(ENUM_NOTIPACKET_ADD_EFFECT_ITEM_INFO == 257,
              "add-effect-item notification id changed");
static_assert(ENUM_NOTIPACKET_ITEM_EFFECT == 260,
              "item-effect notification id changed");

bool FinalizeAndCommit(PacketBuf& destination, PacketBuf& scratch) {
    if (scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.clear();
    destination.copy(scratch);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered NOTI257 handler VA 0x00B5F060 reads
// u8 count followed by count * {i32 effect_item_id, i32 update_parameter}.
bool BuildAddEffectItemInfoNotification(
    PacketBuf& destination,
    const EffectItemInfoEntry* entries,
    size_t entry_count) {
    if ((entry_count != 0u && !entries) ||
        entry_count > static_cast<size_t>(kMaximumEntryCount)) {
        return false;
    }

    PacketBuf scratch;
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ADD_EFFECT_ITEM_INFO) != 1 ||
        scratch.put_byte(static_cast<int>(entry_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < entry_count; ++index) {
        if (scratch.put_int(entries[index].effect_item_id) != 1 ||
            scratch.put_int(entries[index].effect_value_or_duration) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: registered NOTI260 handler VA 0x00B60420 consumes
// exactly u16 user_unique_id and i32 effect_id.  It has no one-byte reason
// form; the restored party writer for that form belongs to NOTI261.
bool BuildItemEffectNotification(PacketBuf& destination,
                                 uint16_t user_unique_id,
                                 int32_t effect_id) {
    PacketBuf scratch;
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ITEM_EFFECT) != 1 ||
        scratch.put_short(static_cast<int>(user_unique_id)) != 1 ||
        scratch.put_int(effect_id) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace item_effect_notification
