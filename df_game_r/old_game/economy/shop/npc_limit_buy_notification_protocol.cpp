#include "old_game/economy/shop/npc_limit_buy_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace npc_limit_buy_notification_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_LIMIT_NPC_BUY_ITEM_CHANGE_INFO == 402,
              "LIMIT_NPC_BUY_ITEM_CHANGE_INFO notification id changed");
static_assert(ENUM_NOTIPACKET_LIMIT_NPC_BUY_ITEM_INFO_ALL == 404,
              "LIMIT_NPC_BUY_ITEM_INFO_ALL notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleNotiLimitNpcBuyItemChangeInfo @ 0x008553A0
// reads exactly two i32 values and immediately refreshes the shop view.
bool BuildLimitNpcBuyItemChangeInfoNotification(
    PacketGuard& destination,
    int32_t item_id,
    int32_t remaining_count) {
    if (!destination.get() || item_id <= 0 || remaining_count < 0) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_LIMIT_NPC_BUY_ITEM_CHANGE_INFO) != 1 ||
        scratch.put_int(static_cast<int>(item_id)) != 1 ||
        scratch.put_int(static_cast<int>(remaining_count)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiLimitNpcBuyItemInfoAll @ 0x008552A0
// reads u32 count and count repetitions of {i32 item_id,i32 remaining_count}.
bool BuildLimitNpcBuyItemInfoAllNotification(
    PacketGuard& destination,
    const LimitNpcBuyRemainingEntry* entries,
    size_t entry_count) {
    if (!destination.get() || entry_count > kMaximumLimitNpcBuyEntries ||
        (entry_count != 0u && !entries)) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    bool built = scratch.put_header(
                     ENUM_PACKETCLASS_NOTIPACKET,
                     ENUM_NOTIPACKET_LIMIT_NPC_BUY_ITEM_INFO_ALL) == 1 &&
                 scratch.put_int(static_cast<int>(entry_count)) == 1;
    for (size_t index = 0u; built && index < entry_count; ++index) {
        if (entries[index].item_id <= 0 ||
            entries[index].remaining_count < 0) {
            return false;
        }
        built = scratch.put_int(
                    static_cast<int>(entries[index].item_id)) == 1 &&
                scratch.put_int(
                    static_cast<int>(entries[index].remaining_count)) == 1;
    }
    return built && FinalizeAndCommit(destination, scratch);
}

}  // namespace npc_limit_buy_notification_protocol
