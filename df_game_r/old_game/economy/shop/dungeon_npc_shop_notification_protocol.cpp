#include "old_game/economy/shop/dungeon_npc_shop_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace dungeon_npc_shop_protocol {
namespace {

enum { kMaximumItemRecordCount = 255 };

static_assert(ENUM_NOTIPACKET_DUNGEON_NPC_SHOP_NPC == 786,
              "dungeon NPC shop notification id changed");
static_assert(ENUM_NOTIPACKET_DUNGEON_NPC_SHOP_ITEM_LIST == 787,
              "dungeon NPC shop item-list notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleNotiDungeonNpcShopNpc @ 0x00B2EFE0
// consumes exactly one little-endian i32 and publishes it to the dungeon-shop
// controller without any conditional tail.
bool BuildNpcNotification(PacketGuard& destination, int32_t npc_id) {
    if (!destination.get()) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_DUNGEON_NPC_SHOP_NPC) != 1 ||
        scratch.put_int(npc_id) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiDungeonNpcShopItemList @ 0x00B3AF50
// consumes i32 count followed by count exact 20-byte records.  Its loop index
// is u8 even though the count is i32, so counts above 255 would wrap forever.
bool BuildItemListNotification(
    PacketGuard& destination,
    const ItemListRecord* records,
    size_t record_count) {
    if (!destination.get() || record_count > kMaximumItemRecordCount ||
        (record_count != 0u && !records)) {
        return false;
    }

    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_DUNGEON_NPC_SHOP_ITEM_LIST) != 1 ||
        scratch.put_int(static_cast<int>(record_count)) != 1) {
        return false;
    }

    for (size_t index = 0u; index < record_count; ++index) {
        const ItemListRecord& record = records[index];
        if (scratch.put_int(record.item_id) != 1 ||
            scratch.put_int(record.opaque_value_04) != 1 ||
            scratch.put_int(record.opaque_value_08) != 1 ||
            scratch.put_int(record.opaque_value_0c) != 1 ||
            scratch.put_byte(static_cast<int>(record.opaque_value_10)) != 1 ||
            scratch.put_byte(static_cast<int>(record.opaque_value_11)) != 1 ||
            scratch.put_byte(static_cast<int>(record.opaque_value_12)) != 1 ||
            scratch.put_byte(static_cast<int>(record.opaque_value_13)) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace dungeon_npc_shop_protocol
