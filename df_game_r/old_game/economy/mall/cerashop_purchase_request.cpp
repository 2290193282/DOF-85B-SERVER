#include "old_game/economy/mall/cerashop_purchase_request.h"

#include "infra/network/packet/packet_buf.h"

#include <cstddef>
#include <string>
#include <vector>

namespace cerashop {
namespace {

class PacketCursorRollback {
public:
    explicit PacketCursorRollback(PacketBuf& packet)
        : packet_(packet), original_index_(packet.get_index()), committed_(false) {}

    ~PacketCursorRollback() {
        if (!committed_) {
            packet_.set_index(original_index_);
        }
    }

    void Commit() { committed_ = true; }

private:
    PacketCursorRollback(const PacketCursorRollback&);
    PacketCursorRollback& operator=(const PacketCursorRollback&);

    PacketBuf& packet_;
    int original_index_;
    bool committed_;
};

bool ReadLengthPrefixedClientString(PacketBuf& packet,
                                    std::string* value) {
    unsigned int byte_length = 0u;
    if (!value || packet.get_int(byte_length) != 1 ||
        byte_length > static_cast<unsigned int>(PacketBuf::PACKET_BUFFER_LIMIT) ||
        packet.is_len_end(static_cast<int>(byte_length))) {
        return false;
    }

    std::string decoded(byte_length, '\0');
    if (byte_length != 0u &&
        packet.get_binary(&decoded[0], static_cast<int>(byte_length)) != 1) {
        return false;
    }
    value->swap(decoded);
    return true;
}

bool ReadCeraShopPurchaseOptionValues(
    PacketBuf& packet,
    std::vector<CeraShopPurchaseOptionValue>* values) {
    unsigned char count = 0u;
    if (!values || packet.get_byte(count) != 1) {
        return false;
    }
    if (packet.is_len_end(static_cast<int>(count) * 5)) {
        return false;
    }

    std::vector<CeraShopPurchaseOptionValue> decoded;
    decoded.reserve(static_cast<std::size_t>(count));
    for (unsigned int index = 0u; index < count; ++index) {
        unsigned int option_value = 0u;
        unsigned char selected_value = 0u;
        if (packet.get_int(option_value) != 1 ||
            packet.get_byte(selected_value) != 1) {
            return false;
        }

        CeraShopPurchaseOptionValue value;
        value.option_value = static_cast<uint32_t>(option_value);
        value.selected_value = static_cast<uint8_t>(selected_value);
        decoded.push_back(value);
    }
    values->swap(decoded);
    return true;
}

bool ReadCeraShopPurchaseSelectionValues(
    PacketBuf& packet,
    std::vector<CeraShopPurchaseSelectionValue>* values) {
    unsigned char count = 0u;
    if (!values || packet.get_byte(count) != 1) {
        return false;
    }
    if (packet.is_len_end(static_cast<int>(count) * 8)) {
        return false;
    }

    std::vector<CeraShopPurchaseSelectionValue> decoded;
    decoded.reserve(static_cast<std::size_t>(count));
    for (unsigned int index = 0u; index < count; ++index) {
        unsigned int selection_value = 0u;
        unsigned short first_value = 0u;
        unsigned short second_value = 0u;
        if (packet.get_int(selection_value) != 1 ||
            packet.get_short(first_value) != 1 ||
            packet.get_short(second_value) != 1) {
            return false;
        }

        CeraShopPurchaseSelectionValue value;
        value.selection_value = static_cast<uint32_t>(selection_value);
        value.first_value = static_cast<uint16_t>(first_value);
        value.second_value = static_cast<uint16_t>(second_value);
        decoded.push_back(value);
    }
    values->swap(decoded);
    return true;
}

bool ReadCeraShopPurchaseEntry(PacketBuf& packet,
                               CeraShopPurchaseEntry* entry) {
    if (!entry) {
        return false;
    }

    unsigned char category_encoded_flag = 0u;
    unsigned char entry_option_value = 0u;
    unsigned char category_value = 0u;
    unsigned int resolved_product_value = 0u;
    unsigned int auxiliary_product_id = 0u;
    unsigned short auxiliary_mapped_value = 0u;
    CeraShopPurchaseEntry decoded;
    if (packet.get_byte(category_encoded_flag) != 1 ||
        packet.get_byte(entry_option_value) != 1 ||
        packet.get_byte(category_value) != 1 ||
        packet.get_int(resolved_product_value) != 1 ||
        !ReadCeraShopPurchaseOptionValues(packet, &decoded.option_values) ||
        !ReadCeraShopPurchaseSelectionValues(packet,
                                             &decoded.selection_values) ||
        packet.get_int(auxiliary_product_id) != 1 ||
        packet.get_short(auxiliary_mapped_value) != 1) {
        return false;
    }

    decoded.category_encoded_flag =
        static_cast<uint8_t>(category_encoded_flag);
    decoded.entry_option_value = static_cast<uint8_t>(entry_option_value);
    decoded.category_value = static_cast<uint8_t>(category_value);
    decoded.resolved_product_value =
        static_cast<uint32_t>(resolved_product_value);
    decoded.auxiliary_product_id =
        static_cast<uint32_t>(auxiliary_product_id);
    decoded.auxiliary_mapped_value =
        static_cast<uint16_t>(auxiliary_mapped_value);
    *entry = decoded;
    return true;
}

}  // namespace

// CLIENT_IDA_EVIDENCE: the three complete CMD64 writers are rooted at
// 0x004E21E0, 0x004E6300 and 0x01D0E970.  The variable writer emits one mode
// byte, an optional u32-sized CP936 byte string, item count, global option
// byte, then counted entries ending in auxiliary u32/u16.  It finalizes
// immediately after the global byte for zero entries or the last entry u16.
bool ReadCeraShopPurchaseRequest(PacketBuf& packet,
                                 CeraShopPurchaseRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor_rollback(packet);
    CeraShopPurchaseRequest decoded;
    unsigned char purchase_mode = 0u;
    unsigned char item_count = 0u;
    unsigned char global_option_present = 0u;
    if (packet.get_byte(purchase_mode) != 1 ||
        (purchase_mode == 1u &&
         !ReadLengthPrefixedClientString(packet,
                                         &decoded.mode_target_cp936)) ||
        packet.get_byte(item_count) != 1 ||
        packet.get_byte(global_option_present) != 1) {
        return false;
    }

    decoded.purchase_mode = static_cast<uint8_t>(purchase_mode);
    decoded.serialized_item_count = static_cast<uint8_t>(item_count);
    decoded.global_option_present =
        static_cast<uint8_t>(global_option_present);
    if (packet.is_len_end(static_cast<int>(item_count) * 15)) {
        return false;
    }
    decoded.entries.reserve(static_cast<std::size_t>(item_count));
    for (unsigned int index = 0u; index < item_count; ++index) {
        CeraShopPurchaseEntry entry;
        if (!ReadCeraShopPurchaseEntry(packet, &entry)) {
            return false;
        }
        decoded.entries.push_back(entry);
    }

    // The CN client finalizes CMD64 after the last business field.  Validate
    // its framework-owned zero padding without making it part of this grammar.
    if (!packet.is_business_read_complete()) {
        return false;
    }
    request->purchase_mode = decoded.purchase_mode;
    request->mode_target_cp936.swap(decoded.mode_target_cp936);
    request->serialized_item_count = decoded.serialized_item_count;
    request->global_option_present = decoded.global_option_present;
    request->entries.swap(decoded.entries);
    cursor_rollback.Commit();
    return true;
}

}  // namespace cerashop
