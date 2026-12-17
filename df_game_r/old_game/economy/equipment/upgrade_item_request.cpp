#include "old_game/economy/equipment/upgrade_item_request.h"

#include "infra/network/packet/packet_buf.h"

#include <string>

namespace equipment {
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

}  // namespace

// CLIENT_IDA_EVIDENCE: the only complete UPGRADE_ITEM writer is rooted at
// 0x01078270.  It emits u8 method, u8 target item-space, u16 target index,
// u32 target template id, u16 material index, u16 optional protection-ticket
// index or 0xffff, then a u32 CP936 display-name byte length and exactly that
// many bytes.  The display name is the exact request tail, has no terminating
// NUL, and is not authoritative item identity.  The target client resolves
// item-space 0 through the main inventory and item-space 3 through equipped
// items; no other value reaches this writer.
bool ReadUpgradeItemRequest(PacketBuf& packet, UpgradeItemRequest* request) {
    if (!request) {
        return false;
    }

    PacketCursorRollback cursor_rollback(packet);
    unsigned char upgrade_method = 0u;
    unsigned char target_item_space = 0u;
    unsigned short target_item_index = 0u;
    unsigned int target_item_template_id = 0u;
    unsigned short material_item_index = 0u;
    unsigned short optional_protection_ticket_item_index_or_sentinel = 0u;
    unsigned int text_byte_length = 0u;
    if (packet.get_byte(upgrade_method) != 1 ||
        packet.get_byte(target_item_space) != 1 ||
        (target_item_space != 0u && target_item_space != 3u) ||
        packet.get_short(target_item_index) != 1 ||
        packet.get_int(target_item_template_id) != 1 ||
        packet.get_short(material_item_index) != 1 ||
        packet.get_short(
            optional_protection_ticket_item_index_or_sentinel) != 1 ||
        packet.get_int(text_byte_length) != 1 ||
        text_byte_length >
            static_cast<unsigned int>(PacketBuf::PACKET_BUFFER_LIMIT) ||
        packet.is_len_end(static_cast<int>(text_byte_length))) {
        return false;
    }

    std::string target_item_display_name_cp936(text_byte_length, '\0');
    if (text_byte_length != 0u &&
        packet.get_binary(&target_item_display_name_cp936[0],
                          static_cast<int>(text_byte_length)) != 1) {
        return false;
    }
    if (!packet.is_business_read_complete()) {
        return false;
    }

    request->upgrade_method = static_cast<uint8_t>(upgrade_method);
    request->target_item_space = static_cast<uint8_t>(target_item_space);
    request->target_item_index = static_cast<uint16_t>(target_item_index);
    request->target_item_template_id =
        static_cast<uint32_t>(target_item_template_id);
    request->material_item_index =
        static_cast<uint16_t>(material_item_index);
    request->optional_protection_ticket_item_index_or_sentinel =
        static_cast<uint16_t>(
            optional_protection_ticket_item_index_or_sentinel);
    request->target_item_display_name_cp936.swap(
        target_item_display_name_cp936);
    cursor_rollback.Commit();
    return true;
}

}  // namespace equipment
