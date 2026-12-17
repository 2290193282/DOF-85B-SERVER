#include "old_game/economy/inventory/special_item_routing_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/packet_buf.h"
#include "infra/network/packet/packet_guard.h"

namespace special_item_routing_protocol {
namespace {

static_assert(ENUM_NOTIPACKET_SELECT_ROUTING == 284,
              "routing-selection notification id changed");
static_assert(ENUM_NOTIPACKET_ROUTING_RESULT == 285,
              "routing-result notification id changed");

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

// CLIENT_IDA_EVIDENCE: HandleNotiSelectRouting @ 0x00B45650 consumes one i32.
bool BuildSelectionNotification(PacketGuard& destination,
                                int32_t routing_item_id) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_SELECT_ROUTING) != 1 ||
        scratch.put_int(routing_item_id) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: HandleNotiRoutingResult @ 0x00B30380 result kind 0
// consumes exactly u8 reason + i32 routing id after the discriminator.
bool BuildFailureResultNotification(PacketGuard& destination,
                                    uint8_t reason,
                                    int32_t routing_unique_id) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ROUTING_RESULT) != 1 ||
        scratch.put_byte(0) != 1 ||
        scratch.put_byte(static_cast<int>(reason)) != 1 ||
        scratch.put_int(routing_unique_id) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

// CLIENT_IDA_EVIDENCE: the same handler's result kind 1 consumes u8 seat,
// i32 routing id, u8 item space and u16 inventory slot.
bool BuildSuccessResultNotification(PacketGuard& destination,
                                    uint8_t selected_seat,
                                    int32_t routing_unique_id,
                                    uint8_t item_space,
                                    uint16_t inventory_slot) {
    if (!destination.get()) {
        return false;
    }
    PacketBuf scratch_storage;
    PacketGuard scratch(&scratch_storage);
    if (!scratch.get() ||
        scratch.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                           ENUM_NOTIPACKET_ROUTING_RESULT) != 1 ||
        scratch.put_byte(1) != 1 ||
        scratch.put_byte(static_cast<int>(selected_seat)) != 1 ||
        scratch.put_int(routing_unique_id) != 1 ||
        scratch.put_byte(static_cast<int>(item_space)) != 1 ||
        scratch.put_short(static_cast<int>(inventory_slot)) != 1) {
        return false;
    }
    return FinalizeAndCommit(destination, scratch);
}

}  // namespace special_item_routing_protocol
