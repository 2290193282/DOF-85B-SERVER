#include "old_game/economy/trade/private_store_notifications.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/packet_buf.h"

namespace private_store {

namespace {

enum {
    kStoreTitleMaximumEncodedLength = 40,
    kBuyerNameMaximumEncodedLength = 19,
};

bool IsValidEncodedText(const char* text,
                        size_t length,
                        size_t maximum_length) {
    return length <= maximum_length && (length == 0u || text != 0);
}

bool PutEncodedText(PacketBuf& packet, const char* text, size_t length) {
    if (length > static_cast<size_t>(0x7FFFFFFF)) {
        return false;
    }
    const int encoded_length = static_cast<int>(length);
    return packet.put_int(encoded_length) == 1 &&
           (encoded_length == 0 ||
             packet.put_str(text, encoded_length) == 1);
}

bool PutRawRandomOptionWire(
    PacketBuf& packet,
    const item_trade_notification::RawRandomOptionWire& raw) {
    if (raw.option_count > 3u || packet.put_byte(raw.option_count) != 1) {
        return false;
    }
    for (uint8_t index = 0u; index < raw.option_count; ++index) {
        if (packet.put_byte(raw.option_index[index]) != 1 ||
            packet.put_byte(raw.first_value[index]) != 1 ||
            packet.put_byte(raw.second_value[index]) != 1) {
            return false;
        }
    }
    if (raw.option_count == 0u) return true;
    if (packet.put_byte(raw.initial_seed) != 1 ||
        packet.put_byte(raw.changed_slot) != 1) {
        return false;
    }
    return raw.changed_slot == 0xffu ||
           (packet.put_byte(raw.changed_seed) == 1 &&
            packet.put_byte(raw.changed_option_index) == 1 &&
            packet.put_byte(raw.changed_first_value) == 1 &&
            packet.put_byte(raw.changed_second_value) == 1);
}

bool FinalizeAndPublish(InterfacePacketBuf& destination,
                        PacketBuf& candidate) {
    PacketBuf* const destination_packet = destination.get();
    if (!destination_packet) {
        return false;
    }
    if (!candidate.finalize(true) ||
        !candidate.is_finallized() ||
        candidate.getLastError() != PacketBuf::PACKETBUF_ERROR_NONE) {
        return false;
    }

    // No fallible operation remains after this point.  clear() resets the
    // destination error/encryption state and copy() publishes the finalized
    // frame in one bounded memory copy.
    (void)destination_packet->clear();
    destination_packet->copy(candidate);
    return destination_packet->is_finallized() &&
           destination_packet->getLastError() ==
               PacketBuf::PACKETBUF_ERROR_NONE &&
           destination_packet->get_len() == candidate.get_len();
}

bool BeginNotification(PacketBuf& candidate, int packet_id) {
    return candidate.put_header(ENUM_PACKETCLASS_NOTIPACKET, packet_id) == 1;
}

}  // namespace

bool BuildCreatePrivateStoreNotification(InterfacePacketBuf& packet,
                                         uint16_t store_owner_id,
                                         uint8_t village,
                                         uint8_t area,
                                         uint16_t display_position_x,
                                         uint16_t display_position_y,
                                         bool doll_created) {
    PacketBuf candidate;
    if (!BeginNotification(candidate,
                           ENUM_NOTIPACKET_CREATE_PRIVATE_STORE) ||
        candidate.put_short(store_owner_id) != 1 ||
        candidate.put_byte(village) != 1 ||
        candidate.put_byte(area) != 1 ||
        candidate.put_short(display_position_x) != 1 ||
        candidate.put_short(display_position_y) != 1 ||
        candidate.put_byte(doll_created ? 1 : 0) != 1) {
        return false;
    }
    return FinalizeAndPublish(packet, candidate);
}

bool BuildRemovePrivateStoreNotification(InterfacePacketBuf& packet,
                                         uint16_t store_owner_id) {
    PacketBuf candidate;
    if (!BeginNotification(candidate,
                           ENUM_NOTIPACKET_REMOVE_PRIVATE_STORE) ||
        candidate.put_short(store_owner_id) != 1) {
        return false;
    }
    return FinalizeAndPublish(packet, candidate);
}

bool BuildForceRemovePrivateStoreNotification(InterfacePacketBuf& packet) {
    PacketBuf candidate;
    if (!BeginNotification(candidate,
                           ENUM_NOTIPACKET_FROCE_REMOVE_PRIVATE_STORE)) {
        return false;
    }
    return FinalizeAndPublish(packet, candidate);
}

bool BuildCompletePrivateStoreDisplayNotification(
    InterfacePacketBuf& packet,
    uint16_t store_owner_id,
    const char* store_title,
    size_t store_title_length) {
    if (!IsValidEncodedText(store_title, store_title_length,
                            kStoreTitleMaximumEncodedLength)) {
        return false;
    }

    PacketBuf candidate;
    if (!BeginNotification(candidate, ENUM_NOTIPACKET_COMPLETE_DISPLAY) ||
        candidate.put_short(store_owner_id) != 1 ||
        !PutEncodedText(candidate, store_title, store_title_length)) {
        return false;
    }
    return FinalizeAndPublish(packet, candidate);
}

bool BuildBuyPrivateStoreItemSuccessNotification(
    InterfacePacketBuf& packet,
    int32_t seller_remaining_gold,
    int32_t purchased_item_id,
    uint16_t store_item_slot,
    int32_t purchased_item_count,
    const char* buyer_name,
    size_t buyer_name_length,
    int32_t total_price,
    int32_t commission) {
    if (!IsValidEncodedText(buyer_name, buyer_name_length,
                            kBuyerNameMaximumEncodedLength)) {
        return false;
    }

    PacketBuf candidate;
    if (!BeginNotification(candidate,
                           ENUM_NOTIPACKET_BUY_PRIVATE_STORE_ITEM) ||
        candidate.put_byte(1) != 1 ||
        candidate.put_int(seller_remaining_gold) != 1 ||
        candidate.put_int(purchased_item_id) != 1 ||
        candidate.put_short(store_item_slot) != 1 ||
        candidate.put_int(purchased_item_count) != 1 ||
        !PutEncodedText(candidate, buyer_name, buyer_name_length) ||
        candidate.put_int(total_price) != 1 ||
        candidate.put_int(commission) != 1) {
        return false;
    }
    return FinalizeAndPublish(packet, candidate);
}

bool BuildBuyPrivateStoreItemErrorNotification(InterfacePacketBuf& packet,
                                               uint8_t error_code) {
    PacketBuf candidate;
    if (!BeginNotification(candidate,
                           ENUM_NOTIPACKET_BUY_PRIVATE_STORE_ITEM) ||
        candidate.put_byte(0) != 1 ||
        candidate.put_byte(error_code) != 1) {
        return false;
    }
    return FinalizeAndPublish(packet, candidate);
}

bool BuildPrivateStoreItemDeltaNotification(InterfacePacketBuf& packet,
                                            uint16_t store_item_slot,
                                            int32_t sold_item_count) {
    PacketBuf candidate;
    if (!BeginNotification(candidate, ENUM_NOTIPACKET_PRIVATE_STORE_ITEM) ||
        candidate.put_short(store_item_slot) != 1 ||
        candidate.put_int(sold_item_count) != 1) {
        return false;
    }
    return FinalizeAndPublish(packet, candidate);
}

bool BuildPrivateStoreInfoNotification(InterfacePacketBuf& packet,
                                       const PrivateStoreInfoNotification& store) {
    if (store.listed_item_count > kPrivateStoreNotificationMaximumItems) {
        return false;
    }

    PacketBuf candidate;
    if (!BeginNotification(candidate, ENUM_NOTIPACKET_PRIVATE_STORE_INFO) ||
        candidate.put_byte(store.store_open_flag) != 1 ||
        candidate.put_byte(store.listed_item_count) != 1) {
        return false;
    }

    for (uint8_t index = 0; index < store.listed_item_count; ++index) {
        const PrivateStoreItemNotificationRecord& item =
            store.listed_items[index];
        if (item.random_option_count >
            kPrivateStoreNotificationMaximumRandomOptions) {
            return false;
        }
        if (candidate.put_short(item.store_item_slot) != 1 ||
            candidate.put_int(item.item_price) != 1 ||
            candidate.put_int(item.item_id) != 1 ||
            candidate.put_int(item.item_add_info) != 1 ||
            candidate.put_byte(item.item_attr) != 1 ||
            candidate.put_short(item.avatar_select) != 1 ||
            candidate.put_int(item.extend_info) != 1 ||
            candidate.put_byte(item.amplify_type) != 1 ||
            candidate.put_byte(item.amplify_lock) != 1 ||
            candidate.put_short(item.amplify_value) != 1 ||
            candidate.put_int(item.chronicle_random_value) != 1 ||
            candidate.put_byte(item.random_option_count) != 1) {
            return false;
        }
        for (uint8_t option_index = 0;
             option_index < item.random_option_count; ++option_index) {
            if (candidate.put_int(
                    item.random_option_values[option_index]) != 1) {
                return false;
            }
        }
        if (candidate.put_short(item.equipment_effect_id) != 1) {
            return false;
        }
        if (!PutRawRandomOptionWire(candidate, item.raw_random_option) ||
            candidate.put_byte(item.upgrade_separate) != 1 ||
            candidate.put_byte(item.trade_restriction) != 1 ||
            candidate.put_byte(item.reserved0) != 1 ||
            candidate.put_short(item.growth_progress) != 1 ||
            candidate.put_byte(item.growth_fatigue) != 1 ||
            candidate.put_byte(item.reserved4) != 1) {
            return false;
        }
    }
    return FinalizeAndPublish(packet, candidate);
}

}  // namespace private_store
