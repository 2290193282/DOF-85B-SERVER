#ifndef OLDSRV_INCREASE_CHANCE_LOTTERY_PROTOCOL_H_
#define OLDSRV_INCREASE_CHANCE_LOTTERY_PROTOCOL_H_

#include <stddef.h>
#include <stdint.h>
#include <cstring>

#include "old_game/activity/reward/lottery_goal_notification_protocol.h"
#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace increase_chance_lottery_protocol {

const uint32_t kBoxItemId = 10007572u;
const size_t kPrizeCount = 10u;

struct ResetRequest {
    int32_t slot;
    uint32_t item_id;
};
static_assert(sizeof(ResetRequest) == 8u, "Fury request suffix must stay eight bytes");
static_assert(sizeof(activity::reward::IncreaseChanceLotteryRecord) == 24u &&
              sizeof(activity::reward::IncreaseChanceLotteryAllNotification) == 204u,
              "Fury NOTI922 must retain eight24-byte records and12-byte header");

// CN12 4FD0C0 sends 24 bytes. Only offsets16/20 are initialized by the
// sender; the leading16 are incidental stack data, not identity or money.
// Neither this reader nor its callers may trust those bytes as credentials.
inline bool ReadResetRequest(PacketBuf& packet, ResetRequest* output) {
    if (!output) return false;
    const int original = packet.get_index();
    char unused_prefix[16];
    ResetRequest parsed = {};
    if (packet.get_binary(unused_prefix, sizeof(unused_prefix)) != 1 ||
        packet.get_int(parsed.slot) != 1 || packet.get_int(parsed.item_id) != 1 ||
        parsed.slot < 0 || parsed.item_id != kBoxItemId ||
        !packet.is_business_read_complete()) {
        packet.set_index(original);
        return false;
    }
    *output = parsed;
    return true;
}

namespace detail {
inline bool ValidateOrder(const uint8_t* order, size_t length, int selected) {
    if (!order || length != kPrizeCount ||
        (selected != -1 && (selected < 1 || selected > 10))) return false;
    unsigned seen = 0u;
    bool ended = false;
    for (size_t i = 0; i < kPrizeCount; ++i) {
        const unsigned prize = order[i];
        if (prize == 0u) { ended = true; continue; }
        if (ended || prize > kPrizeCount || (seen & (1u << prize)) != 0u)
            return false;
        seen |= 1u << prize;
    }
    // 4FD350 clears the highlight if the obtained count is zero. A selected
    // prize must therefore actually exist in this display snapshot.
    return selected == -1 || (seen & (1u << selected)) != 0u;
}

inline bool Finish(PacketGuard& destination, PacketGuard& scratch) {
    if (!destination.get() || !scratch.get() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE ||
        scratch.finalize(true) == 0 || !scratch.is_finallized() ||
        scratch.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) return false;
    destination.get()->copy(*scratch.get());
    return destination.is_finallized() &&
           destination.getLastError() == PacketBuf::PACKETBUF_ERROR_NONE;
}
}

// NOTI922: three i32 fields then 8*(i32 itemID + 20 bytes). 4FE290 derives
// prize count10 from PVF triples, independently of its automatic-reset count9.
// 4FD350 scans the first10 bytes as ordered 1-based prize numbers; it is not
// a bitmask. 4F1D80 initializes all records and unused tails to zero.
inline bool BuildState(PacketGuard& destination,
                       const uint8_t (&order)[10], int selected_prize = -1) {
    if (!detail::ValidateOrder(order, sizeof(order), selected_prize)) return false;
    activity::reward::IncreaseChanceLotteryAllNotification state = {};
    state.mode = 2;  // Native reader's constructor default; mode is not branched on.
    state.selected_key = kBoxItemId;
    state.selected_value = selected_prize;
    state.records[0].discriminator = kBoxItemId;
    std::memcpy(state.records[0].opaque_tail, order, sizeof(order));
    return activity::reward::BuildIncreaseChanceLotteryAllNotification(destination, state);
}

// 4FD190 reads20 bytes only after the common success byte. +4 status0 starts
// the reset effect; +8 is AUTOMATIC, proven by DSTR73288("%d ... auto reset")
// and the argument from UI+300 (threshold9), not manual purchase cost.
// Failure uses the ordinary 0/error envelope and carries no20-byte body.
inline bool BuildResetReply(PacketGuard& destination, bool success,
                            bool automatic_reset, int32_t source_slot = -1,
                            uint8_t error = 19u) {
    if (!destination.get() || (success && source_slot < -1) ||
        (!success && (automatic_reset || error == 0u))) return false;
    PacketBuf storage;
    PacketGuard scratch(&storage);
    if (scratch.put_header(ENUM_PACKETCLASS_CMDPACKET,
            ENUM_CMDPACKET_INCREASE_CHANCE_LOTTERY_RESET) != 1 ||
        scratch.put_byte(success ? 1 : 0) != 1) return false;
    if (!success) {
        return scratch.put_byte(error) == 1 && detail::Finish(destination, scratch);
    }
    const char zero_padding[3] = {0, 0, 0};
    if (scratch.put_int(0) != 1 || // Unused native object/header field; never a pointer.
        scratch.put_int(0) != 1 || // Inner business status: reset succeeded.
        scratch.put_byte(automatic_reset ? 1 : 0) != 1 ||
        scratch.put_binary(zero_padding, sizeof(zero_padding)) != 1 ||
        scratch.put_int(source_slot) != 1 || scratch.put_int(kBoxItemId) != 1)
        return false;
    return detail::Finish(destination, scratch);
}

}  // namespace increase_chance_lottery_protocol
#endif
