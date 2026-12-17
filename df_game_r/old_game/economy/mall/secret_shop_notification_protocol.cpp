#include "old_game/economy/mall/secret_shop_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"
#include "old_data/PVF/itemshop/secret_shop_script.h"

namespace secretshop {
namespace {

enum { kMaximumSecretShopItemCount = 255 };

static_assert(ENUM_NOTIPACKET_SECRET_SHOP_NPC == 279,
              "secret-shop NPC notification id changed");
static_assert(ENUM_NOTIPACKET_SECRET_SHOP_ITEM_LIST == 280,
              "secret-shop item-list notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleNotiSecretShopNpc @ 0x00B2EF90 consumes
// exactly one i32.  Value 1000 is a client display sentinel, not a different
// wire variant.
bool BuildSecretShopNpcNotification(PacketGuard& destination,
                                    int32_t npc_id) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SECRET_SHOP_NPC) != 1 ||
        scratch.put_int(npc_id) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiSecretShopItemList @ 0x00B3ACA0 reads
// i32 count and repeats the exact 22-byte SALE_INFO projection below.  The
// client loop index is u8, therefore the producer must cap count at 255.
bool BuildSecretShopItemListNotification(PacketGuard& destination,
                                         const SALE_INFO* items,
                                         size_t item_count) {
    if (!destination.get() || item_count > kMaximumSecretShopItemCount ||
        (item_count != 0u && !items)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SECRET_SHOP_ITEM_LIST) != 1 ||
        scratch.put_int(static_cast<int>(item_count)) != 1) {
        return false;
    }
    for (size_t index = 0u; index < item_count; ++index) {
        const SALE_INFO& item = items[index];
        if (scratch.put_int(item.item_index) != 1 ||
            scratch.put_byte(static_cast<int>(item.buy_rule)) != 1 ||
            scratch.put_int(item.price) != 1 ||
            scratch.put_int(item.value_0c) != 1 ||
            scratch.put_int(item.value_10) != 1 ||
            scratch.put_int(item.value_14) != 1 ||
            scratch.put_byte(static_cast<int>(item.event_item)) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace secretshop
