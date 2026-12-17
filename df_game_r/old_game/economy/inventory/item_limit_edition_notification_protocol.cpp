#include "old_game/economy/inventory/item_limit_edition_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

namespace item_limit_edition_notification {
namespace {

enum {
    kInfoMode = 0,
    kRemoveMode = 1,
    kMaximumEntryCount = 0xff,
};

static_assert(ENUM_NOTIPACKET_ITEM_LIMIT_EDITION_INFO == 225,
              "item-limit-edition notification id changed");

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

bool BeginNotification(PacketBuf& scratch, int mode, size_t entry_count) {
    return entry_count <= static_cast<size_t>(kMaximumEntryCount) &&
           scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                              ENUM_NOTIPACKET_ITEM_LIMIT_EDITION_INFO) == 1 &&
           scratch.put_byte(mode) == 1 &&
           scratch.put_byte(static_cast<int>(entry_count)) == 1;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered NOTI225 handler VA 0x00B45010 reads
// u8 mode and u8 count.  Mode 0 repeats this exact 62-byte record; mode 1
// repeats only i32 IPG numbers.
bool BuildItemLimitEditionInfoNotification(
    PacketBuf& destination,
    const ItemLimitEditionInfoEntry* entries,
    size_t entry_count) {
    if ((entry_count != 0u && !entries) ||
        entry_count > static_cast<size_t>(kMaximumEntryCount)) {
        return false;
    }

    PacketBuf scratch;
    if (!BeginNotification(scratch, kInfoMode, entry_count)) {
        return false;
    }
    for (size_t index = 0u; index < entry_count; ++index) {
        const ItemLimitEditionInfoEntry& entry = entries[index];
        if (scratch.put_int(entry.ipg_no) != 1 ||
            scratch.put_int(entry.related_item_id) != 1 ||
            scratch.put_int(entry.related_item_count) != 1 ||
            scratch.put_byte(static_cast<int>(entry.avatar_type_select)) != 1 ||
            scratch.put_int(entry.price_cera) != 1 ||
            scratch.put_int(entry.price_gold) != 1 ||
            scratch.put_int(entry.current_sell_count) != 1 ||
            scratch.put_int(entry.total_sell_count) != 1 ||
            scratch.put_int(entry.featured_index) != 1 ||
            scratch.put_int(entry.remaining_seconds) != 1 ||
            scratch.put_int(entry.condition_value) != 1 ||
            scratch.put_byte(static_cast<int>(entry.character_job)) != 1 ||
            scratch.put_short(static_cast<int>(entry.character_level_begin)) != 1 ||
            scratch.put_short(static_cast<int>(entry.character_level_end)) != 1 ||
            scratch.put_int(entry.account_create_time_begin) != 1 ||
            scratch.put_int(entry.account_create_time_end) != 1 ||
            scratch.put_int(entry.character_create_time_begin) != 1 ||
            scratch.put_int(entry.character_create_time_end) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

bool BuildItemLimitEditionRemoveInfoNotification(
    PacketBuf& destination,
    const uint32_t* ipg_numbers,
    size_t entry_count) {
    if ((entry_count != 0u && !ipg_numbers) ||
        entry_count > static_cast<size_t>(kMaximumEntryCount)) {
        return false;
    }

    PacketBuf scratch;
    if (!BeginNotification(scratch, kRemoveMode, entry_count)) {
        return false;
    }
    for (size_t index = 0u; index < entry_count; ++index) {
        if (scratch.put_int(static_cast<int>(ipg_numbers[index])) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace item_limit_edition_notification
