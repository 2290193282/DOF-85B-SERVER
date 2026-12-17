#include "old_game/player/core/player_state_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"

namespace player_state_notification {
namespace {

static_assert(ENUM_NOTIPACKET_HAS_NO_GO_WITH_APC_QUEST_IN_PARTY == 168,
              "APC quest notification id changed");
static_assert(ENUM_NOTIPACKET_LOAD_COOLTIME_ITEM_INFO == 172,
              "cool-time item notification id changed");
static_assert(ENUM_NOTIPACKET_GAME_OPTION == 173,
              "game-option notification id changed");
static_assert(ENUM_NOTIPACKET_LOAD_EFFECT_ITEM_INFO == 174,
              "effect-item notification id changed");
static_assert(ENUM_NOTIPACKET_SHOP_COIN_EVENT == 177,
              "shop-coin notification id changed");
static_assert(ENUM_NOTIPACKET_SET_DURABILITY == 179,
              "durability notification id changed");
static_assert(ENUM_NOTIPACKET_ONE_DAY_LETHE_INIT == 180,
              "one-day Lethe notification id changed");

bool FinalizeAndCommit(PacketBuf& destination, PacketBuf& scratch) {
    if (scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    destination.copy(scratch);
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}

bool BuildContinuousItemNotification(PacketBuf& destination,
                                     ENUM_NOTIPACKET packet_id,
                                     const ContinuousItemEntry* entries,
                                     uint32_t entry_count) {
    if (entry_count > 0xffu ||
        (entry_count != 0u && !entries)) {
        return false;
    }

    PacketBuf scratch;
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) != 1 ||
        scratch.put_byte(static_cast<int>(entry_count)) != 1) {
        return false;
    }
    for (uint32_t index = 0; index < entry_count; ++index) {
        if (scratch.put_int(entries[index].item_index) != 1 ||
            scratch.put_int(entries[index].remaining_seconds) != 1) {
            return false;
        }
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace

// CLIENT_IDA_EVIDENCE: registered NOTI168 handler VA 0x00B46EC0
// consumes exactly u16 quest_index.
bool BuildHasNoGoWithApcQuestInPartyNotification(PacketBuf& destination,
                                                  uint16_t quest_index) {
    PacketBuf scratch;
    if (scratch.put_header(
            ENUM_PACKETCLASS_NOTIPACKET,
            ENUM_NOTIPACKET_HAS_NO_GO_WITH_APC_QUEST_IN_PARTY) != 1 ||
        scratch.put_short(quest_index) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: registered NOTI172 handler VA 0x00B5EE80
// consumes u8 count followed by count * (i32 item_index, i32 seconds).
bool BuildLoadCoolTimeItemInfoNotification(
    PacketBuf& destination,
    const ContinuousItemEntry* entries,
    uint32_t entry_count) {
    return BuildContinuousItemNotification(
        destination,
        ENUM_NOTIPACKET_LOAD_COOLTIME_ITEM_INFO,
        entries,
        entry_count);
}

// CLIENT_IDA_EVIDENCE: registered NOTI173 handler VA 0x00B44C60
// dispatches three length-prefixed blobs.  The current runtime and DB payload
// use the full 0x74-byte ETC extent; the two quick-chat blobs retain their
// 0x12c-byte extent.  Previous 0x4c-byte database rows are expanded before
// reaching this single-layout wire builder.
bool BuildGameOptionNotification(PacketBuf& destination,
                                 const uint8_t* etc_option,
                                 uint32_t etc_option_size,
                                 const uint8_t* first_quick_chat,
                                 uint32_t first_quick_chat_size,
                                 const uint8_t* second_quick_chat,
                                 uint32_t second_quick_chat_size) {
    if (!etc_option || !first_quick_chat ||
        !second_quick_chat ||
        etc_option_size != kGameEtcOptionWireSize ||
        first_quick_chat_size != kQuickChatOptionWireSize ||
        second_quick_chat_size != kQuickChatOptionWireSize) {
        return false;
    }

    PacketBuf scratch;
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_GAME_OPTION) != 1 ||
        scratch.put_int(kGameEtcOptionWireSize) != 1 ||
        scratch.put_binary(reinterpret_cast<const char*>(etc_option),
                           static_cast<int>(etc_option_size)) != 1) {
        return false;
    }
    if (scratch.put_int(kQuickChatOptionWireSize) != 1 ||
        scratch.put_binary(reinterpret_cast<const char*>(first_quick_chat),
                           kQuickChatOptionWireSize) != 1 ||
        scratch.put_int(kQuickChatOptionWireSize) != 1 ||
        scratch.put_binary(reinterpret_cast<const char*>(second_quick_chat),
                           kQuickChatOptionWireSize) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: registered NOTI174 handler VA 0x00B5EF50
// consumes u8 count followed by count * (i32 item_index, i32 seconds).
bool BuildLoadEffectItemInfoNotification(
    PacketBuf& destination,
    const ContinuousItemEntry* entries,
    uint32_t entry_count) {
    return BuildContinuousItemNotification(
        destination,
        ENUM_NOTIPACKET_LOAD_EFFECT_ITEM_INFO,
        entries,
        entry_count);
}

// CLIENT_IDA_EVIDENCE: registered NOTI177 handler VA 0x00B65FB0
// consumes exactly one byte; the 0828 missing-coin i32 tail no longer exists.
bool BuildShopCoinEventNotification(PacketBuf& destination,
                                    uint8_t open_coin_state) {
    PacketBuf scratch;
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SHOP_COIN_EVENT) != 1 ||
        scratch.put_byte(open_coin_state) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: registered NOTI179 handler VA 0x00B4AD70
// consumes exactly one i32 durability rate.
bool BuildSetDurabilityNotification(PacketBuf& destination,
                                    int32_t durability_rate) {
    PacketBuf scratch;
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SET_DURABILITY) != 1 ||
        scratch.put_int(durability_rate) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: registered NOTI180 handler VA 0x00B4AE50
// consumes exactly u8 operation followed by u8 skill_tree_number.
bool BuildOneDayLetheInitNotification(PacketBuf& destination,
                                      uint8_t operation,
                                      uint8_t skill_tree_number) {
    PacketBuf scratch;
    if (scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ONE_DAY_LETHE_INIT) != 1 ||
        scratch.put_byte(operation) != 1 ||
        scratch.put_byte(skill_tree_number) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace player_state_notification
