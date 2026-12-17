#include "old_game/economy/mall/cera_special_item_notification_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/packet_buf.h"

namespace cera_special_item_notification {
namespace {

bool IsWordPayloadType(uint16_t special_item_type) {
    return special_item_type == 1u || special_item_type == 7u ||
           special_item_type == 11u || special_item_type == 14u;
}

bool IsPremiumPayloadType(uint16_t special_item_type) {
    return special_item_type == 2u || special_item_type == 4u;
}

bool FinalizeAndPublish(InterfacePacketBuf& destination,
                        PacketBuf& candidate) {
    PacketBuf* const destination_packet = destination.get();
    if (!destination_packet || !candidate.finalize(true) ||
        !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }
    (void)destination_packet->clear();
    destination_packet->copy(candidate);
    return destination_packet->is_finallized() &&
           destination_packet->getLastError() ==
               PacketBuf::PACKETBUF_ERROR_NONE &&
           destination_packet->get_len() == candidate.get_len();
}

bool Begin(PacketBuf& candidate, uint16_t special_item_type) {
    return candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET,
                                ENUM_NOTIPACKET_CERA_SPECIALITEM) == 1 &&
           candidate.put_short(special_item_type) == 1;
}

}  // namespace

bool BuildValueNotification(InterfacePacketBuf& destination,
                            uint16_t special_item_type,
                            uint16_t value) {
    if (!IsWordPayloadType(special_item_type)) {
        return false;
    }
    PacketBuf candidate;
    if (!Begin(candidate, special_item_type) ||
        candidate.put_short(value) != 1) {
        return false;
    }
    return FinalizeAndPublish(destination, candidate);
}

bool BuildPremiumNotification(InterfacePacketBuf& destination,
                              uint16_t special_item_type,
                              uint8_t premium_type,
                              int64_t premium_interval) {
    if (!IsPremiumPayloadType(special_item_type)) {
        return false;
    }
    PacketBuf candidate;
    if (!Begin(candidate, special_item_type) ||
        candidate.put_byte(premium_type) != 1) {
        return false;
    }

    // The target reads an opaque eight-byte little-endian value.  Writing
    // every byte explicitly prevents the 0828 i32 owner value from leaving a
    // stale or uninitialized high dword in the DNF12 frame.
    const uint64_t encoded_interval =
        static_cast<uint64_t>(premium_interval);
    for (unsigned int byte_index = 0; byte_index < 8u; ++byte_index) {
        if (candidate.put_byte(static_cast<uint8_t>(
                encoded_interval >> (byte_index * 8u))) != 1) {
            return false;
        }
    }
    return FinalizeAndPublish(destination, candidate);
}

bool BuildByteValueNotification(InterfacePacketBuf& destination,
                                uint16_t special_item_type,
                                uint8_t value) {
    if (special_item_type != 8u) {
        return false;
    }
    PacketBuf candidate;
    if (!Begin(candidate, special_item_type) ||
        candidate.put_byte(value) != 1) {
        return false;
    }
    return FinalizeAndPublish(destination, candidate);
}

bool BuildTypeOnlyNotification(InterfacePacketBuf& destination,
                               uint16_t special_item_type) {
    if (IsWordPayloadType(special_item_type) ||
        IsPremiumPayloadType(special_item_type) ||
        special_item_type == 8u) {
        return false;
    }
    PacketBuf candidate;
    if (!Begin(candidate, special_item_type)) {
        return false;
    }
    return FinalizeAndPublish(destination, candidate);
}

}  // namespace cera_special_item_notification

