#include "old_game/economy/equipment/item_upgrade_protocol.h"

#include "infra/network/packet/PacketEnum.h"
#include "infra/network/packet/interface_packet_buf.h"
#include "infra/network/packet/packet_buf.h"

#include <limits.h>

namespace equipment {
namespace {

const unsigned int kMaximumUpgradeItemDisplayNameBytes = 128u;
const uint16_t kNoItemIndex = 0xffffu;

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

bool ReadDisplayName(PacketBuf& packet, std::string* display_name) {
    unsigned int byte_length = 0u;
    if (packet.get_int(byte_length) != 1 ||
        byte_length > kMaximumUpgradeItemDisplayNameBytes ||
        packet.is_len_end(static_cast<int>(byte_length))) {
        return false;
    }

    std::string value(byte_length, '\0');
    if (byte_length != 0u &&
        packet.get_binary(&value[0], static_cast<int>(byte_length)) != 1) {
        return false;
    }
    display_name->swap(value);
    return true;
}

bool HasOnlyPacketTerminator(const PacketBuf& packet) {
    PacketBuf& mutable_packet = const_cast<PacketBuf&>(packet);
    return mutable_packet.is_business_read_complete();
}

bool PutByte(InterfacePacketBuf& packet, uint8_t value) {
    return packet.put_byte(static_cast<int>(value)) == 1;
}

bool PutShort(InterfacePacketBuf& packet, uint16_t value) {
    return packet.put_short(static_cast<int>(value)) == 1;
}

bool PutInt(InterfacePacketBuf& packet, uint32_t value) {
    return packet.put_int(static_cast<int>(value)) == 1;
}

}  // namespace

uint8_t EncodeCommandErrorByte(int error_code) {
    return error_code > 0 && error_code <= UCHAR_MAX
               ? static_cast<uint8_t>(error_code)
               : static_cast<uint8_t>(17);
}

// CLIENT_IDA_EVIDENCE: 0x01076710 writes the fixed 12-byte CMD204 request as
// u16 target index, u32 target template id, u16 material index and u32
// material template id.
bool ReadPurifyItemRequest(PacketBuf& packet, PurifyItemRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor_rollback(packet);
    unsigned short target_item_index = 0u;
    unsigned int target_item_template_id = 0u;
    unsigned short material_item_index = 0u;
    unsigned int material_item_template_id = 0u;
    if (packet.get_short(target_item_index) != 1 ||
        packet.get_int(target_item_template_id) != 1 ||
        packet.get_short(material_item_index) != 1 ||
        packet.get_int(material_item_template_id) != 1 ||
        !HasOnlyPacketTerminator(packet)) {
        return false;
    }

    request->target_item_index = static_cast<uint16_t>(target_item_index);
    request->target_item_template_id =
        static_cast<uint32_t>(target_item_template_id);
    request->material_item_index = static_cast<uint16_t>(material_item_index);
    request->material_item_template_id =
        static_cast<uint32_t>(material_item_template_id);
    cursor_rollback.Commit();
    return true;
}

// CLIENT_IDA_EVIDENCE: 0x01069BE0 writes CMD205 as
// u8 invest type, u16 target index, u32 target template id, u16 material
// index, u32 material template id, u8 selected ability type, followed only
// for invest type 2 by one CP936 code-page string.
bool ReadInvestItemAmplifyOptionRequest(
    PacketBuf& packet,
    InvestItemAmplifyOptionRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor_rollback(packet);
    unsigned char invest_type = 0u;
    unsigned short target_item_index = 0u;
    unsigned int target_item_template_id = 0u;
    unsigned short material_item_index = 0u;
    unsigned int material_item_template_id = 0u;
    unsigned char selected_ability_type = 0u;
    std::string target_item_display_name_cp936;
    if (packet.get_byte(invest_type) != 1 || invest_type > 2u ||
        packet.get_short(target_item_index) != 1 ||
        packet.get_int(target_item_template_id) != 1 ||
        packet.get_short(material_item_index) != 1 ||
        packet.get_int(material_item_template_id) != 1 ||
        packet.get_byte(selected_ability_type) != 1 ||
        selected_ability_type > 4u) {
        return false;
    }
    if (invest_type == 2u &&
        !ReadDisplayName(packet, &target_item_display_name_cp936)) {
        return false;
    }
    if (!HasOnlyPacketTerminator(packet)) {
        return false;
    }

    request->invest_type = static_cast<uint8_t>(invest_type);
    request->target_item_index = static_cast<uint16_t>(target_item_index);
    request->target_item_template_id =
        static_cast<uint32_t>(target_item_template_id);
    request->material_item_index = static_cast<uint16_t>(material_item_index);
    request->material_item_template_id =
        static_cast<uint32_t>(material_item_template_id);
    request->selected_ability_type =
        static_cast<uint8_t>(selected_ability_type);
    request->target_item_display_name_cp936.swap(
        target_item_display_name_cp936);
    cursor_rollback.Commit();
    return true;
}

// CLIENT_IDA_EVIDENCE: 0x01078AB0 writes CMD439 as
// u8 target item-space, u16 target index, u32 target template id, u16
// material index, one CP936 display-name string and a final u8 request mode.
bool ReadUpgradeItemSeparateRequest(
    PacketBuf& packet,
    UpgradeItemSeparateRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor_rollback(packet);
    unsigned char target_item_space = 0u;
    unsigned short target_item_index = 0u;
    unsigned int target_item_template_id = 0u;
    unsigned short material_item_index = 0u;
    std::string target_item_display_name_cp936;
    unsigned char request_mode = 0u;
    if (packet.get_byte(target_item_space) != 1 ||
        (target_item_space != 0u && target_item_space != 3u) ||
        packet.get_short(target_item_index) != 1 ||
        packet.get_int(target_item_template_id) != 1 ||
        packet.get_short(material_item_index) != 1 ||
        !ReadDisplayName(packet, &target_item_display_name_cp936) ||
        packet.get_byte(request_mode) != 1 ||
        !HasOnlyPacketTerminator(packet)) {
        return false;
    }

    request->target_item_space = static_cast<uint8_t>(target_item_space);
    request->target_item_index = static_cast<uint16_t>(target_item_index);
    request->target_item_template_id =
        static_cast<uint32_t>(target_item_template_id);
    request->material_item_index = static_cast<uint16_t>(material_item_index);
    request->target_item_display_name_cp936.swap(
        target_item_display_name_cp936);
    request->request_mode = static_cast<uint8_t>(request_mode);
    cursor_rollback.Commit();
    return true;
}

// CLIENT_IDA_EVIDENCE: 0x00B169B0 reads the CMD204 success body as
// u16 material index, u32 remaining stack, u16 target index, u8 ability type
// and u16 ability value.
bool AppendPurifyItemResultBody(
    InterfacePacketBuf& packet,
    const PurifyItemResultBody& result) {
    if (result.amplify_ability_type > 4u) {
        return false;
    }
    return PutShort(packet, result.material_item_index) &&
           PutInt(packet, result.material_remaining_stack_count) &&
           PutShort(packet, result.target_item_index) &&
           PutByte(packet, result.amplify_ability_type) &&
           PutShort(packet, result.amplify_ability_value);
}

// CLIENT_IDA_EVIDENCE: 0x00B26E24 reads the fixed 18-byte CMD80 success
// body below.  result_code 3 then reads u8 reward count and 10 bytes per
// reward at 0x00B27663..0x00B2769F.
bool AppendUpgradeItemResultBody(
    InterfacePacketBuf& packet,
    const UpgradeItemResultBody& result) {
    if ((result.upgrade_method != 0u && result.upgrade_method != 1u &&
         result.upgrade_method != 2u && result.upgrade_method != 3u &&
         result.upgrade_method != 5u) ||
        result.upgrade_source_kind > 4u || result.result_code > 3u ||
        (result.target_item_space != 0u && result.target_item_space != 3u)) {
        return false;
    }
    if (result.result_code != 3u && !result.destruction_rewards.empty()) {
        return false;
    }
    if (result.destruction_rewards.size() > UCHAR_MAX) {
        return false;
    }
    if (result.result_code == 3u &&
        (result.consumed_protection_ticket_item_index_or_sentinel !=
             kNoItemIndex ||
         result.protection_ticket_type_hint_item_index_or_sentinel !=
             kNoItemIndex)) {
        return false;
    }

    if (!PutByte(packet, result.upgrade_method) ||
        !PutShort(packet, result.material_item_index) ||
        !PutInt(packet, result.material_remaining_stack_count) ||
        !PutShort(
            packet,
            result.consumed_protection_ticket_item_index_or_sentinel) ||
        !PutByte(packet, result.upgrade_source_kind) ||
        !PutByte(packet, result.old_upgrade_level) ||
        !PutByte(packet, result.result_code) ||
        !PutByte(packet, result.new_upgrade_level) ||
        !PutByte(packet, result.target_item_space) ||
        !PutShort(packet, result.target_item_index) ||
        !PutShort(
            packet,
            result.protection_ticket_type_hint_item_index_or_sentinel)) {
        return false;
    }
    if (result.result_code != 3u) {
        return true;
    }

    if (!PutByte(
            packet,
            static_cast<uint8_t>(result.destruction_rewards.size()))) {
        return false;
    }
    std::vector<UpgradeItemDestructionReward>::const_iterator reward =
        result.destruction_rewards.begin();
    while (reward != result.destruction_rewards.end()) {
        if (!PutShort(packet, reward->item_index) ||
            !PutInt(packet, reward->item_template_id) ||
            !PutInt(packet, reward->item_count)) {
            return false;
        }
        ++reward;
    }
    return true;
}

// CLIENT_IDA_EVIDENCE: 0x00B27E9B reads the CMD205 success body in this
// exact order; only invest type 2 carries the final upgrade-level byte.
bool AppendInvestItemAmplifyOptionResultBody(
    InterfacePacketBuf& packet,
    const InvestItemAmplifyOptionResultBody& result) {
    if (result.invest_type > 2u || result.amplify_ability_type > 4u) {
        return false;
    }
    return PutByte(packet, result.invest_type) &&
           PutShort(packet, result.material_item_index) &&
           PutInt(packet, result.material_remaining_stack_count) &&
           PutShort(packet, result.target_item_index) &&
           PutByte(packet, result.amplify_ability_type) &&
           PutShort(packet, result.amplify_ability_value) &&
           (result.invest_type != 2u ||
            PutByte(packet, result.new_upgrade_level));
}

// CLIENT_IDA_EVIDENCE: 0x00F355D5 reads CMD439 as u16,u32,u8,u8,u8,
// u8,u16.  The target item-space byte is the target-client addition that is
// absent from the legacy Taiwan writer.
bool AppendUpgradeItemSeparateResultBody(
    InterfacePacketBuf& packet,
    const UpgradeItemSeparateResultBody& result) {
    if (result.result_code > 1u ||
        (result.target_item_space != 0u && result.target_item_space != 3u)) {
        return false;
    }
    return PutShort(packet, result.material_item_index) &&
           PutInt(packet, result.material_remaining_stack_count) &&
           PutByte(packet, result.old_separate_upgrade_level) &&
           PutByte(packet, result.result_code) &&
           PutByte(packet, result.new_separate_upgrade_level) &&
           PutByte(packet, result.target_item_space) &&
           PutShort(packet, result.target_item_index);
}

// CLIENT_IDA_EVIDENCE: 0x00B46110 consumes exactly one u8 and forwards it
// to FreeUpgradeAvailableCount_Set at 0x01B78180.
bool BuildFreeUpgradeAvailableCountNotification(
    InterfacePacketBuf& packet,
    uint8_t available_count) {
    return packet.put_header(
               0, ENUM_NOTIPACKET_FREE_UPGRADE_AVAILABLE_COUNT) == 1 &&
           PutByte(packet, available_count) && packet.finalize(true) != 0;
}

}  // namespace equipment
